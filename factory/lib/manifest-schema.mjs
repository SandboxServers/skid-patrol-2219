// The shape of lore-manifest.json that the Lore sync needs (#198).
//
// Pure: no filesystem, no shell. The workflow's Resolve manifest step reads the file and calls `manifestProblem`
// through `cli.mjs infra --manifest`; a problem makes the run `manifest_invalid` before any Lore work starts.
//
// The current shape has a top-level `lore_revision` (64 hex) and an `assets` array. A manifest without the top-level
// revision is the legacy shape: scripts/lore/sync-content.ps1 refuses it, so the factory refuses it earlier.
//
// The resume check (#199, resume-check-gh.mjs) uses `isLegacyManifest` and `resumePlan` to merge the default branch into
// such a branch, and `classifyConflicts` to name the paths of a merge that cannot be resolved.

const HEX64 = /^[0-9a-f]{64}$/i;

/**
 * True for the legacy shape: a plain object that has no top-level `lore_revision`. Arrays, nulls and scalars are not
 * legacy manifests; `manifestProblem` reports them as not an object.
 */
export function isLegacyManifest(m) {
  return Boolean(m) && typeof m === 'object' && !Array.isArray(m) && !('lore_revision' in m);
}

/**
 * Why a lore-manifest.json text cannot drive the Lore sync, or null when it can. The first problem wins, so the
 * message names one thing a human can fix.
 */
export function manifestProblem(text) {
  if (typeof text !== 'string' || !text.trim()) return 'lore-manifest.json is missing or empty';
  let m;
  try { m = JSON.parse(text); } catch { return 'lore-manifest.json is not valid JSON'; }
  if (!m || typeof m !== 'object' || Array.isArray(m)) return 'lore-manifest.json is not a JSON object';
  if (isLegacyManifest(m)) return 'lore-manifest.json has no top-level lore_revision (the legacy shape)';
  if (typeof m.lore_revision !== 'string' || !HEX64.test(m.lore_revision)) return 'lore-manifest.json lore_revision is not a 64-character hex revision';
  if (!Array.isArray(m.assets)) return 'lore-manifest.json assets is not an array';
  for (const [i, asset] of m.assets.entries()) {
    if (!asset || typeof asset !== 'object' || typeof asset.path !== 'string' || !asset.path) return `lore-manifest.json assets[${i}] has no path`;
    if (typeof asset.sha256 !== 'string' || !HEX64.test(asset.sha256)) return `lore-manifest.json assets[${i}] sha256 is not a 64-character hex digest`;
  }
  return null;
}

/**
 * Sort the paths a resume merge left unmerged (#199). `Content/**` is an asset, `lore-manifest.json` is the manifest,
 * anything else is text. Each list keeps the order git printed.
 * @returns {{ assets: string[], manifest: string[], text: string[] }}
 */
export function classifyConflicts(paths) {
  const out = { assets: [], manifest: [], text: [] };
  for (const p of paths ?? []) {
    const path = String(p);
    if (path.startsWith('Content/')) out.assets.push(path);
    else if (path === 'lore-manifest.json') out.manifest.push(path);
    else out.text.push(path);
  }
  return out;
}

/**
 * What a resume check does with a branch, from its lore-manifest.json text (#199). A legacy manifest (no top-level
 * lore_revision) is merged with the default branch; anything else is left alone. A missing or unparseable file is
 * left alone too: the Resolve manifest step names that problem, and a merge would not fix it.
 * @returns {{ action: 'merge'|'unchanged', reason: string }}
 */
export function resumePlan(text) {
  let m;
  try { m = JSON.parse(text); } catch { return { action: 'unchanged', reason: 'lore-manifest.json is missing or not JSON; the Resolve manifest step names the problem' }; }
  if (isLegacyManifest(m)) return { action: 'merge', reason: 'legacy manifest (no top-level lore_revision)' };
  return { action: 'unchanged', reason: 'the manifest already has the current shape' };
}
