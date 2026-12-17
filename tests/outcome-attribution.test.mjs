// Failure attribution (#197, WP1 of #195): a run with no agent-started marker is never agent_failed; a failed Lore or
// Preflight step before the agent records infrastructure_failed with failed_step; the scorecard does not count
// pre-agent failures, legacy marker-less entries included, as agent failures.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { decideOutcome } from '../factory/lib/outcome.mjs';
import { finalizeRun, readState } from '../factory/lib/finalize.mjs';
import { RECOVERY, STEP_CLASS, classifyStep, describeClass, renderInfraComment, INFRA_CLASSES } from '../factory/lib/infra.mjs';
import { countedOutcome, countOutcomes, runEntry, summarize } from '../factory/lib/scorecard.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const NOW = new Date('2026-12-17T10:00:00Z');
const WAKE = { agent: 'cpp-implementer', hop: 1, round: 0, event: 'issues.labeled', subject: { type: 'issue', number: 197 } };
const ENV = { GITHUB_RUN_ID: '970', GITHUB_RUN_ATTEMPT: '1', GITHUB_SERVER_URL: 'https://github.com', GITHUB_REPOSITORY: 'o/r' };
const MARKER = { agent: 'cpp-implementer', hop: 1, round: 0, started_at: NOW.toISOString() };

function ghStub() {
  const calls = [];
  return {
    calls,
    paged: async () => [],
    req: async (method, path, body) => { calls.push({ method, path, body }); return null; },
  };
}

function outDirWith(files) {
  const dir = join(mkdtempSync(join(tmpdir(), 'attrib-')), 'out');
  mkdirSync(dir, { recursive: true });
  for (const [name, value] of Object.entries(files)) {
    writeFileSync(join(dir, name), typeof value === 'string' ? value : JSON.stringify(value));
  }
  return dir;
}

const commentBodies = (gh) => gh.calls.filter((c) => c.method === 'POST' && /\/comments$/.test(c.path)).map((c) => c.body.body);
const readRun = (outDir) => JSON.parse(readFileSync(join(outDir, 'run.json'), 'utf8'));

// --- AC1: the marker decides whether a run is an agent failure -----------------------------------------------------

test('AC1: a run with no agent-started marker is never agent_failed (decideOutcome)', () => {
  assert.equal(decideOutcome({}), 'infrastructure_failed');
  assert.equal(decideOutcome(undefined), 'infrastructure_failed');
  assert.equal(decideOutcome(null), 'infrastructure_failed');
  assert.equal(decideOutcome({ agent: 'failed' }), 'infrastructure_failed');
  assert.equal(decideOutcome({ agent: 'failed', hasResult: false }), 'infrastructure_failed');
  assert.equal(decideOutcome({ agentReport: 'blocked', hasResult: false }), 'infrastructure_failed');
});

test('AC1: with the marker and a failed or missing model result the run is agent_failed (decideOutcome)', () => {
  assert.equal(decideOutcome({ agentStarted: true, agent: 'failed' }), 'agent_failed');
  assert.equal(decideOutcome({ agentStarted: true, agent: 'failed', hasResult: false }), 'agent_failed');
  assert.equal(decideOutcome({ agentStarted: true, hasResult: false }), 'agent_failed');
});

test('AC1: with the marker and a valid result the run is completed (decideOutcome)', () => {
  assert.equal(decideOutcome({ agentStarted: true, hasResult: true, resultValid: true }), 'completed');
});

test('AC1: a run with no marker and no result reads as infrastructure in readState and finalize', async () => {
  const outDir = outDirWith({ 'run.json': { agent: 'cpp-implementer', hop: 1, model_calls: 0, outcome: 'agent_failed' } });
  const state = readState({ wake: WAKE, outDir, env: {} });
  assert.equal(state.agentStarted, false);
  const gh = ghStub();
  const r = await finalizeRun({ wake: WAKE, outDir, env: ENV, gh, log: () => {}, annotate: () => {}, now: NOW });
  assert.equal(r.outcome, 'infrastructure_failed');
  assert.equal(readRun(outDir).outcome, 'infrastructure_failed');
});

test('AC1: a run with the marker and no result is agent_failed through finalize', async () => {
  const outDir = outDirWith({ 'agent-started.json': MARKER });
  const r = await finalizeRun({ wake: WAKE, outDir, env: ENV, gh: ghStub(), log: () => {}, annotate: () => {}, now: NOW });
  assert.equal(r.outcome, 'agent_failed');
});

// --- AC2: a failed Lore or Preflight step with no marker is infrastructure_failed, named by failed_step --------

for (const step of ['lore', 'preflight']) {
  test(`AC2: a failed ${step} step with no marker records infrastructure_failed, failed_step, model_calls 0 and a comment with no raw log text`, async () => {
    const outDir = outDirWith({
      'failed-step.json': { step },
      'run.json': { agent: 'cpp-implementer', hop: 1, model_calls: 7, cost_usd: 0.4, outcome: 'agent_failed' },
    });
    const gh = ghStub();
    const r = await finalizeRun({ wake: WAKE, outDir, env: { ...ENV, JOB_STATUS: 'failure' }, gh, log: () => {}, annotate: () => {}, now: NOW });
    assert.equal(r.outcome, 'infrastructure_failed');
    const run = readRun(outDir);
    assert.equal(run.outcome, 'infrastructure_failed');
    assert.equal(run.failed_step, step, 'failed_step names the step');
    assert.equal(run.model_calls, 0, 'no marker: no model call is counted');
    assert.equal(run.cost_usd, 0, 'no marker: no spend is counted');
    assert.equal(run.agent_started, false);
    const bodies = commentBodies(gh);
    assert.ok(bodies.length > 0, 'a comment is written');
    for (const body of bodies) {
      assert.doesNotMatch(body, /Error|fatal|stderr|##\[error\]|at line/i, 'no raw log text in the comment');
    }
  });
}

test('AC2: a failed step that reached the agent (marker present) keeps the agent outcome and is not reclassified', async () => {
  const outDir = outDirWith({ 'agent-started.json': MARKER, 'failed-step.json': { step: 'lore' } });
  const r = await finalizeRun({ wake: WAKE, outDir, env: ENV, gh: ghStub(), log: () => {}, annotate: () => {}, now: NOW });
  assert.notEqual(r.outcome, 'infrastructure_failed');
  assert.equal(r.outcome, 'agent_failed');
});

test('AC2: a failed-step name outside the allowed shape is ignored', () => {
  const state = readState({ wake: WAKE, outDir: outDirWith({ 'failed-step.json': { step: '../../etc' } }), env: {} });
  assert.equal(state.failedStep, undefined);
});

test('AC2: classifyStep maps lore to lore_sync_failed, manifest to manifest_invalid, preflight and unknown names to unknown', () => {
  assert.equal(classifyStep('lore'), 'lore_sync_failed');
  assert.equal(classifyStep('manifest'), 'manifest_invalid');
  assert.equal(classifyStep('preflight'), 'unknown');
  assert.equal(classifyStep('nonsense'), 'unknown');
  assert.equal(classifyStep(undefined), 'unknown');
  assert.equal(STEP_CLASS.lore, 'lore_sync_failed');
});

test('AC2: the two new infrastructure classes are known, with recovery rows and a reason', () => {
  for (const cls of ['lore_sync_failed', 'manifest_invalid']) {
    assert.ok(INFRA_CLASSES.includes(cls), `${cls} is an infra class`);
    assert.ok(RECOVERY[cls], `${cls} has a recovery row`);
    assert.equal(typeof RECOVERY[cls].human, 'string');
    assert.ok(describeClass(cls).reason, `${cls} has a reason`);
  }
  assert.equal(RECOVERY.lore_sync_failed.retry, false, 'a Lore sync failure is host-level (the shared Lore workspace is behind): never retry');
  assert.equal(RECOVERY.lore_sync_failed.scope, 'host');
  assert.equal(RECOVERY.manifest_invalid.retry, false, 'the same manifest fails on every runner: never retry');
});

test('AC2: the infrastructure comment for a pre-agent step names no raw output', () => {
  const body = renderInfraComment({ agent: 'cpp-implementer', cls: describeClass('lore_sync_failed', { check: 'lore' }) });
  assert.match(body, /infrastructure_failed/);
  assert.doesNotMatch(body, /Error|fatal|stderr/i);
});

// --- AC3: the scorecard never counts pre-agent failures as agent failures ------------------------------------------

test('AC3: a legacy marker-less agent_failed with no model calls counts as infrastructure', () => {
  assert.equal(countedOutcome({ outcome: 'agent_failed', calls: 0 }), 'infrastructure_failed');
  assert.equal(countedOutcome({ outcome: 'failed' }), 'infrastructure_failed');
  assert.deepEqual(countOutcomes([{ outcome: 'agent_failed' }, { outcome: 'agent_failed', calls: 0 }]), { infrastructure_failed: 2 });
});

test('AC3: an agent_failed with the marker or with model calls stays an agent failure', () => {
  assert.equal(countedOutcome({ outcome: 'agent_failed', agent_started: true, calls: 0 }), 'agent_failed');
  assert.equal(countedOutcome({ outcome: 'agent_failed', calls: 3 }), 'agent_failed');
});

test('AC3: summarize does not count a legacy marker-less failure as failed, and keeps failed_step', () => {
  const legacy = runEntry({ run_id: 1, agent: 'cpp-implementer', model: 'm', effort: 'high', outcome: 'agent_failed', model_calls: 0, started_at: NOW.toISOString() });
  const pre = runEntry({
    run_id: 2, agent: 'cpp-implementer', model: 'm', effort: 'high', outcome: 'infrastructure_failed',
    failed_step: 'lore', agent_started: false, model_calls: 0, started_at: NOW.toISOString(),
  });
  const real = runEntry({ run_id: 3, agent: 'cpp-implementer', model: 'm', effort: 'high', outcome: 'agent_failed', agent_started: true, model_calls: 2, started_at: NOW.toISOString() });
  assert.equal(pre.failed_step, 'lore', 'failed_step is kept in the scorecard entry');
  const s = summarize([legacy, pre, real]);
  assert.equal(s.total.runs, 3);
  assert.equal(s.total.failed, 1, 'only the run that reached the agent is an agent failure');
  assert.equal(s.total.outcomes.infrastructure_failed, 2);
  assert.equal(s.total.outcomes.agent_failed, 1);
});

// --- AC4: the docs state the invariant and say ten outcomes --------------------------------------------------------

test('AC4: docs/factory.md states the invariant and says ten outcomes', () => {
  const doc = readFileSync(join(ROOT, 'docs/factory.md'), 'utf8');
  assert.match(doc, /ten outcomes/i);
  assert.doesNotMatch(doc, /one of the nine/i);
  assert.match(doc, /agent-started/);
  assert.match(doc, /failed_step/);
});

// --- The marker and the failed step are written by the workflow and the CLI ---------------------------------------

test('mark-started writes out/agent-started.json with the hop, round and agent', () => {
  const dir = mkdtempSync(join(tmpdir(), 'mark-'));
  const out = join(dir, 'out');
  const wake = JSON.stringify(WAKE);
  const r = spawnSync(process.execPath, [join(ROOT, 'factory/cli.mjs'), 'mark-started', '--wake', wake, '--out', out], {
    cwd: ROOT, encoding: 'utf8',
  });
  assert.equal(r.status, 0, r.stderr);
  const file = join(out, 'agent-started.json');
  assert.ok(existsSync(file), 'the marker is written');
  const marker = JSON.parse(readFileSync(file, 'utf8'));
  assert.equal(marker.agent, 'cpp-implementer');
  assert.equal(marker.hop, 1);
  assert.equal(marker.round, 0);
  assert.ok(marker.started_at, 'started_at is recorded');
});

test('the workflow marks the agent started before it runs and records the failed step', () => {
  const wf = readFileSync(join(ROOT, '.github/workflows/factory.yml'), 'utf8');
  assert.match(wf, /Record failed step/);
  assert.match(wf, /failed-step\.json/);
  assert.match(wf, /id: lore/);
  // The marker is written inline, never by the checkout's cli.mjs: a branch cut before mark-started existed would exit 64.
  assert.doesNotMatch(wf, /node factory\/cli\.mjs mark-started/);
  assert.match(wf, /out\/agent-started\.json/);
  const mark = wf.indexOf('out/agent-started.json');
  const run = wf.indexOf('Run agent (read-only token)');
  assert.ok(mark > 0 && run > mark, 'the marker is written before the agent runs');
});

test('the hosted inline marker writes the same record as cmdMarkStarted, with no cli.mjs mark-started', () => {
  const wf = readFileSync(join(ROOT, '.github/workflows/factory.yml'), 'utf8');
  const m = wf.match(/^ {10}node -e '(.+)'$/m);
  assert.ok(m, 'the hosted job has an inline node -e marker writer');
  const dir = mkdtempSync(join(tmpdir(), 'inline-mark-'));
  mkdirSync(join(dir, 'out'));
  const env = { ...process.env, WAKE: JSON.stringify(WAKE) };
  const inline = spawnSync(process.execPath, ['-e', m[1]], { cwd: dir, encoding: 'utf8', env });
  assert.equal(inline.status, 0, inline.stderr);
  const written = JSON.parse(readFileSync(join(dir, 'out/agent-started.json'), 'utf8'));
  const outDir = join(dir, 'cli');
  const cli = spawnSync(process.execPath, [join(ROOT, 'factory/cli.mjs'), 'mark-started', '--wake', JSON.stringify(WAKE), '--out', outDir], { cwd: ROOT, encoding: 'utf8' });
  assert.equal(cli.status, 0, cli.stderr);
  const reference = JSON.parse(readFileSync(join(outDir, 'agent-started.json'), 'utf8'));
  assert.deepEqual(Object.keys(written).sort(), Object.keys(reference).sort());
  assert.equal(written.agent, reference.agent);
  assert.equal(written.hop, reference.hop);
  assert.equal(written.round, reference.round);
  assert.ok(written.started_at, 'started_at is recorded');
});

test('the inline marker tolerates a wake with no hop or round', () => {
  const wf = readFileSync(join(ROOT, '.github/workflows/factory.yml'), 'utf8');
  const m = wf.match(/^ {10}node -e '(.+)'$/m);
  const dir = mkdtempSync(join(tmpdir(), 'inline-mark-bare-'));
  mkdirSync(join(dir, 'out'));
  const r = spawnSync(process.execPath, ['-e', m[1]], { cwd: dir, encoding: 'utf8', env: { ...process.env, WAKE: '{"agent":"triage"}' } });
  assert.equal(r.status, 0, r.stderr);
  const written = JSON.parse(readFileSync(join(dir, 'out/agent-started.json'), 'utf8'));
  assert.deepEqual({ agent: written.agent, hop: written.hop, round: written.round }, { agent: 'triage', hop: null, round: 0 });
});
