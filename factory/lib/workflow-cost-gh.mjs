// The GitHub side of the Workflow cost (#179, WP1): the Actions runs and jobs in a window, read through the
// client's req (the runs and jobs endpoints return objects, not arrays, so paged() does not apply). Pure
// decisions are in workflow-cost.mjs. Nothing here writes to GitHub.

import { attributes, inWindow, workflowCost, ledgerWakes, agentOfJob, jobMinutes, REVIEWER_AGENTS } from './workflow-cost.mjs';

const PAGE = 100;
const MAX_PAGES = 30;
/** Jobs and commit reads in flight at once: 3, so a burst stays under the secondary rate limit (a burst at 6 got a 403 in #179). */
const CONCURRENCY = 3;

/** Every item of a list endpoint that answers { <key>: [...], total_count }. A short page ends the list. */
async function listAll(gh, path, key) {
  const out = [];
  const sep = path.includes('?') ? '&' : '?';
  for (let page = 1; page <= MAX_PAGES; page++) {
    const data = await gh.req('GET', `${path}${sep}per_page=${PAGE}&page=${page}`);
    const batch = data?.[key] ?? [];
    out.push(...batch);
    if (batch.length < PAGE || out.length >= (data?.total_count ?? 0)) break;
  }
  return out;
}

/** Map with at most `limit` calls in flight; results keep the input order. */
export async function mapLimit(items, limit, fn) {
  const out = new Array(items.length);
  let next = 0;
  const worker = async () => { while (next < items.length) { const k = next++; out[k] = await fn(items[k], k); } };
  await Promise.all(Array.from({ length: Math.min(limit, items.length) }, worker));
  return out;
}

/**
 * The most runs one runs-list query returns. GitHub stops the list at this many, newest first, so a window with more
 * than this is not read whole: a query that comes back at the cap is split in half and read again.
 */
export const RUN_LIST_CAP = 1000;
const DAY_MS = 864e5;
const iso = (ms) => new Date(ms).toISOString().replace(/\.\d{3}Z$/, 'Z');

/**
 * Every workflow run created in [from, to] (ISO times, default now), each once. Read by the day, and any slice that
 * hits RUN_LIST_CAP is halved and read again, so a busy window is never cut short.
 */
export async function listRuns(gh, from, to = new Date().toISOString()) {
  const out = new Map();
  const walk = async (a, b) => {
    const batch = await listAll(gh, `/repos/{repo}/actions/runs?created=${encodeURIComponent(`${iso(a)}..${iso(b)}`)}`, 'workflow_runs');
    if (batch.length >= RUN_LIST_CAP && b - a > 60000) {
      const mid = Math.floor((a + b) / 2);
      await walk(a, mid);
      await walk(mid, b);
      return;
    }
    for (const r of batch) out.set(r.id, r);
  };
  const start = Date.parse(from);
  const end = Date.parse(to);
  for (let a = start; a < end; a += DAY_MS) await walk(a, Math.min(a + DAY_MS, end));
  return [...out.values()];
}

/** The jobs of one run. */
export const jobsOf = (gh, runId) => listAll(gh, `/repos/{repo}/actions/runs/${runId}/jobs`, 'jobs');

/** Runs with their jobs. `pick(run)` decides which runs need their jobs read (a job read costs one request each). */
export async function readPairs(gh, runs, pick = () => true) {
  return mapLimit(runs, CONCURRENCY, async (run) => ({ run, jobs: pick(run) ? await jobsOf(gh, run.id) : [] }));
}

/**
 * The subject a PR's cost is read for: its number, its branch, its commits, its linked issue (number and title) and the
 * window. `runIds` are the ids the ledger already holds, so a run the factory recorded stays attributed to the PR.
 */
export async function subjectFor(gh, { number, facts, ledgerRuns = [], now = new Date().toISOString() }) {
  const issueNo = facts.issue ?? null;
  const issue = issueNo ? await gh.req('GET', `/repos/{repo}/issues/${issueNo}`).catch(() => null) : null;
  return {
    number,
    branch: facts.head_ref ?? null,
    shas: facts.shas ?? [],
    headSha: facts.head_sha ?? null,
    issue: issueNo,
    issueTitle: issue?.title ?? null,
    runIds: ledgerRuns.map((r) => String(r.run_id ?? '')).filter(Boolean),
    window: { from: issue?.created_at ?? facts.created_at, to: facts.merged_at ?? facts.closed_at ?? now },
  };
}

/**
 * How many merge-commit pushes woke a reviewer. A reviewer job that ran on a synchronize whose head is a merge commit
 * (more than one parent) is a merge-only wake that merge-only.mjs should have carried. Each sha is read once.
 */
export async function mergeWakes(gh, pairs) {
  const parents = new Map();
  let count = 0;
  for (const { run, jobs } of pairs) {
    if (!/pull_request\.synchronize$/.test(run.event ?? '') || !run.head_sha) continue;
    if (!jobs.some((j) => REVIEWER_AGENTS.includes(agentOfJob(j)) && j.conclusion !== 'skipped')) continue;
    if (!parents.has(run.head_sha)) {
      const commit = await gh.req('GET', `/repos/{repo}/commits/${run.head_sha}`).catch(() => null);
      parents.set(run.head_sha, commit?.parents?.length ?? null);
    }
    if (parents.get(run.head_sha) > 1) count++;
  }
  return count;
}

/**
 * The Workflow cost block of one PR, read now, for the card. Throws when a read fails: the caller records the cause
 * and the card shows `–` with it. `facts` is fetchFacts' PR facts (head_ref, shas, head_sha, issue, created_at, ...).
 */
export async function workflowCostFor(gh, { number, facts, ledgerRuns = [], now = new Date().toISOString() }) {
  const subject = await subjectFor(gh, { number, facts, ledgerRuns, now });
  const runs = await listRuns(gh, subject.window.from, subject.window.to);
  const pairs = await readPairs(gh, runs, (run) => inWindow(run, subject.window) && Boolean(attributes(run, subject)));
  const block = workflowCost({ pairs, subject });
  return {
    ...block,
    ...ledgerWakes(ledgerRuns),
    merge_only_wakes: await mergeWakes(gh, pairs.filter(({ run }) => attributes(run, subject))).catch(() => null),
    computed_at: now,
  };
}

/**
 * Several merged PRs read together, for the baseline. One run list over the widest window. Jobs are read only for the
 * runs a PR claims (the per-PR figures need them) and for failed Factory CI runs (their minutes are the window's CI
 * cost). Every other run is counted from the list with no jobs, so its minutes are not read and the Unattributed line
 * shows no minutes. This is the cost control: a run's job list is one request, and an unclaimed run's minutes are not
 * needed for any figure in the baseline. `prs` is [{ number, facts }] (fetchFacts' PR facts).
 * Returns { blocks: [{ number, workflow }], pairs (every run in the window; unread runs have no jobs), unattributed }.
 */
export async function measureMerged(gh, prs, { now = new Date().toISOString() } = {}) {
  const subjects = await mapLimit(prs, CONCURRENCY, (p) => subjectFor(gh, { number: p.number, facts: p.facts, now }));
  if (!subjects.length) return { blocks: [], pairs: [], unattributed: { runs: 0, minutes: null, causes: [] } };
  const from = subjects.map((s) => s.window.from).sort()[0];
  const runs = await listRuns(gh, from, now);
  const claimedBy = (run) => subjects.some((s) => attributes(run, s));
  const readJobs = (run) => claimedBy(run) || (run.name === 'Factory CI' && run.conclusion === 'failure');
  const read = await readPairs(gh, runs.filter(readJobs));
  const unread = runs.filter((run) => !readJobs(run)).map((run) => ({ run, jobs: [], unread: true }));
  const pairs = [...read, ...unread];
  const blocks = [];
  for (const s of subjects) {
    const mine = pairs.filter(({ run }) => attributes(run, s));
    const block = { ...workflowCost({ pairs, subject: s }), merge_only_wakes: await mergeWakes(gh, mine).catch(() => null), computed_at: now };
    blocks.push({ number: s.number, workflow: block });
  }
  const loose = pairs.filter(({ run }) => !claimedBy(run) && inWindow(run, { from, to: now }));
  return { blocks, pairs, unattributed: countLoose(loose) };
}

/** The Unattributed line from runs alone: a count and the top causes. Minutes are null (not read), not zero. */
function countLoose(loose) {
  const causes = {};
  for (const { run } of loose) { const k = `${run.name ?? '?'} / ${run.event ?? '?'}`; causes[k] = (causes[k] ?? 0) + 1; }
  return { runs: loose.length, minutes: null, causes: Object.entries(causes).sort((a, b) => b[1] - a[1]).slice(0, 5).map(([cause, n]) => ({ cause, runs: n })) };
}

/** The Unattributed line's figures: runs, minutes on both lanes, and the top causes (workflow / event). */
function summarizeLoose(loose) {
  const minutes = loose.reduce((a, { jobs }) => a + jobs.reduce((b, j) => b + (j.conclusion === 'skipped' ? 0 : jobMinutes(j)), 0), 0);
  const causes = {};
  for (const { run } of loose) { const k = `${run.name ?? '?'} / ${run.event ?? '?'}`; causes[k] = (causes[k] ?? 0) + 1; }
  return { runs: loose.length, minutes: Math.round(minutes * 10) / 10, causes: Object.entries(causes).sort((a, b) => b[1] - a[1]).slice(0, 5).map(([cause, n]) => ({ cause, runs: n })) };
}

/**
 * Runs in the report's window that no item claims: not a PR's, not a ledger's run, and not on a factory/ branch (those
 * belong to an issue or PR, which the report either shows or leaves out on purpose).
 * Used for the report's Unattributed line. `items` are collect()'s items; their ledgers carry the run ids.
 */
export async function unattributedIn(gh, items, { now = new Date().toISOString() } = {}) {
  const subjects = items.map((i) => ({
    number: i.number,
    runIds: [...(i.ledger?.runs ?? []).map((r) => String(r.run_id ?? '')), ...(i.ledger?.workflow?.run_ids ?? [])].filter(Boolean),
  }));
  const starts = items.map((i) => i.facts?.created_at).filter(Boolean).sort();
  if (!starts.length) return { runs: 0, minutes: 0, causes: [] };
  const runs = await listRuns(gh, starts[0], now);
  const loose = runs.filter((run) => !subjects.some((s) => attributes(run, s)) && !(run.pull_requests ?? []).length && !/^factory\//.test(run.head_branch ?? ''));
  const pairs = await readPairs(gh, loose);
  return summarizeLoose(pairs);
}

