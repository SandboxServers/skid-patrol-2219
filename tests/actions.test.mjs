import test from 'node:test';
import assert from 'node:assert/strict';
import { createActionsReader, backfillRuns, jobFor, queuedSeconds, ACTIONS_CALL_CAP } from '../factory/lib/actions.mjs';

const RUN_PATH = '/repos/{repo}/actions/runs/900';
const JOBS_PATH = '/repos/{repo}/actions/runs/900/jobs?per_page=100';

/** A fake GitHub: answers GETs from a route table, records every call, and can fail a path. */
function fakeGh(routes, { fail = [] } = {}) {
  const calls = [];
  return {
    calls,
    async req(method, path) {
      calls.push(`${method} ${path}`);
      if (fail.includes(path)) throw new Error(`GET ${path} -> 500`);
      if (!(path in routes)) throw new Error(`GET ${path} -> 404`);
      return routes[path];
    },
  };
}

const routes = {
  [RUN_PATH]: { id: 900, created_at: '2026-12-15T10:00:00Z', run_started_at: '2026-12-15T10:00:05Z' },
  [JOBS_PATH]: {
    total_count: 3,
    jobs: [
      { name: 'agent-windows (cpp-implementer)', started_at: '2026-12-15T10:02:30Z', conclusion: 'success' },
      { name: 'agent-hosted (code-reviewer)', started_at: '2026-12-15T10:00:40Z', conclusion: 'success' },
      { name: 'apply', started_at: '2026-12-15T10:03:00Z', conclusion: 'failure' },
    ],
  },
};

test('queuedSeconds is created to started, and null when either time is unknown or out of order', () => {
  assert.equal(queuedSeconds('2026-12-15T10:00:00Z', '2026-12-15T10:02:30Z'), 150);
  assert.equal(queuedSeconds('2026-12-15T10:00:00Z', '2026-12-15T10:00:00Z'), 0);
  assert.equal(queuedSeconds('2026-12-15T10:02:30Z', '2026-12-15T10:00:00Z'), null);
  assert.equal(queuedSeconds(undefined, '2026-12-15T10:00:00Z'), null);
  assert.equal(queuedSeconds('2026-12-15T10:00:00Z', 'not-a-time'), null);
});

test('jobFor matches an agent by name, and the apply job by its name prefix', () => {
  const jobs = routes[JOBS_PATH].jobs;
  assert.equal(jobFor(jobs, 'cpp-implementer').name, 'agent-windows (cpp-implementer)');
  assert.equal(jobFor(jobs, 'apply').name, 'apply');
  assert.equal(jobFor(jobs, 'perf-sentinel'), null);
  assert.equal(jobFor(undefined, 'apply'), null);
});

test('backfill fills queued_s from created to job start, and publish from the apply job, with two calls', async () => {
  const gh = fakeGh(routes);
  const reader = createActionsReader({ gh });
  const runs = [
    { key: '900:1:cpp-implementer:0', run_id: 900, agent: 'cpp-implementer' },
    { key: '900:1:code-reviewer:0', run_id: 900, agent: 'code-reviewer' },
  ];
  const out = await backfillRuns(runs, reader);
  assert.equal(out.runs[0].queued_s, 150);
  assert.equal(out.runs[1].queued_s, 40);
  assert.deepEqual(out.runs[0].publish, { failed: [] });
  assert.deepEqual(out.filled, { queued: 2, publish: 2, unreadable: 0 });
  // one job list and one run record, cached: the second run costs no calls
  assert.equal(out.calls, 2);
  assert.deepEqual(gh.calls, [`GET ${JOBS_PATH}`, `GET ${RUN_PATH}`]);
  assert.deepEqual(runs[0].queued_s, undefined, 'the input runs are not mutated');
});

test('backfill never overwrites a value the ledger already has, and makes no calls when nothing is missing', async () => {
  const gh = fakeGh(routes);
  const reader = createActionsReader({ gh });
  const out = await backfillRuns([{ run_id: 900, agent: 'cpp-implementer', queued_s: 5, publish: 'ok' }], reader);
  assert.equal(out.runs[0].queued_s, 5);
  assert.equal(out.runs[0].publish, 'ok');
  assert.equal(out.calls, 0);
  assert.equal(gh.calls.length, 0);
});

test('backfill leaves runs without a run_id alone', async () => {
  const gh = fakeGh(routes);
  const out = await backfillRuns([{ agent: 'triage', at: '2026-12-15T10:00:00Z' }], createActionsReader({ gh }));
  assert.equal(out.runs[0].queued_s, undefined);
  assert.equal(out.calls, 0);
});

test('the reader stops calling GitHub at the cap, and says so', async () => {
  assert.equal(ACTIONS_CALL_CAP, 300);
  const gh = fakeGh(routes);
  const reader = createActionsReader({ gh, cap: 1 });
  const out = await backfillRuns([{ run_id: 900, agent: 'cpp-implementer' }], reader);
  // the jobs list was the one allowed call; the run record was refused, so queued_s stays unknown
  assert.equal(out.runs[0].queued_s, undefined);
  assert.deepEqual(out.runs[0].publish, { failed: [] }, 'publish is still read from the jobs list, which was allowed');
  assert.equal(out.capped, true);
  assert.equal(out.calls, 1);
  assert.equal(gh.calls.length, 1);
});

test('a lookup that fails is counted as unreadable and not guessed', async () => {
  const gh = fakeGh(routes, { fail: [JOBS_PATH] });
  const reader = createActionsReader({ gh });
  const out = await backfillRuns([{ run_id: 900, agent: 'cpp-implementer' }, { run_id: 900, agent: 'code-reviewer' }], reader);
  assert.equal(out.runs[0].queued_s, undefined);
  assert.equal(out.runs[1].queued_s, undefined);
  assert.equal(out.filled.unreadable, 2);
  assert.equal(out.errors, 1, 'the failed job list is fetched once, then remembered as unreadable');
  assert.equal(gh.calls.length, 1);
});
