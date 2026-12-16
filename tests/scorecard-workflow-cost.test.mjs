// The Workflow cost of a PR (#179, WP1): the pure rules (lanes, minutes, attribution, the counts, wakes, spread, budget)
// and the card and report that show them. No GitHub calls here; the read path is tested with a fake gh.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  laneOf, jobMinutes, jobQueueSeconds, agentOfJob, attributes, inWindow, summarizeRun, workflowCost, ledgerWakes,
  spread, workflowSummary, overBudget, budgetText,
} from '../factory/lib/workflow-cost.mjs';
import { parseLedger, mergeLedgers, addRun, runEntry, render, aggregate, renderReport } from '../factory/lib/scorecard.mjs';

const WIN = { from: '2026-12-16T10:00:00Z', to: '2026-12-16T12:00:00Z' };
const SELF = ['self-hosted', 'windows', 'unreal-build'];
const HOSTED = ['ubuntu-latest'];
const job = (name, { labels = HOSTED, conclusion = 'success', start = '2026-12-16T10:10:00Z', end = '2026-12-16T10:12:00Z', created = '2026-12-16T10:09:00Z' } = {}) =>
  ({ name, labels, conclusion, created_at: created, started_at: start, completed_at: conclusion === 'skipped' ? start : end });
const run = (id, over = {}) => ({ id, name: 'Factory', event: 'issues', conclusion: 'success', head_sha: 'a'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:05:00Z', display_title: 'x', pull_requests: [], ...over });
const SUBJECT = { number: 9, branch: 'factory/issue-9', shas: ['b'.repeat(40)], headSha: 'b'.repeat(40), issue: 9, issueTitle: 'Thing', runIds: [], window: WIN };

test('a lane is self-hosted when its labels say so, hosted for any other runner label, unknown without labels', () => {
  assert.equal(laneOf(SELF), 'self_hosted');
  assert.equal(laneOf(HOSTED), 'hosted');
  assert.equal(laneOf([]), null);
  assert.equal(laneOf(undefined), null);
});

test('minutes are completed minus started; a skipped job costs nothing; queue time is kept apart', () => {
  assert.equal(jobMinutes(job('a', { start: '2026-12-16T10:10:00Z', end: '2026-12-16T10:12:30Z' })), 2.5);
  assert.equal(jobMinutes(job('s', { conclusion: 'skipped', start: '2026-12-16T10:10:00Z' })), 0);
  assert.equal(jobMinutes({ name: 'no timestamps' }), 0);
  assert.equal(jobQueueSeconds(job('q', { created: '2026-12-16T10:09:00Z', start: '2026-12-16T10:10:00Z' })), 60);
});

test('an agent job is named agent-…, and its matrix name gives the agent', () => {
  assert.equal(agentOfJob({ name: 'agent-windows (content-builder, windows, sonnet, medium, issue, 163, self-hosted)' }), 'content-builder');
  assert.equal(agentOfJob({ name: 'agent-hosted (code-reviewer, ubuntu-latest, sonnet)' }), 'code-reviewer');
  assert.equal(agentOfJob({ name: 'route' }), null);
});

test('a run is attributed by its pull request, its head commit, its branch or the linked issue title, or a ledger id', () => {
  assert.equal(attributes(run(1, { pull_requests: [{ number: 9 }] }), SUBJECT), 'pull request');
  assert.equal(attributes(run(2, { head_sha: 'b'.repeat(40) }), SUBJECT), 'head commit');
  assert.equal(attributes(run(3, { head_branch: 'factory/issue-9' }), SUBJECT), 'head branch');
  assert.equal(attributes(run(4, { event: 'issues', display_title: 'Thing' }), SUBJECT), 'linked issue');
  assert.equal(attributes(run(5, { event: 'push', display_title: 'Thing' }), SUBJECT), false, 'a push is not an issue event');
  assert.equal(attributes(run(6), { ...SUBJECT, runIds: ['6'] }), 'ledger');
  assert.equal(attributes(run(7, { pull_requests: [{ number: 10 }] }), SUBJECT), false, 'another PR');
  assert.equal(attributes(run(8, { head_branch: 'main' }), SUBJECT), false, 'main is nobody');
});

test('a run is inside the window when created between its ends, and never when it has no time', () => {
  assert.equal(inWindow(run(1, { created_at: '2026-12-16T11:00:00Z' }), WIN), true);
  assert.equal(inWindow(run(2, { created_at: '2026-12-16T13:00:00Z' }), WIN), false);
  assert.equal(inWindow({ id: 3 }, WIN), false);
});

test('a cancelled run on a moved head is superseded; any other cancel is other', () => {
  const moved = summarizeRun(run(1, { conclusion: 'cancelled', head_sha: 'c'.repeat(40) }), [], SUBJECT);
  const same = summarizeRun(run(2, { conclusion: 'cancelled', head_sha: 'b'.repeat(40) }), [], SUBJECT);
  assert.equal(moved.cancel, 'superseded');
  assert.equal(same.cancel, 'other');
});

test('the card counts: started, skipped, cancelled (split), failed by job, lanes, and the share of skipped jobs', () => {
  const subj = SUBJECT;
  const pairs = [
    { run: run(1, { pull_requests: [{ number: 9 }], conclusion: 'success' }), jobs: [job('agent-hosted (triage, ubuntu-latest)', { end: '2026-12-16T10:15:00Z' }), job('route')] },
    { run: run(2, { pull_requests: [{ number: 9 }], conclusion: 'skipped' }), jobs: [job('route', { conclusion: 'skipped' })] },
    { run: run(3, { name: 'Factory CI', event: 'pull_request', pull_requests: [{ number: 9 }], conclusion: 'failure', head_sha: 'b'.repeat(40) }), jobs: [job('harness', { conclusion: 'failure', labels: SELF, end: '2026-12-16T10:20:00Z' }), job('unreal', { conclusion: 'skipped' })] },
    { run: run(4, { name: 'Factory CI', event: 'pull_request', pull_requests: [{ number: 9 }], conclusion: 'cancelled', head_sha: 'c'.repeat(40) }), jobs: [job('harness', { conclusion: 'cancelled', labels: SELF, end: '2026-12-16T10:11:00Z' })] },
    { run: run(5, { pull_requests: [{ number: 9 }], created_at: '2026-12-16T13:00:00Z' }), jobs: [job('route')] },
    { run: run(6, { name: 'Other', pull_requests: [] }), jobs: [job('x')] },
  ];
  const w = workflowCost({ pairs, subject: subj });
  assert.equal(w.started, 4, 'run 5 is outside the window and run 6 is not this PR');
  assert.equal(w.skipped, 1);
  assert.deepEqual(w.cancelled, { superseded: 1, other: 0 }, 'run 4 ran on a head that has moved');
  assert.equal(w.failed.total, 1);
  assert.deepEqual(w.failed.by_job, { harness: 1 });
  assert.equal(w.minutes_hosted, 7, 'triage ran 5 minutes and route 2 minutes, both on hosted runners');
  assert.equal(w.minutes_self_hosted, 11, 'harness 10 minutes and the cancelled harness 1 minute, on the self-hosted lane');
  assert.equal(w.sample.runs, 4);
  assert.equal(w.sample.jobs, 6);
  assert.equal(w.skipped_job_share, 33, '2 of 6 jobs skipped');
  assert.deepEqual(w.run_ids, ['1', '2', '3', '4']);
  assert.equal(w.causes.length, 2, 'only skipped and failed runs keep a cause');
});

test('minutes of a Factory run that woke no agent are wasted; a run that woke an agent is not', () => {
  const pairs = [
    { run: run(1, { pull_requests: [{ number: 9 }] }), jobs: [job('route', { end: '2026-12-16T10:13:00Z' }), job('watchdog', { end: '2026-12-16T10:12:00Z' })] },
    { run: run(2, { pull_requests: [{ number: 9 }] }), jobs: [job('route'), job('agent-hosted (triage, ubuntu-latest)', { end: '2026-12-16T10:30:00Z' })] },
  ];
  const w = workflowCost({ pairs, subject: SUBJECT });
  assert.equal(w.minutes_wasted, 5, 'run 1: route 3 min + watchdog 2 min; run 2 woke triage');
});

test('the wakes of a ledger: the first review is not a re-review; a push after a fixer is a fix round; reruns and recovery are counted', () => {
  const runs = [
    { key: '1', agent: 'code-reviewer', event: 'pull_request.synchronize', at: '2026-12-16T10:00:00Z' },
    { key: '2', agent: 'code-reviewer', event: 'pull_request.opened', at: '2026-12-16T09:00:00Z' },
    { key: '0', agent: 'test-engineer', event: 'pull_request.opened', at: '2026-12-16T09:30:00Z' },
    { key: '3', agent: 'review-fixer', event: 'review.changes', at: '2026-12-16T10:01:00Z', republished_from: null },
    { key: '4', agent: 'code-reviewer', event: 'pull_request.synchronize', at: '2026-12-16T10:02:00Z' },
    { key: '5', agent: 'code-reviewer', event: 'pull_request.synchronize', at: '2026-12-16T10:03:00Z' },
    { key: '6', agent: 'test-engineer', event: 'review.rerun', at: '2026-12-16T10:04:00Z' },
    { key: '7', agent: 'triage', event: 'repository_dispatch.infra.retry', at: '2026-12-16T10:05:00Z' },
    { key: '8', agent: 'spec-writer', event: 'repository_dispatch.factory.reconcile', at: '2026-12-16T10:06:00Z', repair: true },
    { key: '9', agent: 'build-doctor', event: 'republish', at: '2026-12-16T10:07:00Z', republished_from: '3' },
  ];
  const w = ledgerWakes(runs);
  // code-reviewer: key 1 is a push with no fixer before it (new push), key 4 follows the fixer (fix round), key 5 is a push (new push).
  // test-engineer: key 6 is a rerun after its first review (opened at 09:30).
  assert.deepEqual(w.re_review, { new_push: 2, fix_round: 1, rerun: 1 });
  assert.equal(w.recovery_runs, 4, 'infra.retry, factory.reconcile, review.changes and the republish');
});

test('spread: median, nearest-rank p90 and worst; nothing to measure is null', () => {
  assert.deepEqual(spread([1, 2, 3, 4, 5, 6, 7, 8, 9, 10]), { n: 10, median: 5.5, p90: 9, worst: 10 });
  assert.deepEqual(spread([3]), { n: 1, median: 3, p90: 3, worst: 3 });
  assert.equal(spread([]), null);
});

test('a budget with nothing set reads Not set and warns nothing; a set ceiling warns when it is exceeded and never blocks', () => {
  const block = { started: 50, minutes_hosted: 120, minutes_self_hosted: 30 };
  const unset = { workflows_per_merge: null, runner_minutes_per_merge: { hosted: null, self_hosted: null } };
  assert.deepEqual(overBudget(block, unset), []);
  assert.match(budgetText(unset), /workflows per merge Not set; hosted minutes per merge Not set; self-hosted minutes per merge Not set/);
  const set = { workflows_per_merge: 40, runner_minutes_per_merge: { hosted: 100, self_hosted: 60 } };
  assert.deepEqual(overBudget(block, set), ['50 workflow runs, over 40', '120 hosted minutes, over 100']);
  assert.deepEqual(overBudget({ error: 'x' }, set), [], 'a block that was not read is not over');
});

test('the summary: the spread over PRs with data, totals, skip rate, unread PRs, the PRs over budget, and the Unattributed figures', () => {
  const mk = (started, skipped, minutes) => ({ v: 1, started, skipped, cancelled: { superseded: 0, other: 1 }, failed: { total: 0, by_job: {} }, minutes_hosted: minutes, minutes_self_hosted: 0, minutes_wasted: 0, recovery_runs: 1, merge_only_wakes: 0, causes: [{ workflow: 'Factory', event: 'issues', conclusion: 'skipped', failed_jobs: [] }] });
  const blocks = [{ number: 1, workflow: mk(10, 4, 20) }, { number: 2, workflow: mk(20, 6, 40) }, { number: 3, workflow: null }, { number: 4, workflow: { error: 'no reads' } }];
  const budget = { workflows_per_merge: 15, runner_minutes_per_merge: { hosted: null, self_hosted: null } };
  const s = workflowSummary(blocks, { unattributed: { runs: 3, minutes: 1.5, causes: [] }, budget });
  assert.equal(s.prs, 2);
  assert.equal(s.unread, 2, 'no block and an error block are unread');
  assert.equal(s.totals.started, 30);
  assert.equal(s.skip_rate, 33, '10 skipped of 30 started');
  assert.equal(s.started.median, 15);
  assert.deepEqual(s.over_budget, [{ number: 2, reasons: ['20 workflow runs, over 15'] }]);
  assert.equal(s.top_skipped[0].runs, 2);
  assert.deepEqual(s.unattributed, { runs: 3, minutes: 1.5, causes: [] });
});

test('the card: a Workflow cost table with sample sizes and Budget Not set; – with the cause when unread; a warning when over', () => {
  const w = { v: 1, started: 12, sample: { runs: 12, jobs: 80 }, skipped: 5, cancelled: { superseded: 1, other: 0 }, failed: { total: 1, by_job: { harness: 1 } }, minutes_hosted: 40.5, minutes_self_hosted: 8, minutes_wasted: 3, skipped_job_share: 40, recovery_runs: 2, re_review: { new_push: 1, fix_round: 0, rerun: 0 }, merge_only_wakes: 0, queue_s: 120, incomplete: 0 };
  const text = render({ ledger: { v: 1, runs: [], threads: [], workflow: w }, facts: { kind: 'pr', created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T11:00:00Z' }, subject: { type: 'pr', number: 9 } });
  assert.match(text, /\| Workflow cost \(Actions API\) \| \|/);
  assert.match(text, /\| Workflow runs started \| 12 \(sample: 12 runs, 80 jobs\) \|/);
  assert.match(text, /\| Runner minutes, self-hosted \| 8 \|/);
  assert.match(text, /\| Budget \| workflows per merge Not set;/);
  assert.doesNotMatch(text, /Budget warning/);
  const unread = render({ ledger: { v: 1, runs: [], threads: [], workflow: { v: 1, error: 'the Actions API could not be read (502)' } }, facts: { kind: 'pr' }, subject: { type: 'pr', number: 9 } });
  assert.match(unread, /\| Read \| – \(not read: the Actions API could not be read \(502\)\) \|/);
  const none = render({ ledger: { v: 1, runs: [], threads: [] }, facts: { kind: 'pr' }, subject: { type: 'pr', number: 9 } });
  assert.match(none, /\| Read \| – \(not read: no workflow cost was recorded for this PR\) \|/);
  const issue = render({ ledger: { v: 1, runs: [], threads: [], workflow: w }, facts: { kind: 'issue' }, subject: { type: 'issue', number: 9 } });
  assert.doesNotMatch(issue, /Workflow cost/, 'issues have no workflow cost section');
});

test('the ledger keeps its workflow block through parse, merge and add, and the newest block wins', () => {
  const old = { computed_at: '2026-12-16T10:00:00Z', started: 1 };
  const fresh = { computed_at: '2026-12-16T11:00:00Z', started: 2 };
  const body = (l) => `<!-- skid-factory:scorecard ${JSON.stringify(l)} -->`;
  assert.deepEqual(parseLedger(body({ runs: [], workflow: old })).workflow, old);
  assert.equal(parseLedger('').workflow, undefined);
  assert.deepEqual(mergeLedgers({ v: 1, runs: [], threads: [], workflow: old }, { v: 1, runs: [], threads: [], workflow: fresh }).workflow, fresh);
  const entry = runEntry({ run_id: 1, agent: 'triage', model: 'haiku', effort: 'low', outcome: 'completed', started_at: '2026-12-16T10:00:00Z' });
  assert.deepEqual(addRun({ v: 1, runs: [], threads: [], workflow: fresh }, entry).workflow, fresh);
});

test('the report: a Workflow cost table with median, P90, worst, totals and the Unattributed line', () => {
  const block = (started) => ({ v: 1, started, skipped: 1, cancelled: { superseded: 0, other: 0 }, failed: { total: 0, by_job: {} }, minutes_hosted: 5, minutes_self_hosted: 0, minutes_wasted: 0, recovery_runs: 0, merge_only_wakes: 0, causes: [] });
  const items = [
    { number: 1, kind: 'pr', ledger: { v: 1, runs: [], threads: [], workflow: block(10) }, facts: { kind: 'pr', created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T11:00:00Z' } },
    { number: 2, kind: 'pr', ledger: { v: 1, runs: [], threads: [] }, facts: { kind: 'pr', created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T11:00:00Z' } },
  ];
  const agg = aggregate(items, { unattributed: { runs: 7, minutes: 12.3, causes: [{ cause: 'Factory / schedule', runs: 7 }] } });
  const md = renderReport(agg);
  assert.match(md, /Workflow cost, merged PRs \(sample: 1 PR\(s\) with data; 1 not read/);
  assert.match(md, /\| Workflow runs started \| 10 \| 10 \| 10 \| 10 \|/);
  assert.match(md, /Unattributed: 7 run\(s\), 12\.3 minute\(s\), claimed by no PR or issue \(Factory \/ schedule ×7\)/);
  assert.equal(agg.workflow.unread, 1);
  assert.equal(aggregate(items).workflow.unattributed, null, 'an unread Unattributed is null, shown as –');
  assert.match(renderReport(aggregate(items)), /Unattributed: – \(not read\)\./);
});
