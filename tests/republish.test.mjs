// `republish` refusals. Every refusal here happens before the command makes a GitHub call, so the tests need no token.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, mkdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';

const CLI = resolve(dirname(fileURLToPath(import.meta.url)), '..', 'factory', 'cli.mjs');

function run(args, { out, actor = 'octocat', env = {} } = {}) {
  return spawnSync(process.execPath, [CLI, 'republish', ...args], {
    encoding: 'utf8',
    env: { ...process.env, GITHUB_ACTOR: actor, GH_TOKEN: '', GITHUB_TOKEN: '', ...env },
    cwd: out ? dirname(out) : undefined,
  });
}

function outDir(files) {
  const dir = join(mkdtempSync(join(tmpdir(), 'republish-')), 'out');
  mkdirSync(dir, { recursive: true });
  for (const [name, value] of Object.entries(files)) {
    writeFileSync(join(dir, name), typeof value === 'string' ? value : JSON.stringify(value));
  }
  return dir;
}

const wake = { agent: 'cpp-implementer', hop: 2, round: 0, event: 'issues', start: 11, subject: { type: 'issue', number: 88 } };

test('refuses a run id that is not numeric, before anything else', () => {
  const r = run(['--run', 'abc', '--out', outDir({ 'wake.json': wake })]);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: validation_failed: --run must be the numeric id/);
});

test('refuses to run for a bot actor', () => {
  const r = run(['--run', '123', '--out', outDir({ 'wake.json': wake })], { actor: 'factory[bot]' });
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: permission_denied: republish is for a person/);
});

test('refuses a run whose outcome is not one a republish can fix', () => {
  for (const outcome of ['completed', 'blocked', 'validation_failed', 'agent_failed']) {
    const dir = outDir({ 'wake.json': wake, 'run.json': { outcome, run_id: 123 } });
    const r = run(['--run', '123', '--out', dir]);
    assert.equal(r.status, 1, outcome);
    assert.match(r.stderr, new RegExp(`republish refused: ${outcome}: only a run whose publish failed`), outcome);
  }
});

test('refuses a run artifact that belongs to another run', () => {
  const dir = outDir({ 'wake.json': wake, 'run.json': { outcome: 'publication_failed', run_id: 999 } });
  const r = run(['--run', '123', '--out', dir]);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: validation_failed: the artifact is for run 999, not 123/);
});

test('refuses an --agent that is not the run agent', () => {
  const r = run(['--run', '123', '--agent', 'story-writer', '--out', outDir({ 'wake.json': wake })]);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: validation_failed: --agent story-writer is not this run's agent/);
});

test('refuses a run that kept no result or bundle', () => {
  const r = run(['--run', '123', '--out', outDir({ 'wake.json': wake, 'run.json': { outcome: 'publication_failed', run_id: 123 } })]);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: validation_failed: the run kept no result.json or branch.bundle/);
});

test('refuses a run with no wake record', () => {
  const r = run(['--run', '123', '--out', outDir({})]);
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: validation_failed: no wake.json/);
});

test('a dispatch that names a run wakes no agent: the republish job does the work', async () => {
  const { route } = await import('../factory/lib/routes.mjs');
  const r = route('workflow_dispatch', { inputs: { republish_run: '123', agent: 'cpp-implementer' } }, {});
  assert.deepEqual(r.wake, []);
  assert.match(r.ignore, /republish job/);
});
