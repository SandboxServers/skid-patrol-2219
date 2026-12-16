// What a Factory CI run must check (#179, WP3). A push to a pull request head whose only new commits are the factory's,
// and which changes no file the checks read, cannot change what the heavy jobs check, but only if the previous head's
// own checks actually passed: then the previous head's results still stand for the same tree. A previous head whose
// Factory CI run was cancelled (superseded), failed, still running or unreadable does not stand, so the checks run in
// full. Then `harness` and `unreal` are skipped through the scope outputs. A skipped job reports success for the
// required checks, as it does for a docs-only change. Anything unknown counts as code.

import { HARNESS_PATHS, PERF_PATHS } from './config.mjs';

/** Files the heavy CI jobs read: the harness (tests, story data, originality, docs), the Unreal build and Content. */
export const reachesCi = (f) => HARNESS_PATHS.some((re) => re.test(f)) || PERF_PATHS.some((re) => re.test(f)) || /^Content\//.test(f);

/** Does the game (the Unreal build and its tests) need a run for this file? */
export const reachesGame = (f) => PERF_PATHS.some((re) => re.test(f)) || /^Content\//.test(f);

/** A commit the factory made, by its git identity (the jobs that commit set `skid-factory`). */
export function isFactoryIdentity(name, email) {
  return /^skid-factory$/i.test(String(name ?? '')) || /skid-factory@/i.test(String(email ?? ''));
}

/**
 * True when the new commits (previous head..head) are all the factory's and change no file the checks read. Unknown
 * commit files or authors, or an empty range, are never bot-only. This alone does not skip anything: see scopeDecision.
 */
export function onlyFactoryNoCodeCommits({ commitFiles = null, commitAuthors = null } = {}) {
  const botOnly = Array.isArray(commitAuthors) && commitAuthors.length > 0 && commitAuthors.every((a) => isFactoryIdentity(a.name, a.email));
  const newCode = !Array.isArray(commitFiles) || commitFiles.length === 0 || commitFiles.some(reachesCi);
  return botOnly && !newCode;
}

/**
 * The previous head's own Factory CI run, from `gh api repos/<repo>/actions/workflows/factory-ci.yml/runs?event=pull_request
 * &head_sha=<previous>`. Its checks stand only when the newest such run for that exact head is completed with conclusion
 * `success`. A cancelled, failed, running, missing or unreadable run returns false, so the skip never applies.
 */
export function previousCiPassed(body, previousSha) {
  const runs = body && Array.isArray(body.workflow_runs) ? body.workflow_runs : null;
  if (!runs || !previousSha) return false;
  const forHead = runs.filter((r) => r && r.event === 'pull_request' && r.head_sha === previousSha);
  forHead.sort((a, b) => String(b.created_at ?? '').localeCompare(String(a.created_at ?? '')));
  const newest = forHead[0];
  return Boolean(newest) && newest.status === 'completed' && newest.conclusion === 'success';
}

/**
 * The scope decision. `prFiles` is the pull request's whole diff (base..head), read as before. `commitFiles` and
 * `commitAuthors` describe only the new commits (previous head..head); both are null when they cannot be read.
 * `previousCi` is true only when the previous head's Factory CI passed (previousCiPassed). It defaults to false, so
 * without it nothing is skipped. Returns { runtime, harness, reason }: runtime drives the Windows build, harness the
 * hosted checks.
 */
export function scopeDecision({ prFiles, commitFiles = null, commitAuthors = null, previousCi = false }) {
  const prRuntime = prFiles.length === 0 || prFiles.some(reachesGame);
  if (onlyFactoryNoCodeCommits({ commitFiles, commitAuthors })) {
    if (previousCi === true) return { runtime: false, harness: false, reason: 'the only new commits are the factory\'s and change no checked file; the previous head\'s Factory CI passed, so its results stand' };
    return { runtime: prRuntime, harness: true, reason: 'the only new commits are the factory\'s and change no checked file, but the previous head\'s Factory CI did not pass; running the checks' };
  }
  return { runtime: prRuntime, harness: true, reason: prRuntime ? 'the change reaches the game' : 'no runtime path changed' };
}

/** `git log --format=%an%x09%ae` lines to authors. Empty input yields []. */
export function parseAuthors(text) {
  return String(text ?? '').split('\n').map((l) => l.trim()).filter(Boolean).map((l) => {
    const [name = '', email = ''] = l.split('\t');
    return { name, email };
  });
}
