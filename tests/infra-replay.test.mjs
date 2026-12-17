// Replay of the three runs that retried onto a runner the factory had already excluded (#200, acceptance 3).
// Each fixture in tests/fixtures/infra-replay is one run. The replay goes through the real classifier (cli.mjs infra),
// the finalizer and the router. Only GitHub is stubbed. The fixtures are reconstructed (see each `source.note`), so
// they prove the rules on the same signature, not the logs themselves.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, readFileSync, readdirSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { finalizeRun } from '../factory/lib/finalize.mjs';
import { route } from '../factory/lib/routes.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const CLI = join(ROOT, 'factory/cli.mjs');
const FIXTURES = join(ROOT, 'tests/fixtures/infra-replay');
const ENV = { GITHUB_RUN_ID: '901', GITHUB_RUN_ATTEMPT: '1', GITHUB_SERVER_URL: 'https://github.com', GITHUB_REPOSITORY: 'o/r' };

const fixtures = readdirSync(FIXTURES)
  .filter((f) => f.endsWith('.json'))
  .sort()
  .map((f) => ({ file: f, ...JSON.parse(readFileSync(join(FIXTURES, f), 'utf8')) }));

/** A GitHub stub that records every call. Only the writes the finalizer makes are needed. */
function ghStub() {
  const calls = [];
  return {
    calls,
    paged: async () => [],
    req: async (method, path, body) => { calls.push({ method, path, body }); return null; },
  };
}

const retriesOf = (gh) => gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches' && c.body?.event_type === 'infra.retry');
const commentBodies = (gh) => gh.calls.filter((c) => c.method === 'POST' && /\/comments$/.test(c.path)).map((c) => c.body.body);

/** Replays one run's preflight through the real classifier, as the factory's Preflight step does. */
function classifyRun(f) {
  const dir = mkdtempSync(join(tmpdir(), 'replay-'));
  const pre = join(dir, 'preflight.txt');
  const out = join(dir, 'out');
  writeFileSync(pre, f.preflight);
  const r = spawnSync(process.execPath, [
    CLI, 'infra', '--text', pre, '--out', out,
    '--runner', f.runner.name, '--slot', f.runner.slot, '--host', f.runner.host, '--attempt', String(f.attempt),
  ], { encoding: 'utf8', env: { ...process.env, RUNNER_NAME: '', SKID_RUNNER_SLOT: '', SKID_RUNNER_HOST: '' } });
  return { status: r.status, out, infra: JSON.parse(readFileSync(join(out, 'infra.json'), 'utf8')) };
}

test('the replay covers the three affected runs', () => {
  assert.deepEqual(fixtures.map((f) => f.source.run).sort(), ['49858833850', '49861182402', '49861504246']);
  assert.ok(fixtures.every((f) => f.source.reconstructed === true), 'each fixture says it is reconstructed');
});

for (const f of fixtures) {
  test(`${f.id}: the classifier reads ${f.expect.class} at ${f.expect.scope} scope and the finalizer dispatches no infra.retry`, async () => {
    const { status, out, infra } = classifyRun(f);
    assert.equal(status, 2, 'the classifier exits 2 on an infrastructure signature');
    assert.equal(infra.class, f.expect.class);
    assert.equal(infra.scope, f.expect.scope);
    assert.equal(infra.retry, f.expect.retry);
    assert.equal(infra.recovery, f.expect.recovery);
    assert.equal(infra.runner, f.runner.name);
    assert.equal(infra.host, f.runner.host);
    assert.equal(infra.slot, f.runner.slot);

    const gh = ghStub();
    const r = await finalizeRun({
      wake: f.wake, outDir: out,
      env: { ...ENV, FACTORY_RUNNER_SLOTS: JSON.stringify(f.pool) },
      gh, log: () => {}, annotate: () => {},
    });
    assert.equal(r.outcome, 'infrastructure_failed');
    assert.equal(retriesOf(gh).length, f.expect.infra_retry_dispatches, 'no infra.retry for a host-level class, even with siblings in the pool');
    assert.ok(!commentBodies(gh).some((b) => /runner_excluded|excluded for the automatic retry/.test(b)), 'no runner_excluded outcome');
  });

  test(`${f.id}: the old retry payload that landed on the excluded runner is refused by the router, so no wake reaches the guard`, () => {
    const r = route('repository_dispatch', {
      action: 'infra.retry',
      client_payload: { wake: f.old_retry.wake, exclude_runner: f.old_retry.exclude_runner, infra_attempt: f.old_retry.infra_attempt },
    }, {});
    assert.equal(r.wake.length, 0, 'a windows-lane retry without a target_label is refused');
    assert.match(r.ignore, /target_label/);
  });
}

test('the classifier only writes the fixture runner into infra.json (no raw log text is kept)', () => {
  for (const f of fixtures) {
    const { out } = classifyRun(f);
    const text = readFileSync(join(out, 'infra.json'), 'utf8');
    assert.ok(!text.includes('the revision the manifest names'), `${f.id}: no raw preflight line in infra.json`);
    assert.ok(existsSync(join(out, 'infra.json')));
  }
});
