// Checkpoints: what an implementer leaves behind when its run ends without a published, ready result
// (blocked, interrupted, or out of budget). Pure functions only: git capture and GitHub writes live elsewhere.
//
// A checkpoint is evidence, never publication authority. It is a starting point for a later run and is
// restored only when the contract rules below allow it. The current pin always stays authoritative.
import { createHash } from 'node:crypto';
import { IMPLEMENTERS } from './effects.mjs';

export const LIMITS = Object.freeze({
  bundleBytes: 25 * 1024 * 1024,
  bundleCommits: 200,
  patchBytes: 512 * 1024,
  progressChars: 8000,
});
export const RETENTION_DAYS = 30;
export const KEEP_POINTERS = 5;

export const CHECKPOINT_MARKER = /<!-- skid-factory:checkpoint run=(\S+) artifact=(\S+) integrity=([0-9a-f]{64}) -->/;

/** Only implementers can leave a checkpoint, and only when there is work to keep: commits ahead of base or a dirty tree. */
export function shouldPreserve(agent, { commitsAhead = 0, dirty = false } = {}) {
  return IMPLEMENTERS.includes(agent) && (commitsAhead > 0 || dirty === true);
}

/** Why a path may not travel in a checkpoint patch, or null when it may. Story CSVs are refused for everyone but story-writer. */
export function refusePath(path, agent = '') {
  const p = String(path);
  if (!p || p.startsWith('/') || /^[A-Za-z]:/.test(p) || p.split(/[\\/]/).includes('..')) return `path leaves the repository: ${p}`;
  if (/^\.github\/workflows\//.test(p)) return `workflow files are never carried in a checkpoint: ${p}`;
  if (/\.(uasset|umap)$/i.test(p)) return `binary assets are edited only in the editor: ${p}`;
  if (/^Content\/Data\/Story\//.test(p) && agent !== 'story-writer') return `story data is written only by story-writer: ${p}`;
  return null;
}

const SECRET_PATTERNS = [
  ['github token', /\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{36,}\b/],
  ['github fine-grained token', /\bgithub_pat_[A-Za-z0-9_]{60,}\b/],
  ['aws access key', /\bAKIA[0-9A-Z]{16}\b/],
  ['private key block', /-----BEGIN (?:RSA |EC |OPENSSH |DSA )?PRIVATE KEY-----/],
  ['slack token', /\bxox[baprs]-[A-Za-z0-9-]{10,}\b/],
];

/** Names of the secret patterns found in `text`. An empty list means the scan found nothing; it is not a guarantee. */
export function scanSecrets(text) {
  const s = String(text ?? '');
  return SECRET_PATTERNS.filter(([, re]) => re.test(s)).map(([name]) => name);
}

/** Stable JSON: keys sorted at every depth, so the same content always hashes the same. */
export function canonical(value) {
  if (Array.isArray(value)) return `[${value.map(canonical).join(',')}]`;
  if (value && typeof value === 'object') {
    return `{${Object.keys(value).sort().filter((k) => value[k] !== undefined).map((k) => `${JSON.stringify(k)}:${canonical(value[k])}`).join(',')}}`;
  }
  return JSON.stringify(value);
}

/** Integrity hash over the manifest without its own `integrity` field. */
export function integrityOf(manifest) {
  const { integrity, ...rest } = manifest;
  return createHash('sha256').update(canonical(rest)).digest('hex');
}

/** Seal a manifest: the returned object carries `integrity`, and verifying recomputes it. */
export function sealManifest(manifest) {
  return { ...manifest, integrity: integrityOf(manifest) };
}

export function verifyManifest(manifest) {
  return Boolean(manifest && typeof manifest.integrity === 'string' && manifest.integrity === integrityOf(manifest));
}

/** The mechanical summary used when an agent ended without giving a result. It says so plainly; it does not claim progress. */
export function mechanicalSummary(agent, outcome) {
  return `${agent} ended with outcome \`${outcome}\` and gave no structured result. This checkpoint records the commits and tree it left, not an account of its work.`;
}

/** The pointer comment posted on the subject. It names the artifact and the integrity hash, and carries no content. */
export function pointerComment({ runId, artifact, integrity, expires }) {
  return [
    `<!-- skid-factory:checkpoint run=${runId} artifact=${artifact} integrity=${integrity} -->`,
    `Checkpoint saved for run ${runId}. Artifact \`${artifact}\` (integrity \`${integrity.slice(0, 12)}\`) expires ${expires}.`,
    'A checkpoint is evidence only. It confers no publication authority and is restored only under the contract rules.',
  ].join('\n');
}

/**
 * The contract decision for restoring a checkpoint (brief §4, amendment 7757627654).
 * 1. Identical pin: resume after validation.
 * 2. Brief and plan unchanged, amendments added, changed or withdrawn: restore as a starting point only, and only
 *    if every changed amendment was added by someone with triage or higher. The current pin stays authoritative.
 * 3. Brief or plan edited, spec:approved gone, or integrity or bundle checks failing: refuse.
 */
export function restoreDecision({ manifest, current }) {
  if (!verifyManifest(manifest)) return { action: 'refuse', reason: 'checkpoint integrity check failed' };
  if (!current || current.specApproved !== true) return { action: 'refuse', reason: 'spec:approved is no longer set' };
  if (current.briefSha !== manifest.pin?.brief || current.planSha !== manifest.pin?.plan) {
    return { action: 'refuse', reason: 'the brief or plan was edited since the checkpoint' };
  }
  if (current.bundleOk !== true) return { action: 'refuse', reason: 'the bundle check failed' };
  const before = [...(manifest.pin?.amend ?? [])].sort();
  const after = [...(current.amend ?? [])].sort();
  if (before.join('|') === after.join('|')) return { action: 'resume', reason: 'pin unchanged' };
  const changed = (current.changedAmendments ?? []);
  if (changed.length === 0) return { action: 'refuse', reason: 'amendment set differs but no changed amendment is listed' };
  if (current.changedByTriagePlus !== true) {
    return { action: 'refuse', reason: `amendment(s) ${changed.join(', ')} were not added by triage or higher` };
  }
  return {
    action: 'restore-start',
    reason: `amendments changed (${changed.join(', ')}); restore as a starting point only, the current pin stays authoritative`,
    changed,
  };
}
