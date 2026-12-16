// Incremental review, part 2a-i (#122): the GitHub reads and the record write that feed review-round.mjs.
// Every function takes an injected `gh` client (req, paged, gql, repo), so tests run with a fake. Nothing here is
// called by cmdRun or cmdApply yet, and with INCREMENTAL_REVIEW_ENABLED false reviewRoundContext makes no calls.
// Design and trigger list: docs/factory.md#incremental-review.

import { factoryBotLogin, INCREMENTAL_REVIEW_ENABLED, REVIEW_BOUNDARY_PATHS, INCREMENTAL_THRESHOLDS } from './config.mjs';
import { readThreads } from './github.mjs';
import {
  decideReviewMode, pinHashes, readRecord, recordCommentId, RECORD_MAX_CHARS,
} from './review-round.mjs';

/** Is `ancestor` an ancestor of `head`? A 404 (an unknown or rewritten SHA) is "no"; other errors propagate. */
export async function isAncestor(gh, ancestor, head) {
  if (!ancestor || !head) return false;
  const cmp = await gh.req('GET', `/repos/{repo}/compare/${ancestor}...${head}`).catch((e) => {
    if (/ -> 404\b/.test(String(e?.message ?? ''))) return null;
    throw e;
  });
  return cmp?.status === 'ahead' || cmp?.status === 'identical';
}

/** The PR's issue comments, oldest first: { id, author, body }. */
export async function prComments(gh, number) {
  const rows = await gh.paged(`/repos/{repo}/issues/${number}/comments`);
  return rows.map((c) => ({ id: c.id, author: c.user?.login ?? '', body: c.body ?? '' }));
}

/** The PR's own files against its merge-base, with patches: { path, status, sha, patch }. */
export async function prPatches(gh, number) {
  const rows = await gh.paged(`/repos/{repo}/pulls/${number}/files`);
  return rows.map((f) => ({ path: f.filename, status: f.status ?? 'modified', sha: f.sha ?? null, patch: f.patch ?? null }));
}

const FAILING_STATES = new Set(['failure', 'error']);

/** The names of the failing commit statuses on a head SHA (the latest status per context). */
export async function failingChecks(gh, sha) {
  const combined = await gh.req('GET', `/repos/{repo}/commits/${sha}/status`);
  return (combined?.statuses ?? []).filter((s) => FAILING_STATES.has(s.state)).map((s) => String(s.context));
}

/**
 * What a review round needs to decide its mode. With the switch off it returns the full decision and makes no
 * GitHub calls at all. With the switch on, every read that fails makes the record untrusted (or the threads
 * unreadable), so the round is full. `pins` is the run's pins record ({brief, plan, amendments}).
 */
export async function reviewRoundContext({
  gh,
  pr,
  head,
  pins = {},
  bot = factoryBotLogin(),
  enabled = INCREMENTAL_REVIEW_ENABLED,
  thresholds = INCREMENTAL_THRESHOLDS,
  boundary = REVIEW_BOUNDARY_PATHS,
  auditSample = false,
} = {}) {
  if (!enabled) {
    return { decision: decideReviewMode({ enabled: false }), record: null, threads: [], files: [], threadsReadable: true };
  }
  let record;
  try {
    record = readRecord({ comments: await prComments(gh, pr), bot, pr });
  } catch {
    record = { status: 'untrusted', reason: 'comments-unreadable' };
  }

  let threads = [];
  let threadsReadable = true;
  try {
    threads = await readThreads(gh, pr, bot);
  } catch {
    threadsReadable = false;
  }

  let files = [];
  try {
    files = await prPatches(gh, pr);
  } catch {
    // Without the files the changed set is unknown: the round is full.
    record = { status: 'untrusted', reason: 'files-unreadable' };
  }

  let ancestor = null;
  if (record.status === 'ok') {
    try {
      ancestor = await isAncestor(gh, record.record.head, head);
    } catch {
      ancestor = null;
    }
  }

  const decision = decideReviewMode({
    enabled: true,
    record,
    head,
    ancestor,
    threadsReadable,
    pins: pinHashes(pins),
    files,
    thresholds,
    boundary,
    auditSample,
  });
  return { decision, record, threads, files, threadsReadable };
}

/**
 * The effects that store a review-round record after a full review. The marker is the buildRecord() marker; when it
 * is null (the record is over RECORD_MAX_CHARS) an invalid marker is written instead, so the next round reads it
 * as untrusted and runs in full. An existing bot record comment is edited in place; a second one is never posted.
 */
export function reviewRecordEffects({ pr, marker, comments = [], bot = factoryBotLogin(), summary = '' }) {
  const existing = recordCommentId({ comments, bot });
  const body = marker
    ? `Review-round record${summary ? `: ${summary}` : ''}\n\n${marker}`
    : `Review-round record not stored: it is over ${RECORD_MAX_CHARS} characters, so the next round runs in full.\n\n<!-- skid-factory:review-round v=1 data= -->`;
  return existing
    ? [{ op: 'updateComment', id: existing, body }]
    : [{ op: 'comment', issue: pr, body }];
}
