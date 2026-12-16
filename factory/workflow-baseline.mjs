// The workflow-cost baseline (#179, WP1). Reads the last merged pull requests from the Actions API and prints a dated
// table: per PR, the spread over them, the whole window's Factory runs (skip share, causes), the Unattributed runs, and
// the issue's figures with a verdict on each. Read-only: it writes nothing to GitHub and calls no model. It is a
// measurement, not a target.
//
//   node factory/workflow-baseline.mjs [--now <iso>] [--json]
//
// The window is the last 20 merged PRs, or every PR merged in the last 14 days when that is more.

import { fileURLToPath } from 'node:url';
import { resolve } from 'node:path';
import { client } from './lib/github.mjs';
import { fetchFacts } from './lib/scorecard-gh.mjs';
import { measureMerged } from './lib/workflow-cost-gh.mjs';
import { workflowSummary, jobMinutes } from './lib/workflow-cost.mjs';
import { workflowReportLines } from './lib/scorecard.mjs';

export const MIN_PRS = 20;
export const WINDOW_DAYS = 14;
/** The figures in the issue (outside review, unverified) and the window they were taken over. */
export const ISSUE_FIGURES = Object.freeze({ skipPct: 44, workflowsPerPr: 42, failedCi: 8, failedCiMinutes: 98, prs: 3 });
/** A measured figure is "confirmed" within this relative distance of the claim (or 5 points for a percentage). */
const TOLERANCE = 0.2;

/** The merged PRs to measure, most recent first: at least MIN_PRS, or every PR merged inside the window if more. */
export function pickPrs(merged, now) {
  const sorted = merged.filter((p) => p.merged_at).sort((a, b) => String(b.merged_at).localeCompare(String(a.merged_at)));
  const cutoff = Date.parse(now) - WINDOW_DAYS * 864e5;
  const inWindow = sorted.filter((p) => Date.parse(p.merged_at) >= cutoff).length;
  return sorted.slice(0, Math.max(MIN_PRS, inWindow));
}

/**
 * The verdict on one figure from the issue: "confirmed" (within tolerance), "different" (measured, but not within it),
 * or "not reproduced" (nothing measured to compare with). A percentage is compared in points, the rest relatively.
 */
export function verdict(claimed, measured, { percent = false } = {}) {
  if (measured == null || !Number.isFinite(measured)) return 'not reproduced';
  if (percent) return Math.abs(measured - claimed) <= 5 ? 'confirmed' : 'different';
  if (!claimed) return measured === 0 ? 'confirmed' : 'different';
  return Math.abs(measured - claimed) / claimed <= TOLERANCE ? 'confirmed' : 'different';
}

const count = (xs, f) => xs.filter(f).length;
const countBy = (xs, key) => {
  const out = {};
  for (const x of xs) { const k = key(x); out[k] = (out[k] ?? 0) + 1; }
  return Object.entries(out).sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0])).slice(0, 5).map(([cause, runs]) => ({ cause, runs }));
};

/**
 * The whole window's figures from every run the read found (attributed or not), and the issue's per-PR figures over the
 * factory PRs (`factoryNumbers`: the PRs whose branch is factory/…; all of `blocks` when not given). A Factory CI failure
 * counts for a factory PR when its run id is one of that PR's runs.
 */
export function windowFigures(pairs, blocks, { factoryNumbers = null } = {}) {
  const factory = pairs.filter(({ run }) => run.name === 'Factory');
  const skippedFactory = count(factory, ({ run }) => run.conclusion === 'skipped');
  const ci = pairs.filter(({ run }) => run.name === 'Factory CI');
  const failedCi = ci.filter(({ run }) => run.conclusion === 'failure');
  const minutesOf = (xs) => xs.reduce((a, { jobs }) => a + jobs.reduce((b, j) => b + (j.conclusion === 'skipped' ? 0 : jobMinutes(j)), 0), 0);
  const mine = factoryNumbers ? blocks.filter((b) => factoryNumbers.has(b.number)) : blocks;
  const mineIds = new Set(mine.flatMap((b) => b.workflow?.run_ids ?? []).map(String));
  const failedCiFactory = failedCi.filter(({ run }) => mineIds.has(String(run.id)));
  const failedCiFactoryMinutes = minutesOf(failedCiFactory);
  const started = mine.map((b) => b.workflow?.started).filter((n) => Number.isFinite(n));
  const workflowsPerPr = started.length ? Math.round((started.reduce((a, b) => a + b, 0) / started.length) * 10) / 10 : null;
  const skipPct = factory.length ? Math.round((100 * skippedFactory) / factory.length) : null;
  const prs = mine.length || 1;
  return {
    factory_prs: mine.length,
    factory_runs: factory.length, factory_skipped: skippedFactory, skip_pct: skipPct,
    workflows_per_pr: workflowsPerPr,
    failed_ci: failedCi.length, failed_ci_minutes: Math.round(minutesOf(failedCi) * 10) / 10,
    failed_ci_factory: failedCiFactory.length, failed_ci_factory_minutes: Math.round(failedCiFactoryMinutes * 10) / 10,
    failed_ci_per_pr: Math.round((10 * failedCiFactory.length) / prs) / 10,
    failed_ci_minutes_per_pr: Math.round((10 * failedCiFactoryMinutes) / prs) / 10,
    top_skipped: countBy(pairs.filter(({ run }) => run.conclusion === 'skipped'), ({ run }) => `${run.name ?? '?'} / ${run.event ?? '?'}`),
    top_failed_jobs: countBy(failedCi.flatMap(({ jobs }) => jobs.filter((j) => j.conclusion === 'failure')), (j) => `Factory CI / ${j.name ?? '?'}`),
  };
}

/** The issue's figures next to the measured ones, each with its verdict. Per-PR figures use the same PRs the window does. */
export function issueVerdicts(fig) {
  const rows = [
    ['About 44% of Factory runs skipped', `${ISSUE_FIGURES.skipPct}%`, fig.skip_pct == null ? '–' : `${fig.skip_pct}%`, verdict(ISSUE_FIGURES.skipPct, fig.skip_pct, { percent: true })],
    ['About 42 workflows per merged PR', `${ISSUE_FIGURES.workflowsPerPr}`, fig.workflows_per_pr ?? '–', verdict(ISSUE_FIGURES.workflowsPerPr, fig.workflows_per_pr)],
    ['8 failed Factory CI runs across 3 PRs (per PR: 2.7)', `${ISSUE_FIGURES.failedCi} (${(ISSUE_FIGURES.failedCi / ISSUE_FIGURES.prs).toFixed(1)} per PR)`, `${fig.failed_ci_factory} on ${fig.factory_prs} factory PRs (${fig.failed_ci_per_pr} per PR)`, verdict(ISSUE_FIGURES.failedCi / ISSUE_FIGURES.prs, fig.failed_ci_per_pr)],
    ['About 98 min of failed CI across 3 PRs (per PR: 33)', `${ISSUE_FIGURES.failedCiMinutes} (${(ISSUE_FIGURES.failedCiMinutes / ISSUE_FIGURES.prs).toFixed(0)} per PR)`, `${fig.failed_ci_factory_minutes} min (${fig.failed_ci_minutes_per_pr} per PR)`, verdict(ISSUE_FIGURES.failedCiMinutes / ISSUE_FIGURES.prs, fig.failed_ci_minutes_per_pr)],
    ['Up from about 26 workflows per PR (earlier)', '26', '–', 'not reproduced (no earlier window read)'],
  ];
  return rows;
}

/** Merged PRs, newest first, read from the closed list (five pages at most). */
async function listMerged(gh) {
  const out = [];
  for (let page = 1; page <= 5; page++) {
    const batch = await gh.req('GET', `/repos/{repo}/pulls?state=closed&sort=updated&direction=desc&per_page=100&page=${page}`);
    out.push(...batch.filter((p) => p.merged_at));
    if (batch.length < 100) break;
  }
  return out;
}

export function renderBaseline({ now, prs, blocks, unattributed, fig, wf }) {
  const L = [`# Workflow baseline (${now.slice(0, 10)})`, '',
    `Read at ${now}. ${prs.length} merged PR(s), ${prs.at(-1)?.merged_at?.slice(0, 10) ?? '–'} to ${prs[0]?.merged_at?.slice(0, 10) ?? '–'}. A measurement, not a target: no number here is a budget.`, '',
    '## Per PR', '', '| PR | Merged | Started | Skipped | Cancelled | Failed | Hosted min | Self-hosted min | Min in runs with no agent | Recovery runs | Merge-only wakes |',
    '|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|'];
  for (const p of prs) {
    const b = blocks.find((x) => x.number === p.number)?.workflow;
    const c = b?.cancelled ?? {};
    L.push(`| #${p.number} | ${p.merged_at.slice(0, 10)} | ${b?.started ?? '–'} | ${b?.skipped ?? '–'} | ${b ? (c.superseded ?? 0) + (c.other ?? 0) : '–'} | ${b?.failed?.total ?? '–'} | ${b?.minutes_hosted ?? '–'} | ${b?.minutes_self_hosted ?? '–'} | ${b?.minutes_wasted ?? '–'} | ${b?.recovery_runs ?? '–'} | ${b?.merge_only_wakes ?? '–'} |`);
  }
  L.push('', '## Spread over the PRs', '', ...workflowReportLines(wf));
  L.push('## Whole window (every run in it, attributed or not)', '',
    `- Factory runs: ${fig.factory_runs}, skipped ${fig.factory_skipped}${fig.skip_pct == null ? '' : ` (${fig.skip_pct}%)`}.`,
    `- Factory PRs (branch factory/…): ${fig.factory_prs} of ${prs.length} read.`,
    `- Failed Factory CI runs: ${fig.failed_ci} in the window (${fig.failed_ci_minutes} min); ${fig.failed_ci_factory} of them on factory PRs (${fig.failed_ci_factory_minutes} min).`,
    `- Unattributed: ${unattributed.runs} run(s), ${unattributed.minutes == null ? 'minutes not read (no job list for an unclaimed run)' : `${unattributed.minutes} min`} (${unattributed.causes.map((c) => `${c.cause} ×${c.runs}`).join('; ') || 'none'}).`,
    `- Top skipped (workflow / event): ${fig.top_skipped.map((c) => `${c.cause} ×${c.runs}`).join('; ') || 'none'}.`,
    `- Top failed jobs: ${fig.top_failed_jobs.map((c) => `${c.cause} ×${c.runs}`).join('; ') || 'none'}.`, '',
    "## The issue's figures", '', '| Figure | Issue | Measured here | Verdict |', '|---|---|--:|---|',
    ...issueVerdicts(fig).map(([k, i, m, v]) => `| ${k} | ${i} | ${m} | ${v} |`), '');
  return L.join('\n');
}

function parseArgs(argv) {
  const a = { json: false, now: null };
  for (let i = 0; i < argv.length; i++) {
    if (argv[i] === '--json') a.json = true;
    else if (argv[i] === '--now') a.now = argv[++i];
    else throw new Error(`unknown argument: ${argv[i]}`);
  }
  return a;
}

async function main() {
  const a = parseArgs(process.argv.slice(2));
  const now = a.now ?? new Date().toISOString();
  const gh = client();
  const prs = pickPrs(await listMerged(gh), now);
  const numbered = [];
  for (const p of prs) numbered.push({ number: p.number, merged_at: p.merged_at, facts: await fetchFacts(gh, { type: 'pr', number: p.number }) });
  const { blocks, pairs, unattributed } = await measureMerged(gh, numbered, { now });
  const wf = workflowSummary(blocks, { unattributed });
  const factoryNumbers = new Set(numbered.filter((p) => /^factory\//.test(p.facts?.head_ref ?? '')).map((p) => p.number));
  const fig = windowFigures(pairs, blocks, { factoryNumbers });
  if (a.json) console.log(JSON.stringify({ now, prs: numbered.map(({ number, merged_at }) => ({ number, merged_at })), blocks, unattributed, figures: fig, workflow: wf }, null, 2));
  else console.log(renderBaseline({ now, prs: numbered, blocks, unattributed, fig, wf }));
}

if (process.argv[1] && fileURLToPath(import.meta.url) === resolve(process.argv[1])) {
  main().catch((e) => { console.error(e.message); process.exitCode = 1; });
}
