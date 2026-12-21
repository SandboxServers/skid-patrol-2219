// Infrastructure failures (#93): the classifier, the path guard, the retry rules, runner health, the infra.retry
// route and the finalizer's one retry dispatch. Pure where possible; the finalizer runs against a stub GitHub.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, mkdirSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import {
  INFRA_CLASSES, MAX_INFRA_ATTEMPTS, RECOVERY, SIGNATURES, classifyPreflight, classifyText, describeClass,
  guardCleanPath, infraTelemetry, parsePreflight, parseRunnerPool, renderInfraComment, retryDecision, runnerHealth, runnerStamp,
} from '../factory/lib/infra.mjs';
import { finalizeRun, runnerFacts } from '../factory/lib/finalize.mjs';
import { route } from '../factory/lib/routes.mjs';
import { infraRetryPr } from '../factory/cli.mjs';

// The runner pool (FACTORY_RUNNER_SLOTS): two slots on one host, each with its own label.
const POOL = [
  { host: 'h1', slot: 'a', label: 'unreal-slot-a' },
  { host: 'h1', slot: 'b', label: 'unreal-slot-b' },
];
const POOL_JSON = JSON.stringify(POOL);
const ENV_POOL = { RUNNER_NAME: 'r1', FACTORY_RUNNER_SLOTS: POOL_JSON };

const HEALTHY = [
  'CHECK workspace ok', 'CHECK git ok', 'CHECK disk ok 120 GB free',
  '{"ok":true,"checks":9}', 'REASON: healthy',
].join('\n');

test('a healthy preflight is not classified', () => {
  assert.equal(classifyPreflight(HEALTHY), null);
});

test('a warning alone does not block the run', () => {
  const text = 'CHECK disk warn 12 GB free\n{"ok":true}';
  assert.equal(classifyPreflight(text), null);
});

test('each failed preflight check maps to its class and names the check', () => {
  const cases = {
    workspace: 'workspace_corrupt', git: 'workspace_corrupt', clock: 'workspace_corrupt',
    disk: 'disk_low', unreal_install: 'tooling_missing', tools: 'tooling_missing',
    stale_editor: 'stale_process', mcp_port: 'port_conflict', lore: 'lore_behind',
  };
  for (const [id, cls] of Object.entries(cases)) {
    const r = classifyPreflight(`CHECK ${id} fail something\n{"ok":false}`, { runner: 'r1', slot: 'a' });
    assert.equal(r.class, cls, id);
    assert.equal(r.check, id);
    assert.equal(r.runner, 'r1');
    assert.equal(r.slot, 'a');
  }
});

test('a failed run with no known check, or no summary, is unknown and never retries', () => {
  const r = classifyPreflight('CHECK martian fail odd\n{"ok":false}');
  assert.equal(r.class, 'unknown');
  assert.equal(r.retry, false);
  assert.equal(r.recovery, 'human');
  assert.equal(classifyPreflight('').class, 'unknown');
});

test('the first failed check decides the class', () => {
  const r = classifyPreflight('CHECK disk fail 2 GB\nCHECK lore fail behind\n{"ok":false}');
  assert.equal(r.class, 'disk_low');
});

test('parsePreflight reads check lines and the JSON summary, and ignores other lines', () => {
  const p = parsePreflight('noise\nCHECK git ok fine\n{"ok":true}\nnot json {');
  assert.equal(p.checks.length, 1);
  assert.equal(p.checks[0].id, 'git');
  assert.equal(p.summary.ok, true);
});

test('each real mid-run signature is recognised', () => {
  const samples = {
    git: ["fatal: not a git repository (or any of the parent directories): .git", "fatal: Unable to create '/w/.git/index.lock': File exists."],
    stale_editor: ['error MSB3027: Could not copy "UnrealEditor-Core.dll" because it is being used by another process.'],
    clock: ['Cannot validate argument on parameter \'Since\'. The argument is null or empty.'],
    mcp_port: ['MCP port 8000 is answered by another editor, not this run'],
    lore: ['lore revision 4f2a1c missing from the workspace'],
    disk: ['write failed: No space left on device'],
    tools: ['pwsh: command not found'],
  };
  for (const [check, texts] of Object.entries(samples)) {
    for (const t of texts) {
      const r = classifyText(t, { runner: 'r2' });
      assert.ok(r, `${check} signature should match: ${t}`);
      assert.equal(r.check, check);
    }
  }
  assert.ok(SIGNATURES.length >= 8);
});

test('ordinary game or agent errors keep their outcome: no infrastructure class', () => {
  assert.equal(classifyText('error C2065: undeclared identifier'), null);
  assert.equal(classifyText('test failed: expected 3, got 4'), null);
  assert.equal(classifyText(''), null);
  assert.equal(classifyText(undefined), null);
});

test('the class table covers every class, names a scope for each, and never retries a class marked human-only', () => {
  for (const c of INFRA_CLASSES) {
    assert.ok(RECOVERY[c], c);
    assert.ok(RECOVERY[c].human.length > 0, c);
    assert.ok(['host', 'slot'].includes(RECOVERY[c].scope), c);
  }
  for (const c of ['disk_low', 'tooling_missing', 'unknown']) {
    assert.equal(RECOVERY[c].retry, false, c);
    assert.equal(describeClass(c).retry, false, c);
    assert.ok(describeClass(c).next_step, c);
  }
  // Host-level: the whole machine (or its shared Lore workspace, toolchain or disk) is the problem, so no retry.
  for (const c of ['lore_behind', 'lore_sync_failed', 'manifest_invalid', 'disk_low', 'tooling_missing', 'stale_process', 'port_conflict', 'unknown']) {
    assert.equal(RECOVERY[c].scope, 'host', c);
    assert.equal(RECOVERY[c].retry, false, c);
  }
  // Slot-level: one runner slot's own workspace is corrupt, so a sibling slot can take the job.
  assert.equal(RECOVERY.workspace_corrupt.scope, 'slot');
  assert.equal(RECOVERY.workspace_corrupt.retry, true);
  assert.equal(RECOVERY.workspace_corrupt.clean, true);
});

test('the class table covers every class with a scope and a retry flag that agree', () => {
  for (const c of INFRA_CLASSES) {
    if (RECOVERY[c].retry) assert.equal(RECOVERY[c].scope, 'slot', `${c}: only a slot-level class retries`);
  }
});

test('retryDecision: a slot-level class retries once, on a sibling slot, then a human', () => {
  const first = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool: POOL });
  assert.equal(first.retry, true);
  assert.equal(first.target_label, 'unreal-slot-b');
  assert.deepEqual(first.exclude, { host: 'h1', slot: 'a' });
  assert.equal(first.recovery, 'cleaned');
  assert.equal(first.next, null);
  const second = retryDecision({ class: 'workspace_corrupt', infraAttempt: MAX_INFRA_ATTEMPTS, host: 'h1', slot: 'a', runner: 'r1', pool: POOL });
  assert.equal(second.retry, false);
  assert.equal(second.target_label, null);
  assert.match(second.next, /the retry failed too/);
  assert.equal(MAX_INFRA_ATTEMPTS, 2);
  assert.equal(retryDecision({ class: 'disk_low', infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool: POOL }).retry, false);
});

test('retryDecision never retries a host-level class, whatever the pool holds', () => {
  for (const c of INFRA_CLASSES.filter((x) => RECOVERY[x].scope === 'host')) {
    const d = retryDecision({ class: c, infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool: POOL });
    assert.equal(d.retry, false, c);
    assert.equal(d.target_label, null, c);
    assert.equal(d.recovery, 'human', c);
  }
  const lore = retryDecision({ class: 'lore_behind', infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool: POOL });
  assert.equal(lore.retry, false);
  assert.equal(lore.next, RECOVERY.lore_behind.human);
});

test('retryDecision refuses with "no eligible runner" when the pool has no other slot', () => {
  const alone = [{ host: 'h1', slot: 'a', label: 'unreal-slot-a' }];
  const d = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool: alone });
  assert.equal(d.retry, false);
  assert.equal(d.target_label, null);
  assert.match(d.next, /no eligible runner/);
  assert.match(retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', pool: [] }).next, /no eligible runner/);
  assert.match(retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', pool: null }).next, /no eligible runner/);
  // The slot is not known, so no sibling can be chosen: a human checks the runner.
  assert.match(retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', runner: 'r1', pool: POOL }).next, /no eligible runner/);
});

test('retryDecision never picks the failed slot, and treats another host with the same slot number as a different slot', () => {
  const pool = [
    { host: 'h1', slot: 'a', label: 'unreal-slot-a' },
    { host: 'h1', slot: 'a', label: 'unreal-slot-a2' }, // a second entry for the failed slot is still the failed slot
    { host: 'h2', slot: 'b', label: 'unreal-slot-b' },
  ];
  const d = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', runner: 'r1', pool });
  assert.equal(d.target_label, 'unreal-slot-b');
  const other = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', pool: [{ host: 'h2', slot: 'a', label: 'unreal-slot-h2a' }] });
  assert.equal(other.target_label, 'unreal-slot-h2a');
  // A pool entry whose host is unknown is conservatively the failed slot when the slot number matches.
  assert.equal(retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'h1', slot: 'a', pool: [{ host: null, slot: 'a', label: 'x-a' }] }).retry, false);
});

test('parseRunnerPool reads the FACTORY_RUNNER_SLOTS repo variable tolerantly', () => {
  assert.deepEqual(parseRunnerPool(POOL_JSON), POOL);
  assert.deepEqual(parseRunnerPool(''), []);
  assert.deepEqual(parseRunnerPool(undefined), []);
  assert.deepEqual(parseRunnerPool('not json {'), []);
  assert.deepEqual(parseRunnerPool('{"host":"h1"}'), []);
  assert.deepEqual(parseRunnerPool(JSON.stringify({ slot: 'a', label: 'x' })), []);
  assert.deepEqual(parseRunnerPool([null, 'x', [1], { slot: 'a', label: 'bad label!' }, { slot: '', label: 'unreal-slot-a' }, { slot: 'a' }]), []);
  // A slot may be a number; a host may be omitted (null); a duplicate entry is kept once.
  assert.deepEqual(parseRunnerPool([{ slot: 3, label: 'unreal-slot-3' }, { slot: '3', label: 'unreal-slot-3' }]), [{ host: null, slot: '3', label: 'unreal-slot-3' }]);
  assert.equal(parseRunnerPool(POOL_JSON).length, 2);
});

test('guardCleanPath cleans only inside the work root and never the Lore workspace', () => {
  const root = '/srv/runner/_work';
  assert.equal(guardCleanPath(`${root}/skid-patrol-2219/checkout`, { workRoot: root, lore: '/srv/lore' }).ok, true);
  assert.equal(guardCleanPath(root, { workRoot: root }).ok, false);            // the root itself
  assert.equal(guardCleanPath('/srv/other', { workRoot: root }).ok, false);     // outside
  assert.equal(guardCleanPath(`${root}/../etc`, { workRoot: root }).ok, false); // escape
  assert.equal(guardCleanPath(`${root}/lore`, { workRoot: root, lore: `${root}/lore` }).ok, false); // is the Lore workspace
  assert.equal(guardCleanPath(`${root}/lore/sub`, { workRoot: root, lore: `${root}/lore` }).ok, false); // inside Lore
  assert.equal(guardCleanPath(`${root}/app`, { workRoot: root, lore: `${root}/app/lore` }).ok, false); // contains Lore
  assert.equal(guardCleanPath('C:\\runner\\_work\\repo', { workRoot: 'C:\\runner\\_work' }).ok, true);
  assert.equal(guardCleanPath('C:\\runner\\_work', { workRoot: 'C:\\runner\\_work' }).ok, false);
  assert.equal(guardCleanPath('D:\\other\\repo', { workRoot: 'C:\\runner\\_work' }).ok, false);
});

test('infraTelemetry records the class with zero model calls and zero cost', () => {
  const cls = describeClass('stale_process', { runner: 'r1', slot: 'a', infraAttempt: 1 });
  const t = infraTelemetry(cls);
  assert.equal(t.outcome, 'infrastructure_failed');
  assert.equal(t.infra.class, 'stale_process');
  assert.equal(t.infra.runner, 'r1');
  assert.equal(t.infra.slot, 'a');
  assert.equal(t.model_calls, 0);
  assert.equal(t.cost_usd, 0);
});

test('runnerHealth rows count failures, cleans, retries that landed and the last healthy run', () => {
  const rows = runnerHealth([
    { runner: 'r1', slot: 'a', outcome: 'infrastructure_failed', wall_s: 12.4, infra: { class: 'workspace_corrupt', runner: 'r1', slot: 'a', recovery: 'cleaned', infra_attempt: 1 } },
    { runner: 'r2', slot: 'a', outcome: 'completed', at: '2026-12-01T00:00:00Z', infra: { runner: 'r2', slot: 'a', infra_attempt: 2 } },
    { runner: 'r2', slot: 'a', outcome: 'completed', at: '2026-12-02T00:00:00Z' },
    { outcome: 'completed' },
  ]);
  assert.deepEqual(rows.map((r) => r.runner), ['r1', 'r2']);
  assert.equal(rows[0].failures.workspace_corrupt, 1);
  assert.equal(rows[0].cleaned, 1);
  assert.equal(rows[0].time_lost_s, 12);
  assert.equal(rows[1].retries_landed, 1);
  assert.equal(rows[1].last_healthy, '2026-12-02T00:00:00Z');
  assert.equal(rows[1].preflights, 2);
});

test('renderInfraComment names the class in plain words, with no raw log text, and one next step', () => {
  const cls = describeClass('disk_low', { runner: 'r1' });
  const text = renderInfraComment({ agent: 'cpp-implementer', cls, retried: false });
  assert.match(text, /infrastructure_failed/);
  assert.match(text, /\*\*Next step:\*\*/);
  assert.match(text, /frees disk space/);
  const retried = renderInfraComment({ agent: 'cpp-implementer', cls: describeClass('workspace_corrupt', { runner: 'r1', host: 'h1', slot: 'a', pool: POOL }), retried: true });
  assert.match(retried, /queued one retry/);
  assert.doesNotMatch(retried, /Next step:\*\* [^\n]*frees/);
});

test('renderInfraComment says no eligible runner when a slot-level failure has no sibling, and names the human step', () => {
  const cls = describeClass('workspace_corrupt', { runner: 'r1', host: 'h1', slot: 'a', pool: [{ host: 'h1', slot: 'a', label: 'unreal-slot-a' }] });
  const text = renderInfraComment({ agent: 'cpp-implementer', cls, retried: false });
  assert.match(text, /no eligible runner/);
  assert.doesNotMatch(text, /queued one retry/);
});

// The live pull request a retry of RETRY_WAKE is checked against: open, not halted, not a fork, same head.
const RETRY_SUBJECT = { type: 'pr', number: 9, headRef: 'factory/issue-9', headSha: 'abc' };
const LIVE_PR = { open: true, halted: false, fork: false, headRef: 'factory/issue-9', headSha: 'abc' };
// The payload finalize.mjs dispatches: the failed runner (guard defence) and the sibling label the job is pinned to.
const retryRoute = (wake, pr, target = 'unreal-slot-b') => route('repository_dispatch', { action: 'infra.retry', client_payload: { wake, exclude_runner: 'r1', target_label: target, infra_attempt: 2 } }, pr === undefined ? {} : { pr });

test('the infra.retry route re-wakes the same agent at the same hop and round, excluding the runner', () => {
  const orig = { agent: 'cpp-implementer', hop: 3, round: 2, subject: RETRY_SUBJECT };
  const r = retryRoute(orig, LIVE_PR);
  assert.equal(r.wake.length, 1);
  assert.equal(r.wake[0].agent, 'cpp-implementer');
  assert.equal(r.wake[0].hop, 3);
  assert.equal(r.wake[0].round, 2);
  assert.equal(r.wake[0].infra_attempt, 2);
  assert.equal(r.wake[0].exclude_runner, 'r1');
});

test('the infra.retry route refuses a pull request that is closed, halted, moved or from a fork (the live PR is checked)', () => {
  const wake = { agent: 'cpp-implementer', hop: 3, round: 0, subject: RETRY_SUBJECT };
  assert.equal(retryRoute(wake, LIVE_PR).wake.length, 1, 'control: the live PR at the same head is retried');
  const refused = [
    ['closed', { ...LIVE_PR, open: false }, /closed/],
    ['halted', { ...LIVE_PR, halted: true }, /halted/],
    ['moved', { ...LIVE_PR, headSha: 'def' }, /moved past/],
    ['from a fork', { ...LIVE_PR, fork: true }, /fork/],
    ['unreadable', undefined, /could not be read/],
  ];
  for (const [name, pr, why] of refused) {
    const r = retryRoute(wake, pr);
    assert.equal(r.wake.length, 0, `${name}: no agent is woken`);
    assert.match(r.ignore, why, `${name}: the reason is named`);
  }
});

test('the infra.retry route keeps the lane, runner and model the failed wake had', () => {
  // nit-sweeper's Source/ group runs on Windows (wake()), while its roster entry is hosted. The Windows runner labels come back with it.
  const windows = { agent: 'nit-sweeper', lane: 'windows', runs_on: ['self-hosted', 'windows', 'unreal-build'], model: 'haiku', effort: 'medium', hop: 1, round: 0, subject: { type: 'none' } };
  const w = retryRoute(windows, {}).wake[0];
  assert.equal(w.lane, 'windows');
  // The runner labels the agent takes, plus the sibling slot's label (every label must match, so the job lands on that slot).
  assert.deepEqual(w.runs_on, ['self-hosted', 'windows', 'unreal-build', 'unreal-slot-b']);
  // A fix round's model (sonnet from round 4) survives the retry; the roster's haiku does not replace it.
  const round4 = { agent: 'cpp-implementer', lane: 'windows', hop: 1, round: 4, model: 'sonnet', effort: 'high', subject: { type: 'none' } };
  const r4 = retryRoute(round4, {}).wake[0];
  assert.equal(r4.model, 'sonnet');
  assert.deepEqual(r4.runs_on, ['self-hosted', 'windows', 'unreal-build', 'unreal-slot-b'], 'a Windows wake gets the runner labels its agent takes, and the sibling label');
  // A hosted wake stays hosted, with no runner labels, even for a Windows-roster agent.
  const hosted = retryRoute({ agent: 'test-engineer', lane: 'hosted', hop: 1, round: 0, subject: { type: 'none' } }, {}).wake[0];
  assert.equal(hosted.lane, 'hosted');
  assert.equal(hosted.runs_on, undefined);
});

test('the infra.retry route refuses a Windows retry that names no valid target label', () => {
  const wake = { agent: 'cpp-implementer', lane: 'windows', hop: 1, round: 0, subject: RETRY_SUBJECT };
  for (const target of [null, '', 'bad label!', 'x'.repeat(61)]) {
    const r = retryRoute(wake, LIVE_PR, target);
    assert.equal(r.wake.length, 0, `target ${JSON.stringify(target)}: no agent is woken`);
    assert.match(r.ignore, /target_label/, `target ${JSON.stringify(target)}: the reason is named`);
  }
});

test('the infra.retry route pins a Windows retry to the sibling label, and the failed slot label is not in it', () => {
  const wake = { agent: 'cpp-implementer', lane: 'windows', hop: 1, round: 0, subject: RETRY_SUBJECT };
  const r = retryRoute(wake, LIVE_PR, 'unreal-slot-b');
  assert.equal(r.wake.length, 1);
  assert.equal(r.wake[0].target_label, 'unreal-slot-b');
  assert.ok(r.wake[0].runs_on.includes('unreal-slot-b'));
  assert.ok(!r.wake[0].runs_on.includes('unreal-slot-a'));
  // A hosted retry has no runner labels to pin, so it is not refused for lacking a target.
  const hosted = retryRoute({ ...wake, lane: 'hosted' }, LIVE_PR, null);
  assert.equal(hosted.wake.length, 1);
  assert.equal(hosted.wake[0].runs_on, undefined);
});

test('the excluded-runner guard stays in the workflow as defence in depth', () => {
  const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
  assert.match(wf, /Refuse an excluded runner/);
  assert.match(wf, /matrix\.wake\.exclude_runner == runner\.name/);
});

test('infraRetryPr reads the pull request an infra.retry names from its wake, and nothing else', () => {
  assert.equal(infraRetryPr({ wake: { subject: { type: 'pr', number: 9 } } }), 9);
  assert.equal(infraRetryPr({ wake: { subject: { type: 'pr', number: '12' } } }), 12);
  assert.equal(infraRetryPr({ wake: { subject: { type: 'issue', number: 9 } } }), undefined);
  assert.equal(infraRetryPr({ wake: { subject: { type: 'pr', number: 'x' } } }), undefined);
  assert.equal(infraRetryPr({ wake: { subject: { type: 'none' } } }), undefined);
  assert.equal(infraRetryPr({}), undefined);
});

test('the infra.retry route refuses a second attempt, an unknown agent and a bad hop', () => {
  const orig = { agent: 'cpp-implementer', hop: 3, round: 0 };
  assert.equal(route('repository_dispatch', { action: 'infra.retry', client_payload: { wake: orig, infra_attempt: 1 } }, {}).wake.length, 0);
  assert.equal(route('repository_dispatch', { action: 'infra.retry', client_payload: { wake: { ...orig, agent: 'nobody' }, infra_attempt: 2 } }, {}).wake.length, 0);
  assert.equal(route('repository_dispatch', { action: 'infra.retry', client_payload: { wake: { ...orig, hop: 99 }, infra_attempt: 2 } }, {}).wake.length, 0);
});

test('a host-level class dispatches no infra.retry, even with a sibling slot in the pool', async () => {
  const outDir = outDirWith({ 'infra.json': describeClass('lore_behind', { check: 'lore', runner: 'r1', host: 'h1', slot: 'a', infraAttempt: 1, pool: POOL }) });
  const gh = ghStub();
  const r = await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0, subject: { type: 'issue', number: 93 } }, outDir, env: ENV_POOL, gh, log: () => {}, annotate: () => {} });
  assert.equal(r.outcome, 'infrastructure_failed');
  assert.equal(gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches').length, 0);
});

test('a slot-level class with a sibling slot dispatches exactly one retry, pinned to the sibling label and never the failed slot', async () => {
  const outDir = outDirWith({ 'infra.json': describeClass('workspace_corrupt', { check: 'git', runner: 'r1', host: 'h1', slot: 'a', infraAttempt: 1, pool: POOL }) });
  const gh = ghStub();
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0, subject: { type: 'issue', number: 93 } }, outDir, env: ENV_POOL, gh, log: () => {}, annotate: () => {} });
  const d = gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches');
  assert.equal(d.length, 1);
  assert.equal(d[0].body.event_type, 'infra.retry');
  assert.equal(d[0].body.client_payload.target_label, 'unreal-slot-b');
  assert.notEqual(d[0].body.client_payload.target_label, 'unreal-slot-a');
  assert.equal(d[0].body.client_payload.exclude_runner, 'r1');
});

test('a slot-level class with no eligible sibling dispatches nothing, and the comment says no eligible runner', async () => {
  const alone = [{ host: 'h1', slot: 'a', label: 'unreal-slot-a' }];
  const outDir = outDirWith({ 'infra.json': describeClass('workspace_corrupt', { check: 'git', runner: 'r1', host: 'h1', slot: 'a', infraAttempt: 1, pool: alone }) });
  const gh = ghStub();
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0, subject: { type: 'issue', number: 93 } }, outDir, env: { RUNNER_NAME: 'r1', FACTORY_RUNNER_SLOTS: JSON.stringify(alone) }, gh, log: () => {}, annotate: () => {} });
  assert.equal(gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches').length, 0);
  const bodies = gh.calls.filter((c) => c.method === 'POST' && /\/comments$/.test(c.path)).map((c) => c.body.body);
  assert.ok(bodies.some((b) => /no eligible runner/.test(b)), 'the comment names the reason');
});

test('build.failed is never sent for an infrastructure failure', () => {
  const r = route('repository_dispatch', { action: 'build.failed', client_payload: { pr: 9, head_sha: 'abc', infra: true } }, { pr: { open: true, fork: false } });
  assert.equal(r.wake.length, 0);
});

function ghStub() {
  const calls = [];
  return {
    calls,
    req: async (method, path, body) => { calls.push({ method, path, body }); return null; },
  };
}

function outDirWith(files) {
  const dir = mkdtempSync(join(tmpdir(), 'infra-'));
  mkdirSync(dir, { recursive: true });
  for (const [name, value] of Object.entries(files)) {
    writeFileSync(join(dir, name), typeof value === 'string' ? value : JSON.stringify(value));
  }
  return dir;
}

test('a preflight failure on the first attempt dispatches exactly one infra.retry with the same hop and round', async () => {
  const cls = describeClass('workspace_corrupt', { runner: 'r1', host: 'h1', slot: 'a', infraAttempt: 1, pool: POOL });
  const outDir = outDirWith({ 'infra.json': cls });
  const gh = ghStub();
  const wake = { agent: 'cpp-implementer', hop: 2, round: 1, subject: { type: 'issue', number: 93 } };
  const r = await finalizeRun({ wake, outDir, env: ENV_POOL, gh, log: () => {}, annotate: () => {} });
  assert.equal(r.outcome, 'infrastructure_failed');
  const dispatches = gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches');
  assert.equal(dispatches.length, 1);
  assert.equal(dispatches[0].body.event_type, 'infra.retry');
  const p = dispatches[0].body.client_payload;
  assert.equal(p.wake.hop, 2);
  assert.equal(p.wake.round, 1);
  assert.equal(p.exclude_runner, 'r1');
  assert.equal(p.target_label, 'unreal-slot-b', 'pinned to the sibling slot label');
  assert.equal(p.infra_attempt, 2);
});

test('a second infrastructure failure does not retry again', async () => {
  const cls = describeClass('workspace_corrupt', { runner: 'r1', host: 'h1', slot: 'a', infraAttempt: 2, pool: POOL });
  const outDir = outDirWith({ 'infra.json': cls });
  const gh = ghStub();
  const r = await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 2, round: 0 }, outDir, env: ENV_POOL, gh, log: () => {}, annotate: () => {} });
  assert.equal(r.outcome, 'infrastructure_failed');
  assert.equal(gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches').length, 0);
});

test('a disk failure names a human and does not retry', async () => {
  const cls = describeClass('disk_low', { runner: 'r1', infraAttempt: 1 });
  const outDir = outDirWith({ 'infra.json': cls });
  const gh = ghStub();
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: {}, gh, log: () => {}, annotate: () => {} });
  assert.equal(gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches').length, 0);
});

test('a mid-run check id in failure.json is classified and retried, and the raw message is never stored', async () => {
  const outDir = outDirWith({ 'runner.json': { runner: 'r5', host: 'h1', slot: 'a', infra_attempt: 1, ok: true }, 'failure.json':{ step: 'apply', exit_code: 1, error_class: 'git', infra_check: 'git', at: new Date().toISOString() } });
  const gh = ghStub();
  const r = await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: ENV_POOL, gh, log: () => {}, annotate: () => {} });
  assert.equal(r.outcome, 'infrastructure_failed');
  const d = gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches');
  assert.equal(d.length, 1);
  assert.equal(d[0].body.client_payload.exclude_runner, 'r5');
  assert.equal(d[0].body.client_payload.target_label, 'unreal-slot-b');
});

test('the infra telemetry is what the run writes to out/run.json', async () => {
  const cls = describeClass('workspace_corrupt', { runner: 'r3', slot: 'b', infraAttempt: 1 });
  const outDir = outDirWith({ 'infra.json': cls });
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: {}, gh: null, log: () => {}, annotate: () => {} });
  const { readFileSync } = await import('node:fs');
  const run = JSON.parse(readFileSync(join(outDir, 'run.json'), 'utf8'));
  assert.equal(run.outcome, 'infrastructure_failed');
  assert.equal(run.infra.class, 'workspace_corrupt');
  assert.equal(run.infra.runner, 'r3');
  assert.equal(run.model_calls, 0);
});

test('the Stage 0 raw check file (no class yet) is classified and retried, with the runner and attempt it recorded', async () => {
  const outDir = outDirWith({ 'infra.json': { check: 'workspace', detail: 'not writable', runner: 'r4', slot: 'c', infra_attempt: '1', stage: 0 } });
  const gh = ghStub();
  const pool = JSON.stringify([{ slot: 'c', label: 'unreal-slot-c' }, { slot: 'd', label: 'unreal-slot-d' }]);
  const r = await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: { FACTORY_RUNNER_SLOTS: pool }, gh, log: () => {}, annotate: () => {} });
  assert.equal(r.outcome, 'infrastructure_failed');
  const run = JSON.parse((await import('node:fs')).readFileSync(join(outDir, 'run.json'), 'utf8'));
  assert.equal(run.infra.class, 'workspace_corrupt');
  assert.equal(run.infra.runner, 'r4');
  assert.equal(run.infra.infra_attempt, 1);
  const dispatches = gh.calls.filter((c) => c.path === '/repos/{repo}/dispatches');
  assert.equal(dispatches.length, 1);
  assert.equal(dispatches[0].body.client_payload.exclude_runner, 'r4');
  assert.equal(dispatches[0].body.client_payload.target_label, 'unreal-slot-d');
});

test('an infra fact with no runner is recorded as no runner, never as the apply job RUNNER_NAME', async () => {
  const outDir = outDirWith({ 'infra.json': describeClass('disk_low', { infraAttempt: 1 }) });
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: { RUNNER_NAME: 'GitHub Actions 42' }, gh: null, log: () => {}, annotate: () => {} });
  const run = JSON.parse((await import('node:fs')).readFileSync(join(outDir, 'run.json'), 'utf8'));
  assert.equal(run.infra.runner, null);
  assert.equal('runner' in run, false);
});

test('runner.json from a healthy preflight is what the finalizer reads as the runner', () => {
  const outDir = outDirWith({ 'runner.json': { runner: 'r7', slot: 'b', infra_attempt: 2, ok: true } });
  assert.deepEqual(runnerFacts(outDir), { runner: 'r7', host: null, slot: 'b', infraAttempt: 2, recovery: null });
  const withHost = outDirWith({ 'runner.json': { runner: 'r7', host: 'h9', slot: 'b', infra_attempt: 1, ok: true } });
  assert.equal(runnerFacts(withHost).host, 'h9');
});

test('a runner that passed after a clean is read as recovery cleaned, and any other recovery value is none', () => {
  const cleaned = outDirWith({ 'runner.json': { runner: 'r7', slot: 'b', infra_attempt: 1, ok: true, recovery: 'cleaned' } });
  assert.equal(runnerFacts(cleaned).recovery, 'cleaned');
  const other = outDirWith({ 'runner.json': { runner: 'r7', slot: 'b', infra_attempt: 1, ok: true, recovery: 'retried' } });
  assert.equal(runnerFacts(other).recovery, null);
});

test('a healthy run that passed after a clean is stamped cleaned, and runner health counts it as a recovery that worked', () => {
  const s = runnerStamp({ runner: 'r7', slot: 'b', infraAttempt: 1, recovery: 'cleaned' });
  assert.equal(s.infra.recovery, 'cleaned');
  assert.equal(s.infra.class, null);
  assert.equal(runnerStamp({ runner: 'r7' }).infra.recovery, null);
  const rows = runnerHealth([{ outcome: 'completed', at: '2026-12-16T12:00:00.000Z', ...s }]);
  assert.equal(rows[0].preflights, 1);
  assert.equal(rows[0].cleaned, 1);
  assert.deepEqual(rows[0].failures, {});
  assert.equal(rows[0].last_healthy, '2026-12-16T12:00:00.000Z');
});

test('runnerFacts ignores a runner.json that does not say the preflight passed', () => {
  assert.equal(runnerFacts(outDirWith({ 'runner.json': { runner: 'r7', slot: 'b', infra_attempt: 1 } })), null);
  assert.equal(runnerFacts(outDirWith({ 'runner.json': { runner: null, ok: true } })), null);
  assert.equal(runnerFacts(outDirWith({})), null);
});

test('a healthy run stamped by runnerStamp carries runner, slot and attempt into run.json', async () => {
  const outDir = outDirWith({ 'runner.json': { runner: 'r7', slot: 'b', infra_attempt: 2, ok: true } });
  await finalizeRun({ wake: { agent: 'cpp-implementer', hop: 1, round: 0 }, outDir, env: {}, gh: null, log: () => {}, annotate: () => {} });
  const run = JSON.parse((await import('node:fs')).readFileSync(join(outDir, 'run.json'), 'utf8'));
  assert.equal(run.runner, 'r7');
  assert.equal(run.slot, 'b');
  assert.equal(run.infra_attempt, 2);
  assert.equal(run.infra.class, null);
  const s = runnerStamp({ runner: 'r7', slot: 'b', infraAttempt: 2 });
  assert.equal(s.runner, run.runner);
});

test('runnerStamp keeps a runner-less stamp honest: no runner, attempt 1 when the attempt is not a positive integer', () => {
  const s = runnerStamp({ runner: null, slot: '', infraAttempt: 0 });
  assert.equal(s.runner, null);
  assert.equal(s.slot, null);
  assert.equal(s.infra_attempt, 1);
});

test('runnerHealth counts a healthy stamped run toward retries_landed and last_healthy', () => {
  const healthy = { outcome: 'completed', at: '2026-12-16T11:00:00.000Z', ...runnerStamp({ runner: 'r1', slot: 'a', infraAttempt: 2 }) };
  const rows = runnerHealth([healthy]);
  assert.equal(rows.length, 1);
  assert.equal(rows[0].runner, 'r1');
  assert.equal(rows[0].retries_landed, 1);
  assert.equal(rows[0].last_healthy, '2026-12-16T11:00:00.000Z');
  assert.equal(rows[0].preflights, 1);
});

test('runnerHealth skips a run with no runner instead of inventing one', () => {
  assert.deepEqual(runnerHealth([{ outcome: 'completed', at: '2026-12-16T11:00:00.000Z' }]), []);
});

test('retryDecision: host comparison ignores case, so the failed slot is still excluded', () => {
  const d = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'H1', slot: 'a', runner: 'r1', pool: POOL });
  assert.equal(d.retry, true);
  assert.equal(d.target_label, 'unreal-slot-b');
  const only = retryDecision({ class: 'workspace_corrupt', infraAttempt: 1, host: 'H1', slot: 'a', runner: 'r1', pool: [POOL[0]] });
  assert.equal(only.retry, false);
});
