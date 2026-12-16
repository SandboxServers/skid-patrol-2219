// Workflow cost of one delivered PR (#179, WP1): how many workflow runs it started, how many were skipped, cancelled
// or failed, how many runner minutes ran on each lane, and how many agent wakes were recovery rather than new work.
// Built from the Actions API (runs and jobs) and the ledger. Nothing here calls a model, and nothing here decides a
// wake: it only measures. Pure: no I/O. The reads are in workflow-cost-gh.mjs.
//
// Two lanes are kept apart and never priced: hosted minutes (ubuntu-latest) and self-hosted minutes (the Windows box).
// Queue time is shown separately and is not counted as minutes.

import { WORKFLOW_BUDGET } from './config.mjs';

export const WORKFLOW_COST_VERSION = 1;
/** Agents that review a PR's change. Their wakes after the first review are the re-review triggers. */
export const REVIEWER_AGENTS = Object.freeze(['code-reviewer', 'test-engineer', 'originality-reviewer']);
/** Run ids kept per block: enough to tell which runs a later report already claimed, bounded for the comment size. */
const RUN_ID_KEEP = 200;
const FACTORY_WORKFLOW = 'Factory';

const sum = (xs) => xs.reduce((a, b) => a + b, 0);
const r1 = (n) => Math.round(n * 10) / 10;

/** The lane a job ran on: self-hosted when its labels say so, hosted for any other runner label, else unknown. */
export function laneOf(labels) {
  const l = Array.isArray(labels) ? labels : [];
  if (l.includes('self-hosted')) return 'self_hosted';
  return l.length ? 'hosted' : null;
}

/** Minutes a job ran: completed minus started. A skipped job has zero-length timestamps, so it costs nothing. */
export function jobMinutes(job) {
  const a = Date.parse(job?.started_at);
  const b = Date.parse(job?.completed_at);
  if (!Number.isFinite(a) || !Number.isFinite(b) || b <= a) return 0;
  return (b - a) / 60000;
}

/** Seconds a job waited for a runner: started minus created. Shown separately, never added to minutes. */
export function jobQueueSeconds(job) {
  const c = Date.parse(job?.created_at);
  const s = Date.parse(job?.started_at);
  if (!Number.isFinite(c) || !Number.isFinite(s) || s <= c) return 0;
  return (s - c) / 1000;
}

/** An agent job is one named agent-… (the matrix jobs of factory.yml). Skipped means the router woke no such agent. */
export const isAgentJob = (job) => /^agent/.test(job?.name ?? '') && job?.conclusion !== 'skipped';

/**
 * The agent a matrix job ran, or null. The API names a matrix job with its matrix values in brackets, the agent first:
 * "agent-windows (content-builder, windows, sonnet, medium, ...)". Checked against the live API by the baseline.
 */
export function agentOfJob(job) {
  return /^agent/.test(job?.name ?? '') ? (String(job.name).match(/^agent[a-z-]* \(([a-z][a-z0-9-]*)[,)\s]/)?.[1] ?? null) : null;
}

/** One run in the card's terms: its conclusion, minutes per lane, queue time, failed jobs and whether it woke an agent. */
export function summarizeRun(run, jobs = [], subject = {}) {
  const lanes = { hosted: 0, self_hosted: 0 };
  let queue = 0;
  let skippedJobs = 0;
  for (const j of jobs) {
    const lane = laneOf(j.labels);
    const m = jobMinutes(j);
    if (lane && m > 0) lanes[lane] += m;
    queue += jobQueueSeconds(j);
    if (j.conclusion === 'skipped') skippedJobs++;
  }
  const headMoved = Boolean(subject.headSha && run.head_sha && run.head_sha !== subject.headSha);
  return {
    id: String(run.id),
    workflow: run.name ?? null,
    event: run.event ?? null,
    conclusion: run.conclusion ?? null,
    // A cancelled run on a head that has since moved was superseded (concurrency cancels it); any other cancel is "other".
    cancel: run.conclusion === 'cancelled' ? (headMoved ? 'superseded' : 'other') : null,
    jobs: jobs.length,
    skipped_jobs: skippedJobs,
    failed_jobs: jobs.filter((j) => j.conclusion === 'failure').map((j) => j.name ?? '?'),
    minutes_hosted: lanes.hosted,
    minutes_self_hosted: lanes.self_hosted,
    queue_s: Math.round(queue),
    woke_agent: jobs.some(isAgentJob),
  };
}

/**
 * Whether a run belongs to a subject, and by which rule (or false). Rules, first match wins:
 *   the run names the subject's pull request;
 *   its head SHA is one of the pull request's commits;
 *   its head branch is the pull request's branch (factory/issue-<n> or a human branch);
 *   it is an issue event whose display title is the linked issue's title;
 *   its id is one the ledger already holds for this subject.
 * A subject: { number, branch, shas, issue, issueTitle, runIds }.
 */
export function attributes(run, s) {
  if (!run || !s) return false;
  if ((run.pull_requests ?? []).some((p) => Number(p.number) === Number(s.number))) return 'pull request';
  if (s.shas?.length && s.shas.includes(run.head_sha)) return 'head commit';
  if (s.branch && run.head_branch === s.branch) return 'head branch';
  if (s.issueTitle && /^issue/.test(run.event ?? '') && run.display_title === s.issueTitle) return 'linked issue';
  if (s.runIds?.includes(String(run.id))) return 'ledger';
  return false;
}

/** A run created inside the window [from, to]. Runs without a creation time are never inside. */
export function inWindow(run, w) {
  const t = Date.parse(run?.created_at);
  return Number.isFinite(t) && t >= Date.parse(w.from) && t <= Date.parse(w.to);
}

/**
 * The card's Workflow cost block for one PR. `pairs` is [{ run, jobs }] for every run the read found (attributed or not),
 * so the same list serves the report's Unattributed line. `subject` is as in attributes(), plus `headSha` (the PR's last
 * commit) and `window` { from, to }. `wakes` (from ledgerWakes) and `computed_at` are added by the caller.
 */
export function workflowCost({ pairs, subject }) {
  const inWin = pairs.filter(({ run }) => inWindow(run, subject.window));
  const mine = inWin.filter(({ run }) => attributes(run, subject));
  const rows = mine.map(({ run, jobs }) => summarizeRun(run, jobs, subject));
  const conclusion = (c) => rows.filter((r) => r.conclusion === c).length;
  const failedByJob = {};
  for (const r of rows) for (const j of r.failed_jobs) failedByJob[j] = (failedByJob[j] ?? 0) + 1;
  const jobs = sum(rows.map((r) => r.jobs));
  const skippedJobs = sum(rows.map((r) => r.skipped_jobs));
  // Wasted: minutes a Factory run spent when no agent job ran (the route job and watchdog alone, for example).
  const wasted = rows.filter((r) => r.workflow === FACTORY_WORKFLOW && !r.woke_agent).reduce((a, r) => a + r.minutes_hosted + r.minutes_self_hosted, 0);
  const cancelled = { superseded: rows.filter((r) => r.cancel === 'superseded').length, other: rows.filter((r) => r.cancel === 'other').length };
  return {
    v: WORKFLOW_COST_VERSION,
    window: subject.window,
    sample: { runs: rows.length, jobs },
    started: rows.length,
    skipped: conclusion('skipped'),
    cancelled,
    incomplete: rows.filter((r) => r.conclusion == null).length,
    failed: { total: conclusion('failure'), by_job: failedByJob },
    minutes_hosted: r1(sum(rows.map((r) => r.minutes_hosted))),
    minutes_self_hosted: r1(sum(rows.map((r) => r.minutes_self_hosted))),
    queue_s: sum(rows.map((r) => r.queue_s)),
    skipped_job_share: jobs ? Math.round((100 * skippedJobs) / jobs) : null,
    minutes_wasted: r1(wasted),
    run_ids: mine.map(({ run }) => String(run.id)).slice(-RUN_ID_KEEP),
    // Per skipped or failed run, for the causes in a report (kept small: a successful run needs no cause).
    causes: rows.filter((r) => r.conclusion === 'skipped' || r.failed_jobs.length).map((r) => ({ workflow: r.workflow, event: r.event, conclusion: r.conclusion, failed_jobs: r.failed_jobs })),
  };
}

/**
 * The wakes a ledger records, counted by cause: recovery-induced agent runs, and reviewer wakes after the first review
 * of each reviewer (new push, fix round, rerun). A fix round is a push that follows a fixer run; a push with none is new code.
 * `merge_only` is added by the caller (it needs commit parents). Runs carry `at`, so the order is the time order.
 */
export function ledgerWakes(runs = []) {
  const ordered = [...runs].sort((a, b) => String(a.at).localeCompare(String(b.at)));
  const seen = new Set();
  const re = { new_push: 0, fix_round: 0, rerun: 0 };
  let fixed = false;
  for (const r of ordered) {
    const ev = r.event ?? '';
    if (r.agent === 'review-fixer' || r.agent === 'build-doctor') fixed = true;
    if (!REVIEWER_AGENTS.includes(r.agent)) continue;
    if (!seen.has(r.agent)) { seen.add(r.agent); continue; }   // the first review is not a re-review
    if (/(^|\.)review\.rerun$/.test(ev)) re.rerun++;
    else if (/pull_request\.synchronize$/.test(ev)) { if (fixed) re.fix_round++; else re.new_push++; fixed = false; }
  }
  const recovery = ordered.filter((r) => r.republished_from != null || r.repair === true || /(^|\.)(factory\.reconcile|infra\.retry|review\.changes)$/.test(r.event ?? '')).length;
  return { recovery_runs: recovery, re_review: re };
}

/** The median, 90th percentile and worst of the numbers given; null when there are none. Nearest rank for the p90. */
export function spread(xs) {
  const v = xs.filter((x) => Number.isFinite(x)).sort((a, b) => a - b);
  if (!v.length) return null;
  const mid = Math.floor(v.length / 2);
  const median = v.length % 2 ? v[mid] : (v[mid - 1] + v[mid]) / 2;
  return { n: v.length, median: r1(median), p90: v[Math.ceil(0.9 * v.length) - 1], worst: v[v.length - 1] };
}

/**
 * The Workflow cost table over merged PRs: spread per field, totals, the skip rate (skipped runs over started runs),
 * the PRs over budget, and the Unattributed line (`unattributed` is { runs, minutes } or null when it was not read).
 * `blocks` is [{ number, workflow }] (blocks with an error are left out by the caller and counted as unread).
 */
export function workflowSummary(blocks, { unattributed = null, budget = WORKFLOW_BUDGET } = {}) {
  const ok = blocks.filter((b) => b.workflow && !b.workflow.error).map((b) => ({ number: b.number, w: b.workflow }));
  const field = (f) => spread(ok.map((b) => f(b.w)));
  const totals = {
    started: sum(ok.map((b) => b.w.started ?? 0)), skipped: sum(ok.map((b) => b.w.skipped ?? 0)),
    cancelled: sum(ok.map((b) => (b.w.cancelled?.superseded ?? 0) + (b.w.cancelled?.other ?? 0))),
    failed: sum(ok.map((b) => b.w.failed?.total ?? 0)),
    minutes_hosted: r1(sum(ok.map((b) => b.w.minutes_hosted ?? 0))), minutes_self_hosted: r1(sum(ok.map((b) => b.w.minutes_self_hosted ?? 0))),
    minutes_wasted: r1(sum(ok.map((b) => b.w.minutes_wasted ?? 0))),
    recovery_runs: sum(ok.map((b) => b.w.recovery_runs ?? 0)),
    merge_only_wakes: sum(ok.map((b) => b.w.merge_only_wakes ?? 0)),
  };
  const causes = {};
  const failedJobs = {};
  for (const b of ok) for (const c of b.w.causes ?? []) {
    if (c.conclusion === 'skipped') causes[`${c.workflow} / ${c.event}`] = (causes[`${c.workflow} / ${c.event}`] ?? 0) + 1;
    for (const j of c.failed_jobs ?? []) failedJobs[`${c.workflow} / ${j}`] = (failedJobs[`${c.workflow} / ${j}`] ?? 0) + 1;
  }
  const over = ok.filter((b) => overBudget(b.w, budget).length).map((b) => ({ number: b.number, reasons: overBudget(b.w, budget) }));
  return {
    prs: ok.length, unread: blocks.length - ok.length,
    started: field((w) => w.started), skipped: field((w) => w.skipped), cancelled: field((w) => (w.cancelled?.superseded ?? 0) + (w.cancelled?.other ?? 0)),
    failed: field((w) => w.failed?.total ?? 0), minutes_hosted: field((w) => w.minutes_hosted), minutes_self_hosted: field((w) => w.minutes_self_hosted),
    minutes_wasted: field((w) => w.minutes_wasted), recovery_runs: field((w) => w.recovery_runs ?? 0),
    merge_only_unread: ok.filter((b) => b.w.merge_only_wakes == null).length,
    totals, skip_rate: totals.started ? Math.round((100 * totals.skipped) / totals.started) : null,
    top_skipped: topCounts(causes), top_failed_jobs: topCounts(failedJobs),
    over_budget: over, budget: budgetText(budget),
    unattributed,
  };
}

const topCounts = (m) => Object.entries(m).sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0])).slice(0, 5).map(([k, n]) => ({ cause: k, runs: n }));

/**
 * The budget breaches of one PR's block: the reasons it is over a ceiling. A ceiling that is null is not set and checks
 * nothing. A warning only: this never fails a job or blocks a merge.
 */
export function overBudget(w, budget = WORKFLOW_BUDGET) {
  if (!w || w.error) return [];
  const out = [];
  if (budget.workflows_per_merge != null && w.started > budget.workflows_per_merge) out.push(`${w.started} workflow runs, over ${budget.workflows_per_merge}`);
  const h = budget.runner_minutes_per_merge ?? {};
  if (h.hosted != null && w.minutes_hosted > h.hosted) out.push(`${w.minutes_hosted} hosted minutes, over ${h.hosted}`);
  if (h.self_hosted != null && w.minutes_self_hosted > h.self_hosted) out.push(`${w.minutes_self_hosted} self-hosted minutes, over ${h.self_hosted}`);
  return out;
}

/** The budget as a sentence for the card and the report: the set ceilings, or "Not set" for each one that is not. */
export function budgetText(budget = WORKFLOW_BUDGET) {
  const v = (x) => (x == null ? 'Not set' : String(x));
  const h = budget.runner_minutes_per_merge ?? {};
  return `workflows per merge ${v(budget.workflows_per_merge)}; hosted minutes per merge ${v(h.hosted)}; self-hosted minutes per merge ${v(h.self_hosted)}`;
}
