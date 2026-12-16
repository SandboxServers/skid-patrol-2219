// Checkpoint resolution (#91, part 2b): the trusted side. It finds the checkpoint pointers the factory bot posted on a
// subject, keeps the newest few, and validates the newest usable checkpoint against brief §4, in order:
// integrity, bundle, base, contract pin, subject, patch. Each failed step names its reason and nothing is written
// to the repository. A checkpoint is evidence only: a valid one restores a starting point, it never publishes.
// Git and file access sit behind `deps`, so the decision logic is testable; `gitDeps(repo)` is the real one.
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdtempSync, openSync, readSync, closeSync, readFileSync, statSync, existsSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
// checkpoint.mjs is reached through checkpoint-capture.mjs, the one module allowed to import it (see tests/docs-checkpoints-section).
import { CHECKPOINT_MARKER, KEEP_POINTERS, LIMITS, refusePath, restoreDecision, scanSecrets, verifyManifest } from './checkpoint-capture.mjs';
import { isBotComment } from './contract.mjs';
import { isFactoryBranch } from './effects.mjs';

const sha256 = (buf) => createHash('sha256').update(buf).digest('hex');
const SUPERSEDED = /<!-- skid-factory:checkpoint-superseded run=(\S+) -->/;
const EXPIRES = /expires (\d{4}-\d{2}-\d{2})/;

/** The body that replaces an older pointer. It is no longer a checkpoint marker, so nothing resolves it again. */
export function supersededBody(runId) {
  return [
    `<!-- skid-factory:checkpoint-superseded run=${runId} -->`,
    `Checkpoint for run ${runId} is superseded by a newer checkpoint and is no longer used for resume.`,
  ].join('\n');
}

/**
 * Checkpoint pointers the factory bot posted on a subject, newest first. A pointer counts only when the bot authored
 * it (a human's copy of the marker is ignored), it is not superseded, and it has not expired.
 */
export function parsePointers(comments, { bot, now = new Date() } = {}) {
  const found = [];
  const superseded = new Set();
  for (const c of comments ?? []) {
    if (!isBotComment(c, bot)) continue;
    const body = String(c.body ?? '');
    const sup = SUPERSEDED.exec(body);
    if (sup) { superseded.add(sup[1]); continue; }
    const m = CHECKPOINT_MARKER.exec(body);
    if (!m) continue;
    const exp = EXPIRES.exec(body);
    // A pointer with no readable expiry, or one past it, is never used.
    if (!exp || Date.parse(`${exp[1]}T23:59:59Z`) < now.getTime()) continue;
    found.push({
      commentId: Number(c.id), runId: m[1], artifact: m[2], integrity: m[3],
      expires: exp[1], expired: false, createdAt: String(c.created_at ?? ''), body,
    });
  }
  return found
    .filter((p) => !superseded.has(p.runId))
    .sort((a, b) => (b.createdAt.localeCompare(a.createdAt)) || b.commentId - a.commentId);
}

/** Which pointers stay live and which are superseded: the newest `keep` stay, the rest are edited to superseded. */
export function planRetention(pointers, keep = KEEP_POINTERS) {
  return { keep: pointers.slice(0, keep), supersede: pointers.slice(keep) };
}

/**
 * Parse the header of a v2 git bundle: the prerequisites (`-<sha>`) and the refs (`<sha> <ref>`). Reads only the
 * header, never the pack. Throws when the file is not a v2 bundle.
 */
export function readBundleHeader(path) {
  const fd = openSync(path, 'r');
  try {
    const buf = Buffer.alloc(64 * 1024);
    const n = readSync(fd, buf, 0, buf.length, 0);
    const text = buf.subarray(0, n).toString('latin1');
    const end = text.indexOf('\n\n');
    if (!text.startsWith('# v2 git bundle\n') || end < 0) throw new Error('not a v2 git bundle');
    const lines = text.slice('# v2 git bundle\n'.length, end).split('\n');
    const prerequisites = [];
    const refs = [];
    for (const line of lines) {
      if (line.startsWith('-')) prerequisites.push(line.slice(1).split(' ')[0]);
      else { const [sha, ref] = line.split(' '); if (sha && ref) refs.push({ sha, ref }); }
    }
    return { prerequisites, refs };
  } finally { closeSync(fd); }
}

/** Paths, modes and symlinks a patch touches. Returns the problems, empty when the patch only edits plain files. */
export function patchProblems(text, agent = '') {
  const problems = [];
  for (const line of String(text).split('\n')) {
    const d = /^diff --git a\/(.+) b\/(.+)$/.exec(line);
    if (d) {
      for (const p of [d[1], d[2]]) { const r = refusePath(p, agent); if (r) problems.push(r); }
    }
    // New files are plain (100644); any other new mode is executable or a symlink. Mode changes are never carried.
    const nf = /^new file mode (\d+)/.exec(line);
    if (nf && nf[1] !== '100644') problems.push(`new file with mode ${nf[1]} is not carried in a checkpoint: ${line}`);
    if (/^(old|new) mode /.test(line)) problems.push(`mode changes are not carried in a checkpoint: ${line}`);
  }
  return problems;
}

/**
 * Validate one checkpoint: the manifest on disk, the bundle, the base, the contract pin, the subject and the patch.
 * `ctx`: { pointer, dir, subject: {type, number}, agent?, defaultRef, defaultTip, current, deps }, where `current`
 * is { specApproved, subjectOpen, prHead, contract: { briefSha, planSha, amend, addedByTriagePlus } }.
 * Returns `{ ok: true, manifest, action, changed, drift }` or `{ ok: false, step, reason }`. Writes nothing.
 */
export function validateCheckpoint({ pointer, dir, subject = {}, defaultTip, current = {}, deps }) {
  const fail = (step, reason) => ({ ok: false, step, reason });
  // 1. integrity: the manifest is sealed, matches the pointer, and the bundle and patch match their hashes.
  let manifest;
  try { manifest = JSON.parse(readFileSync(join(dir, 'manifest.json'), 'utf8')); }
  catch { return fail('integrity', 'manifest.json is missing or not JSON'); }
  if (!verifyManifest(manifest)) return fail('integrity', 'manifest integrity hash does not match its contents');
  if (manifest.integrity !== pointer.integrity) return fail('integrity', 'manifest integrity does not match the pointer');
  if (String(manifest.run_id) !== String(pointer.runId)) return fail('integrity', 'manifest run does not match the pointer');
  // A truncated checkpoint is surfaced to a human and never resumed automatically.
  if (manifest.truncated === true) return fail('truncated', 'checkpoint is truncated: surfaced to a human, never resumed automatically');
  const bundlePath = join(dir, 'branch.bundle');
  const bundle = readIfSmall(bundlePath, LIMITS.bundleBytes);
  if (!bundle) return fail('integrity', 'bundle is missing or over the size cap');
  if (sha256(bundle) !== manifest.bundle_sha256) return fail('integrity', 'bundle hash does not match the manifest');
  let patch = null;
  if (existsSync(join(dir, 'uncommitted.patch'))) {
    patch = readIfSmall(join(dir, 'uncommitted.patch'), LIMITS.patchBytes);
    if (!patch) return fail('integrity', 'patch is over the size cap');
    if (sha256(patch) !== manifest.patch_sha256) return fail('integrity', 'patch hash does not match the manifest');
  }
  // 2. bundle: verified, its single prerequisite is the base, and it carries the branch at the tip.
  const bundleProblem = deps.verifyBundle(bundlePath);
  if (bundleProblem) return fail('bundle', `git bundle verify failed: ${bundleProblem}`);
  let header;
  try { header = deps.bundleHeader(bundlePath); } catch (e) { return fail('bundle', e.message); }
  if (!header.prerequisites.includes(manifest.base_sha) || header.prerequisites.length !== 1) {
    return fail('bundle', 'bundle prerequisite is not the checkpoint base');
  }
  if (!isFactoryBranch(manifest.branch)) return fail('bundle', `branch ${manifest.branch} is not a factory branch`);
  const tip = header.refs.find((r) => r.ref === `refs/heads/${manifest.branch}`);
  if (!tip || tip.sha !== manifest.tip_sha) return fail('bundle', 'bundle does not carry the branch at the checkpoint tip');
  // 3. base: an issue's checkpoint is based on the default branch; a PR's on the PR head it was started from.
  const isPr = subject.type === 'pr';
  const drift = [];
  if (isPr) {
    if (current.prHead !== manifest.base_sha) return fail('base', 'the PR head is no longer the checkpoint base');
  } else {
    if (!deps.isAncestor(manifest.base_sha, deps.defaultRef)) return fail('base', 'the checkpoint base is not an ancestor of the default branch');
    if (manifest.base_sha !== defaultTip) drift.push({ base: manifest.base_sha, default: defaultTip });
  }
  // 4. contract pin: the restore decision, with the live contract and the live permission check.
  const decision = restoreDecision({
    manifest,
    current: { ...current.contract, specApproved: current.specApproved, bundleOk: true },
  });
  if (decision.action === 'refuse') return fail('contract', decision.reason);
  // 5. subject: the issue or PR is still open.
  if (current.subjectOpen !== true) return fail('subject', `${isPr ? 'pull request' : 'issue'} is no longer open`);
  // 6. patch: refused paths, modes and symlinks; applies cleanly to the tip; no secrets in the diff or the patch.
  if (patch) {
    const text = patch.toString('utf8');
    const problems = patchProblems(text, manifest.agent);
    if (problems.length) return fail('patch', problems[0]);
    const applies = deps.applyCheck(join(dir, 'uncommitted.patch'), manifest.tip_sha);
    if (applies) return fail('patch', `git apply --check failed against the tip: ${applies}`);
    const secrets = scanSecrets(text);
    if (secrets.length) return fail('patch', `secret scan found ${secrets.join(', ')} in the patch`);
  }
  const diff = deps.diffText(manifest.base_sha, manifest.tip_sha);
  const diffSecrets = scanSecrets(diff);
  if (diffSecrets.length) return fail('secrets', `secret scan found ${diffSecrets.join(', ')} in the bundle diff`);
  return { ok: true, manifest, action: decision.action, changed: decision.changed ?? [], drift, reason: decision.reason };
}

function readIfSmall(path, max) {
  try {
    const s = statSync(path);
    if (!s.isFile() || s.size > max) return null;
    return readFileSync(path);
  } catch { return null; }
}

/**
 * Walk the pointers newest first and return the first checkpoint that validates. Every skip is recorded with its
 * step and reason, so run.json can say why a checkpoint was not used. `load(pointer)` returns the directory the
 * artifact was downloaded to, or null when it is missing.
 */
export function resolveCheckpoint({ pointers, load, subject, defaultTip, current, deps, now = new Date() }) {
  const skipped = [];
  for (const pointer of pointers) {
    if (pointer.expired) { skipped.push({ run: pointer.runId, step: 'expiry', reason: 'pointer expired' }); continue; }
    const dir = load(pointer);
    if (!dir) { skipped.push({ run: pointer.runId, step: 'artifact', reason: 'artifact is missing or expired' }); continue; }
    const r = validateCheckpoint({ pointer, dir, subject, defaultTip, current, deps });
    if (!r.ok) { skipped.push({ run: pointer.runId, step: r.step, reason: r.reason }); continue; }
    return { chosen: { pointer, dir, ...r }, skipped };
  }
  return { chosen: null, skipped };
}

/** The real git and file operations, run in `repo`. Each one returns what validation needs, or a reason when it fails. */
export function gitDeps(repo, { defaultRef = 'origin/main' } = {}) {
  const run = (args, extra = {}) => spawnSync('git', ['-c', 'core.hooksPath=/dev/null', ...args], { cwd: repo, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, ...extra });
  return {
    defaultRef,
    verifyBundle(path) {
      const r = run(['bundle', 'verify', path]);
      return r.status === 0 ? null : (r.stderr || 'verify failed').trim().split('\n').pop();
    },
    bundleHeader: (path) => readBundleHeader(path),
    isAncestor(a, b) {
      return run(['merge-base', '--is-ancestor', a, b]).status === 0;
    },
    applyCheck(patchPath, tip) {
      // A temporary index at the tip, so the check never touches the working tree or the real index.
      const dir = mkdtempSync(join(tmpdir(), 'ckpt-apply-'));
      try {
        const env = { ...process.env, GIT_INDEX_FILE: join(dir, 'index') };
        const rt = run(['read-tree', tip], { env });
        if (rt.status !== 0) return (rt.stderr || 'read-tree failed').trim();
        const ap = run(['apply', '--cached', '--check', patchPath], { env });
        return ap.status === 0 ? null : (ap.stderr || 'apply failed').trim();
      } finally { rmSync(dir, { recursive: true, force: true }); }
    },
    diffText(base, tip) {
      return run(['diff', `${base}`, `${tip}`]).stdout ?? '';
    },
  };
}
