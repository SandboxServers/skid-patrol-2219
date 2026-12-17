// Resume check (#199): bring a legacy-manifest work branch onto the current default branch before its agent runs.
//
// A factory/* branch cut before #198 carries a lore-manifest.json in the legacy shape (no top-level lore_revision).
// The Lore sync refuses that shape, so the agent would fail at Lore content. This check merges origin/<default> into
// the branch with --no-ff, so the branch's own commits stay ancestors, and pushes the result as a fast-forward
// (--force-with-lease against the tip it read). It never rebases.
//
// A branch whose manifest is already current is left alone. Any conflict (a Content/** asset, lore-manifest.json or a
// text file) aborts the merge and pushes nothing: the run gets out/infra.json as manifest_invalid, naming the paths,
// and a human resolves the merge.
//
// Only git runs here. The token, when given, is passed through GIT_CONFIG_* environment variables, never in a URL or
// in argv, so git error text cannot print it.

import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { classifyConflicts, resumePlan } from './manifest-schema.mjs';
import { describeClass } from './infra.mjs';

const MERGE_AUTHOR = ['-c', 'user.name=skid-factory', '-c', 'user.email=skid-factory@users.noreply.github.com'];

/** Run git and return its outcome. Never throws: the caller decides what a failure means. */
export function git(args, { cwd, token, remote = 'origin' } = {}) {
  const env = { ...process.env, GIT_TERMINAL_PROMPT: '0' };
  if (token) {
    const basic = Buffer.from(`x-access-token:${token}`).toString('base64');
    Object.assign(env, { GIT_CONFIG_COUNT: '1', GIT_CONFIG_KEY_0: 'http.https://github.com/.extraheader', GIT_CONFIG_VALUE_0: `AUTHORIZATION: basic ${basic}` });
  }
  const r = spawnSync('git', args, { cwd, env, encoding: 'utf8' });
  return { ok: r.status === 0, status: r.status, out: (r.stdout ?? '').trim(), err: (r.stderr ?? '').trim(), remote };
}

/**
 * Check one factory branch and merge the default branch in when its manifest is legacy.
 * @returns {{ status: 'absent'|'unchanged'|'merged'|'conflict', branch: string, tip?: string, head?: string, reason: string, conflicts?: object, infra?: object }}
 */
export function resumeCheck({ branch, defaultBranch, cwd = process.cwd(), remote = 'origin', out = 'out', runner = null, slot = null, attempt = 1, token = null } = {}) {
  const g = (args, extra = {}) => git(args, { cwd, token, remote, ...extra });
  const must = (args, what, extra) => {
    const r = g(args, extra);
    if (!r.ok) throw new Error(`${what} failed: ${r.err || r.out || `exit ${r.status}`}`);
    return r.out;
  };

  const heads = g(['ls-remote', '--heads', remote, `refs/heads/${branch}`]);
  if (!heads.ok) throw new Error(`ls-remote ${branch} failed: ${heads.err || heads.status}`);
  if (!heads.out) return { status: 'absent', branch, reason: `${branch} is not on ${remote}; nothing to resume` };

  must(['fetch', '--no-tags', remote, `+refs/heads/${defaultBranch}:refs/remotes/${remote}/${defaultBranch}`], 'fetch of the default branch');
  must(['fetch', '--no-tags', remote, `+refs/heads/${branch}:refs/remotes/${remote}/${branch}`], `fetch of ${branch}`);
  const tip = must(['rev-parse', `refs/remotes/${remote}/${branch}^{commit}`], `rev-parse of ${branch}`);

  const show = g(['show', `${tip}:lore-manifest.json`]);
  const plan = resumePlan(show.ok ? show.out : null);
  if (plan.action !== 'merge') return { status: 'unchanged', branch, tip, reason: plan.reason };

  // The merge runs in a detached worktree of the branch tip, so the checkout the run uses is not touched here.
  const work = mkdtempSync(join(tmpdir(), 'skid-resume-'));
  try {
    must(['worktree', 'add', '--detach', work, tip], 'worktree add');
    const w = { cwd: work, token, remote };
    const merged = git([...MERGE_AUTHOR, 'merge', '--no-ff', '--no-edit', `refs/remotes/${remote}/${defaultBranch}`], w);
    if (!merged.ok) {
      const unmerged = git(['diff', '--name-only', '--diff-filter=U'], w).out.split('\n').filter(Boolean);
      git(['merge', '--abort'], w);
      const conflicts = classifyConflicts(unmerged);
      const cls = describeClass('manifest_invalid', { runner, slot, infraAttempt: Number(attempt) || 1, check: 'manifest' });
      const infra = { ...cls, failed_step: 'Resolve manifest', branch, default_branch: defaultBranch, conflicts };
      mkdirSync(out, { recursive: true });
      writeFileSync(join(out, 'infra.json'), JSON.stringify(infra, null, 2));
      const named = unmerged.length ? unmerged.join(', ') : 'no unmerged paths listed';
      return { status: 'conflict', branch, tip, conflicts, infra, reason: `merging ${defaultBranch} into ${branch} conflicts (${named}); nothing pushed` };
    }
    const head = must(['rev-parse', 'HEAD'], 'rev-parse of the merge', w);
    // The merge must sit on the tip we read, or the push would not be a fast-forward.
    must(['merge-base', '--is-ancestor', tip, head], 'ancestor check', w);
    must(['push', `--force-with-lease=refs/heads/${branch}:${tip}`, remote, `HEAD:refs/heads/${branch}`], `push of ${branch}`, w);
    return { status: 'merged', branch, tip, head, reason: `merged ${defaultBranch} into ${branch} (fast-forward from ${tip.slice(0, 12)})` };
  } finally {
    git(['worktree', 'remove', '--force', work], { cwd });
    rmSync(work, { recursive: true, force: true });
  }
}
