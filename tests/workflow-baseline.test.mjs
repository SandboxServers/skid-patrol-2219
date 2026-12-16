// The workflow-cost baseline's pure parts (#179, WP1): which PRs are measured, the verdicts on the issue's figures,
// the whole-window figures, and the dated report.
import test from 'node:test';
import assert from 'node:assert/strict';
import { pickPrs, verdict, windowFigures, issueVerdicts, renderBaseline, MIN_PRS, WINDOW_DAYS, ISSUE_FIGURES } from '../factory/workflow-baseline.mjs';
import { workflowSummary } from '../factory/lib/workflow-cost.mjs';
import { WORKFLOW_BUDGET } from '../factory/lib/config.mjs';

const DAY = 864e5;
const NOW = '2026-12-16T12:00:00Z';
const job = (name, conclusion = 'success', minutes = 2) => ({
  name, conclusion, labels: ['ubuntu-latest'], created_at: '2026-12-16T10:00:00Z', started_at: '2026-12-16T10:01:00Z',
  completed_at: new Date(Date.parse('2026-12-16T10:01:00Z') + minutes * 60000).toISOString().replace('.000Z', 'Z'),
});

test('the window is the last 20 merged PRs, or every PR merged in the last 14 days when that is more', () => {
  const t = Date.parse(NOW);
  const recent = Array.from({ length: 30 }, (_, i) => ({ number: i + 1, merged_at: new Date(t - i * 6 * 3600e3).toISOString() }));
  assert.equal(pickPrs(recent, NOW).length, 30, 'all 30 are inside 14 days');
  const older = Array.from({ length: 25 }, (_, i) => ({ number: i + 1, merged_at: new Date(t - i * 2 * DAY).toISOString() }));
  assert.equal(pickPrs(older, NOW).length, MIN_PRS, 'only 7 are inside 14 days, so the 20 minimum applies');
  assert.equal(pickPrs([{ number: 1, merged_at: null }, { number: 2 }], NOW).length, 0, 'a PR not merged is not measured');
  assert.equal(WINDOW_DAYS, 14);
  assert.equal(pickPrs(older, NOW)[0].number, 1, 'most recent first');
});

test('a verdict: a percentage within 5 points is confirmed; a count within 20% is confirmed; no measurement is not reproduced', () => {
  assert.equal(verdict(44, 46, { percent: true }), 'confirmed');
  assert.equal(verdict(44, 60, { percent: true }), 'different');
  assert.equal(verdict(42, 40), 'confirmed');
  assert.equal(verdict(42, 20), 'different');
  assert.equal(verdict(2.7, 2.7), 'confirmed');
  assert.equal(verdict(42, null), 'not reproduced');
  assert.equal(verdict(42, undefined), 'not reproduced');
  assert.equal(verdict(0, 0), 'confirmed');
  assert.equal(verdict(0, 3), 'different');
});

test('the whole window: skip share over Factory runs, failed Factory CI with its minutes, per-PR figures and the top causes', () => {
  const pairs = [
    { run: { name: 'Factory', event: 'issues', conclusion: 'skipped' }, jobs: [job('route', 'skipped')] },
    { run: { name: 'Factory', event: 'issues', conclusion: 'success' }, jobs: [job('route')] },
    { run: { id: 3, name: 'Factory CI', event: 'pull_request', conclusion: 'failure' }, jobs: [job('harness', 'failure', 2), job('unreal', 'skipped')] },
    { run: { name: 'Other', event: 'push', conclusion: 'success' }, jobs: [job('x')] },
  ];
  const blocks = [{ number: 1, workflow: { started: 3, run_ids: ['3'] } }, { number: 2, workflow: { started: 5, run_ids: ['9'] } }];
  const fig = windowFigures(pairs, blocks, { factoryNumbers: new Set([1, 2]) });
  assert.equal(fig.factory_runs, 2);
  assert.equal(fig.factory_skipped, 1);
  assert.equal(fig.skip_pct, 50);
  assert.equal(fig.failed_ci, 1);
  assert.equal(fig.failed_ci_minutes, 2);
  assert.equal(fig.factory_prs, 2);
  assert.equal(fig.failed_ci_factory, 1, 'run 3 is one of block 1 runs, so it counts for a factory PR');
  assert.equal(fig.failed_ci_per_pr, 0.5);
  assert.equal(fig.failed_ci_minutes_per_pr, 1);
  assert.equal(fig.workflows_per_pr, 4);
  assert.deepEqual(fig.top_skipped, [{ cause: 'Factory / issues', runs: 1 }]);
  assert.deepEqual(fig.top_failed_jobs, [{ cause: 'Factory CI / harness', runs: 1 }]);
});

test('the issue table: each figure is set beside the measured one, and the earlier 26 is not reproduced', () => {
  const rows = issueVerdicts({ skip_pct: 46, workflows_per_pr: null, failed_ci: 8, failed_ci_per_pr: 2.7, failed_ci_minutes: 98, failed_ci_minutes_per_pr: 33 });
  assert.equal(rows.length, 5);
  assert.equal(rows[0][3], 'confirmed');
  assert.equal(rows[1][2], '–');
  assert.equal(rows[1][3], 'not reproduced');
  assert.equal(rows[2][3], 'confirmed');
  assert.equal(rows[4][3], 'not reproduced (no earlier window read)');
  assert.equal(ISSUE_FIGURES.skipPct, 44);
});

test('the dated report: a header with the read time, a row per PR, the spread, the whole window and the issue table', () => {
  const prs = [{ number: 9, merged_at: '2026-12-15T10:00:00Z' }];
  const blocks = [{ number: 9, workflow: { started: 3, skipped: 1, cancelled: { superseded: 0, other: 0 }, failed: { total: 0, by_job: {} }, minutes_hosted: 2, minutes_self_hosted: 0, minutes_wasted: 0, recovery_runs: 0, merge_only_wakes: 0, causes: [] } }];
  const unattributed = { runs: 0, minutes: 0, causes: [] };
  const wf = workflowSummary(blocks, { unattributed, budget: WORKFLOW_BUDGET });
  const fig = windowFigures([], blocks);
  const md = renderBaseline({ now: NOW, prs, blocks, unattributed, fig, wf });
  assert.match(md, /^# Workflow baseline \(2026-12-16\)/);
  assert.match(md, /\| #9 \| 2026-12-15 \| 3 \| 1 \| 0 \| 0 \| 2 \| 0 \| 0 \| 0 \| 0 \|/);
  assert.match(md, /## Whole window/);
  assert.match(md, /## The issue's figures/);
  assert.match(md, /Unattributed: 0 run\(s\)/);
});

test('importing the baseline does not run it', async () => {
  // The module is already imported above; reaching this line without a fetch is the check (main runs only when invoked).
  assert.equal(typeof pickPrs, 'function');
});
