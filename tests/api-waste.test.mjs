// PR #207: fewer avoidable API calls and runner starts. The label pre-filter must agree with routes.mjs, the
// ready job must only be fed wakes it can act on, the watermark must move at the sweep cadence, and the in-run
// queue lookup must be off unless asked for.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { LABELS } from '../factory/lib/config.mjs';
import { route } from '../factory/lib/routes.mjs';
import { WATERMARK_EVERY_MS, OVERLAP_MS, watermarkDue } from '../factory/lib/reconcile.mjs';
import { cmdRun } from '../factory/cli.mjs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
const cli = readFileSync(new URL('../factory/cli.mjs', import.meta.url), 'utf8');

function job(name) {
  const start = wf.indexOf(`\n  ${name}:\n`);
  assert.ok(start > 0, `${name} job exists`);
  const rest = wf.slice(start + 1);
  const next = rest.slice(1).search(/\n {2}[a-z][a-z-]*:\n/);
  return next < 0 ? rest : rest.slice(0, next + 1);
}

test('route job label pre-filter lists exactly the labels routes.mjs wakes on', () => {
  const m = job('route').match(/fromJSON\('(\[[^']*\])'\), github\.event\.label\.name/);
  assert.ok(m, 'the label filter is present');
  assert.deepEqual(new Set(JSON.parse(m[1])), new Set([LABELS.needsSpec, LABELS.needsPlan, LABELS.specApproved]));
});

test('route job still lets /amend comments through and drops other comments', () => {
  const r = job('route');
  assert.match(r, /startsWith\(github\.event\.comment\.body, '\/amend'\)/);
  assert.match(r, /github\.event_name != 'issue_comment'/);
});

test('an issue labeled with a label outside the filter wakes no one in routes.mjs', () => {
  const payload = { action: 'labeled', label: { name: 'area:factory' }, sender: { login: 'x', type: 'User' }, issue: { number: 3, labels: [{ name: 'area:factory' }] }, repository: { full_name: 'o/r' } };
  const d = route('issues', payload, { env: {} });
  assert.deepEqual(d.wake, []);
});

test('the reconcile watchdog is limited to low-volume events', () => {
  const m = job('reconcile-watchdog').match(/if: contains\(fromJSON\('(\[[^']*\])'\), github\.event_name\)/);
  assert.ok(m);
  const events = JSON.parse(m[1]);
  assert.ok(!events.includes('issue_comment') && !events.includes('issues'));
  for (const e of ['workflow_run', 'repository_dispatch', 'schedule']) assert.ok(events.includes(e), e);
});

test('the ready job runs on route.outputs.ready and its matrix reads the same list', () => {
  const r = job('ready');
  assert.match(r, /if: always\(\) && needs\.route\.outputs\.ready != '' && needs\.route\.outputs\.ready != '\[\]'/);
  assert.match(r, /wake: \$\{\{ fromJSON\(needs\.route\.outputs\.ready\) \}\}/);
  assert.doesNotMatch(r, /outputs\.wake\b/);
  assert.match(job('route'), /ready: \$\{\{ steps\.route\.outputs\.ready \}\}/);
});

test('route emits ready only for PR wakes of the agents cmdReady handles', () => {
  const line = cli.match(/setOutput\('ready', (.*)\);/)[1];
  assert.match(line, /subject\?\.type === 'pr'/);
  assert.match(line, /READY_AGENTS\.has\(w\.agent\)/);
  const agents = cli.match(/const READY_AGENTS = new Set\((\[[^\]]*\])\)/)[1];
  assert.deepEqual(JSON.parse(agents.replaceAll("'", '"')).sort(), ['code-reviewer', 'originality-reviewer', 'perf-sentinel', 'verify']);
});

test('the watermark moves once a day, so check 5 keeps its ~25 hour apply-failure report', () => {
  assert.equal(WATERMARK_EVERY_MS, 24 * 60 * 60 * 1000);
  assert.ok(WATERMARK_EVERY_MS > OVERLAP_MS);
  const now = Date.parse('2026-12-14T12:00:00Z');
  const iso = (t) => new Date(t).toISOString();
  assert.equal(watermarkDue({ stored: iso(now - 23 * 60 * 60000), next: iso(now), now }), false);
  assert.equal(watermarkDue({ stored: iso(now - 25 * 60 * 60000), next: iso(now), now }), true);
});

test('cmdRun makes no Actions API call for the queue time unless SKID_QUEUE_LOOKUP=1', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'api-waste-'));
  const out = join(dir, 'result.json');
  const saved = { fetch: globalThis.fetch, id: process.env.GITHUB_RUN_ID, tok: process.env.GITHUB_TOKEN, look: process.env.SKID_QUEUE_LOOKUP, err: console.error };
  const urls = [];
  globalThis.fetch = async (u) => { urls.push(String(u)); throw new Error('network blocked in test'); };
  console.error = () => {};
  process.env.GITHUB_RUN_ID = '77'; process.env.GITHUB_TOKEN = 't'; delete process.env.SKID_QUEUE_LOOKUP;
  try {
    const wake = { agent: 'cpp-implementer', hop: 1, round: 0, subject: { type: 'issue', number: 5 } };
    await cmdRun({ wake, out });
    assert.equal(urls.filter((u) => /\/actions\/runs/.test(u)).length, 0, 'no run or job lookup by default');
  } finally {
    globalThis.fetch = saved.fetch; console.error = saved.err;
    for (const [k, v] of [['GITHUB_RUN_ID', saved.id], ['GITHUB_TOKEN', saved.tok], ['SKID_QUEUE_LOOKUP', saved.look]]) { if (v === undefined) delete process.env[k]; else process.env[k] = v; }
  }
});
