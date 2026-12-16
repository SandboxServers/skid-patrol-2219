// What a Factory CI run must check (#179, WP3). A push to a pull request head whose only new commits are the factory's
// own, and which changes no file the checks read, cannot change what the heavy jobs check: the previous head's results
// still stand for the same tree. Then `harness` and `unreal` are skipped through the scope outputs. A skipped job
// reports success for the required checks, as it does for a docs-only change. Anything unknown counts as code.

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
 * The scope decision. `prFiles` is the pull request's whole diff (base..head), read as before. `commitFiles` and
 * `commitAuthors` describe only the new commits (previous head..head); both are null when they cannot be read.
 * Returns { runtime, harness, reason }: runtime drives the Windows build, harness the hosted checks.
 */
export function scopeDecision({ prFiles, commitFiles = null, commitAuthors = null }) {
  const prRuntime = prFiles.length === 0 || prFiles.some(reachesGame);
  const botOnly = Array.isArray(commitAuthors) && commitAuthors.length > 0 && commitAuthors.every((a) => isFactoryIdentity(a.name, a.email));
  const newCode = !Array.isArray(commitFiles) || commitFiles.length === 0 || commitFiles.some(reachesCi);
  if (botOnly && !newCode) return { runtime: false, harness: false, reason: 'the only new commits are the factory\'s and change no checked file; the previous head\'s results stand' };
  return { runtime: prRuntime, harness: true, reason: prRuntime ? 'the change reaches the game' : 'no runtime path changed' };
}

/** `git log --format=%an%x09%ae` lines to authors. Empty input yields []. */
export function parseAuthors(text) {
  return String(text ?? '').split('\n').map((l) => l.trim()).filter(Boolean).map((l) => {
    const [name = '', email = ''] = l.split('\t');
    return { name, email };
  });
}
