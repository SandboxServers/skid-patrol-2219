// Merge-only pushes: a push that only merges the base branch into a factory pull request leaves the pull
// request's own change where it was, so the reviews of the previous head still describe what the PR does.
//
// "The PR's own change" is the PR patch: the diff from the merge base to the head, with the hunk headers,
// context lines and "no newline" markers dropped. Only the added and removed lines, the file paths, the
// statuses and the renames count. So main changing lines next to the PR's lines does not change it, but a
// hand-resolved conflict that edits the PR's own lines does. Pure: no I/O. The reads are in merge-only-gh.mjs.
//
// The verdict fails closed. Any fact that cannot be read, any file list that may be truncated, and any file
// without a patch (other than a pure rename) means the reviewers are woken as before.

import { createHash } from 'node:crypto';
import { STATUS } from './config.mjs';

/** The compare API returns at most this many files; a list this long may be cut short, so it proves nothing. */
export const COMPARE_FILE_LIMIT = 300;

/** The description a carried status carries: the head that was actually reviewed, then the original text. */
export const CARRIED_PREFIX_RE = /^Carried forward from ([0-9a-f]{7,40}): /;
export const carriedFromOf = (description) => String(description ?? '').match(CARRIED_PREFIX_RE)?.[1] ?? null;
export const reviewText = (description) => String(description ?? '').replace(CARRIED_PREFIX_RE, '');

/**
 * The description of a carried status. `from` is the full SHA of the head that was reviewed (a chained carry keeps
 * the original one). At most 140 characters, the GitHub limit.
 */
export function carriedDescription(from, description) {
  return `Carried forward from ${String(from).slice(0, 7)}: ${reviewText(description)}`.slice(0, 140);
}

/** The lines of a patch that a fingerprint keeps: added and removed lines, in order. */
export const changedLines = (patch) => String(patch).split('\n').filter((l) => l.startsWith('+') || l.startsWith('-'));

const byText = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

/**
 * The fingerprint of a PR's own change, from the compare API's file list. `{ ok: false, reason }` when it cannot
 * be proven (missing list, possibly truncated, a file without a patch that is not a pure rename).
 */
export function patchFingerprint(files) {
  if (!Array.isArray(files)) return { ok: false, reason: 'the file list is missing' };
  if (files.length >= COMPARE_FILE_LIMIT) return { ok: false, reason: `the file list may be truncated (${files.length} files)` };
  const entries = [];
  for (const f of files) {
    const path = f?.filename;
    if (typeof path !== 'string' || !path) return { ok: false, reason: 'a file has no name' };
    const status = String(f.status ?? '');
    const hasPatch = typeof f.patch === 'string';
    // A pure rename has no patch because nothing in it changed; any other file without one (binary, mode-only) is unproven.
    if (!hasPatch && !(status === 'renamed' && f.changes === 0)) return { ok: false, reason: `no patch for ${path}` };
    entries.push({ path, from: f.previous_filename ?? null, status, lines: hasPatch ? changedLines(f.patch) : [] });
  }
  entries.sort((a, b) => byText(a.path, b.path) || byText(a.from ?? '', b.from ?? ''));
  return { ok: true, hash: createHash('sha256').update(JSON.stringify(entries)).digest('hex'), files: entries.length };
}

const COMPLETED = new Set(['success', 'failure']);
const completed = (s) => Boolean(s) && COMPLETED.has(s.state);

/**
 * Facts in, decision out. `facts`:
 *   before, after        patchFingerprint results for the previous head and the new head
 *   beforeSha            the previous head (the new head's first parent)
 *   codeReview, originality  the latest status of each on the previous head: { state, description, createdAt } or null
 *   touchesOriginality   the PR changes story or art-brief paths (originality was woken for it)
 *   pinnedSince          true when a contract pin is newer than the code-review status, null when unknown
 *   blocking             open blocking review threads now, or null when unreadable
 *   error                a read that failed outright, or null
 * Returns { skip: true, from7, statuses, reason } or { skip: false, reason } (wake the reviewers as today).
 */
export function mergeOnlyVerdict(facts = {}) {
  const wake = (reason) => ({ skip: false, reason });
  if (facts.error) return wake(facts.error);
  for (const [label, fp] of [['previous head', facts.before], ['new head', facts.after]]) {
    if (!fp?.ok) return wake(`could not prove the PR's own change is unchanged (${label}: ${fp?.reason ?? 'not read'})`);
  }
  if (facts.before.hash !== facts.after.hash) return wake("the PR's own change differs from the previous head");
  const review = facts.codeReview;
  if (!review) return wake('no code-review status on the previous head');
  if (!completed(review)) return wake(`code-review on the previous head is ${review.state}`);
  if (facts.touchesOriginality && !completed(facts.originality)) return wake('originality on the previous head is missing or pending');
  if (facts.pinnedSince !== false) return wake(facts.pinnedSince === true ? 'the contract was pinned after the review' : 'the contract pins could not be read');
  if (typeof facts.blocking !== 'number') return wake('the review threads could not be read');
  if (review.state === 'success' && facts.blocking > 0) return wake('a blocking review thread is open on a passing review');

  // A failing review stays failing (its blocking points still stand); a passing one stays passing only with no thread open.
  const carry = (s, context) => ({ context, state: s.state, description: carriedDescription(carriedFromOf(s.description) ?? facts.beforeSha, s.description) });
  const statuses = [carry(review, STATUS.codeReview)];
  if (facts.touchesOriginality) statuses.push(carry(facts.originality, STATUS.originality));
  const from = carriedFromOf(review.description) ?? facts.beforeSha;
  const from7 = String(from).slice(0, 7);
  return { skip: true, from7, statuses, reason: `merge-only push: the PR's own change is unchanged; review carried from ${from7}` };
}

/** Did a ping already go out for an earlier head of this PR's carried review? (The quiet ping's test.) */
export const PING_RE = /<!--\s*skid-factory:ready sha=([0-9a-f]{40})\s*-->/g;
export function pingedBefore(comments, from, sha) {
  if (!from) return false;
  return comments.some((b) => [...String(b ?? '').matchAll(PING_RE)].some((m) => m[1] !== sha && m[1].startsWith(from)));
}
