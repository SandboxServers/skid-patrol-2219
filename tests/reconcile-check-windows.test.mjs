// Checks 3 and 5 read runs from the sweep's window. Check 3 looks up each open pull request's Factory CI run by head
// SHA when the window does not hold it, so a short window cannot report a missing run; check 5 reads failed applies
// from the daily window, so an apply failure stays in the report for about a day. A fake client serves the runs
// endpoint with both `created` (window) and `head_sha` filters, the way the API does.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readRuns, readApplyFailures } from '../factory/lib/reconcile-gh.mjs';
import { reconcile, windowFor } from '../factory/lib/reconcile.mjs';
import { STATUS } from '../factory/lib/config.mjs';

const NOW = Date.parse('2026-06-01T12:00:00Z');
const M = 60 * 1000;
const H = 60 * M;
const iso = (ms) => new Date(ms).toISOString();
const FACTORY = '.github/workflows/factory.yml';
const CI = 'Factory CI';

const run = (id, created, extra = {}) => ({
  id, run_attempt: 1, name: CI, path: '.github/workflows/ci.yml', status: 'completed', conclusion: 'success',
  head_sha: 'headsha1', created_at: iso(created), updated_at: iso(created), html_url: `https://github.test/o/r/actions/runs/${id}`,
  ...extra,
});

/** Serves the runs endpoint with the `created` and `head_sha` filters; records every call. */
function fakeGh({ runs = [], jobs = {}, artifacts = {} } = {}) {
  const calls = [];
  return {
    calls,
    async req(method, path) {
      const p = path.replace('{repo}', 'o/r');
      calls.push(`${method} ${p}`);
      const u = new URL(p, 'https://api.github.test');
      if (u.pathname === '/repos/o/r/actions/runs') {
        let list = runs;
        const sha = u.searchParams.get('head_sha');
        const created = u.searchParams.get('created');
        if (sha) list = list.filter((r) => r.head_sha === sha);
        if (created) {
          const [from, to] = created.split('..').map((s) => Date.parse(s));
          list = list.filter((r) => Date.parse(r.created_at) >= from && Date.parse(r.created_at) <= to);
        }
        return { total_count: list.length, workflow_runs: list };
      }
      const j = /^\/repos\/o\/r\/actions\/runs\/(\d+)\/attempts\/(\d+)\/jobs$/.exec(u.pathname);
      if (j) return { jobs: jobs[`${j[1]}:${j[2]}`] ?? [] };
      const a = /^\/repos\/o\/r\/actions\/runs\/(\d+)\/artifacts$/.exec(u.pathname);
      if (a) return { artifacts: artifacts[a[1]] ?? [] };
      return {};
    },
    async paged() { return []; },
  };
}

/** An open, reviewed pull request whose head is three hours old: the reviewer status is there, so only CI can be missing. */
const pr = (headSha = 'headsha1') => ({
  number: 7, state: 'open', draft: false, fork: false, bot: false, member: true, labels: [], comments: [], texts: [],
  headRef: 'steward/x', headSha, headAt: iso(NOW - 3 * H), files: [], statuses: [{ context: STATUS.codeReview }],
});

const snapshot = (over) => ({
  trackingIssue: null, tracking: null, issues: [], prs: [], runs: [], runWindow: null, applyFailures: [], milestone: null,
  ...over,
});

const ciFindings = (findings) => findings.filter((f) => f.key.startsWith('pr-missing:7:') && f.key.endsWith(':ci'));

test('check 3: a CI run older than a short window is found by head SHA, so no missing-CI finding is raised', async () => {
  // A watermark ten minutes old gives a window of about 70 minutes; the head's CI run is three hours old.
  const window = windowFor({ watermark: iso(NOW - 10 * M), now: NOW, tracked: true });
  const gh = fakeGh({ runs: [run(900, NOW - 3 * H)] });
  const runs = await readRuns(gh, [pr()], { since: window.since, until: NOW });
  assert.ok(runs.some((r) => r.id === 900 && r.name === CI), 'the head lookup returns the CI run');
  assert.ok(gh.calls.some((c) => c.includes('head_sha=headsha1')), 'the lookup asks for the head SHA');
  const { findings } = reconcile(snapshot({ prs: [pr()], runs }), NOW);
  assert.deepEqual(ciFindings(findings), []);
});

test('check 3: a head with no Factory CI run anywhere is still reported', async () => {
  const window = windowFor({ watermark: iso(NOW - 10 * M), now: NOW, tracked: true });
  const gh = fakeGh({ runs: [run(901, NOW - 3 * H, { head_sha: 'other' })] });
  const runs = await readRuns(gh, [pr()], { since: window.since, until: NOW });
  assert.ok(gh.calls.some((c) => c.includes('head_sha=headsha1')));
  const { findings } = reconcile(snapshot({ prs: [pr()], runs }), NOW);
  assert.equal(ciFindings(findings).length, 1);
});

test('check 3: a CI run already in the window is not looked up again', async () => {
  const window = windowFor({ watermark: iso(NOW - 10 * M), now: NOW, tracked: true });
  const gh = fakeGh({ runs: [run(902, NOW - 5 * M)] });
  await readRuns(gh, [pr()], { since: window.since, until: NOW });
  assert.equal(gh.calls.filter((c) => c.includes('head_sha=')).length, 0);
});

test('check 3: a fork or draft head is not looked up', async () => {
  const window = windowFor({ watermark: iso(NOW - 10 * M), now: NOW, tracked: true });
  const gh = fakeGh({ runs: [] });
  await readRuns(gh, [{ ...pr('f1'), fork: true }, { ...pr('d1'), draft: true }], { since: window.since, until: NOW });
  assert.equal(gh.calls.filter((c) => c.includes('head_sha=')).length, 0);
});

test('check 5: under the daily window a failed apply from about 20 hours ago is still reported', async () => {
  // The watermark is 22 hours old, so the window starts about 23 hours back and holds the failure.
  const window = windowFor({ watermark: iso(NOW - 22 * H), now: NOW, tracked: true });
  const failed = { path: FACTORY, name: 'Factory', conclusion: 'failure', created_at: iso(NOW - 20 * H) };
  const gh = fakeGh({
    runs: [run(55, NOW - 20 * H, failed)],
    jobs: { '55:1': [{ name: 'apply', conclusion: 'failure' }] },
    artifacts: { 55: [{ name: 'factory-cpp-implementer', expires_at: iso(NOW + H) }] },
  });
  const runs = await readRuns(gh, [], { since: window.since, until: NOW });
  const applyFailures = await readApplyFailures(gh, runs, NOW);
  assert.equal(applyFailures.length, 1);
  const { findings } = reconcile(snapshot({ runs, applyFailures }), NOW);
  assert.ok(findings.some((f) => f.key === 'apply-failed:55:1'));
});

test('check 5: a failed apply older than the daily window is no longer read, which is the documented ~25 hour limit', async () => {
  // Watermark 25 hours old: the window starts about 26 hours back, so a run from 30 hours ago is not in it.
  const window = windowFor({ watermark: iso(NOW - 25 * H), now: NOW, tracked: true });
  const failed = { path: FACTORY, name: 'Factory', conclusion: 'failure', created_at: iso(NOW - 30 * H) };
  const gh = fakeGh({ runs: [run(56, NOW - 30 * H, failed)], jobs: { '56:1': [{ name: 'apply', conclusion: 'failure' }] } });
  const runs = await readRuns(gh, [], { since: window.since, until: NOW });
  assert.deepEqual(runs, []);
});
