// The job-level gate in factory.yml (#179): events that can wake nobody end before a runner is allocated, and every
// event that wakes an agent still passes. The table runs the router and the gate side by side; the last tests keep
// factory.yml's `if:` text in step with runnerGate in routes.mjs.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { route, runnerGate } from '../factory/lib/routes.mjs';
import { ROUTE_WAKE_LABELS, LABELS, factoryBotLogin } from '../factory/lib/config.mjs';

const ENV = { FACTORY_BOT_LOGIN: factoryBotLogin() };
const HUMAN = { login: 'Cadacious', type: 'User' };
const BOT_SENDER = { login: factoryBotLogin(), type: 'Bot' };
const REPO = { full_name: 'SandboxServers/skid-patrol-2219', default_branch: 'main' };

const issue = (labels = ['kind:chore'], extra = {}) => ({ number: 179, title: 'Issue', body: 'Body.', user: { login: HUMAN.login }, labels: labels.map((name) => ({ name })), ...extra });
const label = (name) => ({ name });
const pr = (extra = {}) => ({
  number: 42, draft: false, merged: false, user: { login: HUMAN.login },
  head: { ref: 'feature/x', sha: 'a'.repeat(40), repo: { full_name: REPO.full_name } }, base: { ref: 'main' }, labels: [], ...extra,
});
const brief = { body: '## Design brief\n\nGoal.' };
const specCtx = { env: ENV, spec: { brief } };

const ROWS = [
  // Issues: the three spec labels wake; opened wakes triage; closed finalises the scorecard (no wake, but an effect).
  { name: 'issue opened wakes triage', event: 'issues', payload: { action: 'opened', issue: issue(), sender: HUMAN }, gate: true, wakes: ['triage'] },
  { name: 'needs-spec wakes spec-writer', event: 'issues', payload: { action: 'labeled', label: label(LABELS.needsSpec), issue: issue(['kind:systems']), sender: HUMAN }, gate: true, wakes: ['spec-writer'] },
  { name: 'needs-plan wakes architect', event: 'issues', payload: { action: 'labeled', label: label(LABELS.needsPlan), issue: issue(['kind:systems']), sender: HUMAN }, gate: true, wakes: ['architect'] },
  { name: 'spec:approved by a human wakes the implementer', event: 'issues', payload: { action: 'labeled', label: label(LABELS.specApproved), issue: issue(['kind:chore']), sender: HUMAN }, ctx: specCtx, gate: true, wakes: ['cpp-implementer'] },
  { name: 'spec:approved by a bot is refused but still routed', event: 'issues', payload: { action: 'labeled', label: label(LABELS.specApproved), issue: issue(['kind:chore']), sender: BOT_SENDER }, ctx: specCtx, gate: true, wakes: [] },
  { name: 'issue closed sets off its final scorecard (no wake)', event: 'issues', payload: { action: 'closed', issue: issue(), sender: HUMAN }, gate: true, wakes: [] },
  { name: 'kind label exits at the gate', event: 'issues', payload: { action: 'labeled', label: label('kind:chore'), issue: issue(), sender: HUMAN }, gate: false, wakes: [] },
  { name: 'priority label exits at the gate', event: 'issues', payload: { action: 'labeled', label: label('priority:high'), issue: issue(), sender: HUMAN }, gate: false, wakes: [] },
  { name: 'spec:ready (display) exits at the gate', event: 'issues', payload: { action: 'labeled', label: label(LABELS.specReady), issue: issue(), sender: HUMAN }, gate: false, wakes: [] },
  { name: 'factory:autofix exits at the gate', event: 'issues', payload: { action: 'labeled', label: label(LABELS.autofix), issue: issue(), sender: HUMAN }, gate: false, wakes: [] },
  { name: 'factory:halted exits at the gate', event: 'issues', payload: { action: 'labeled', label: label(LABELS.halted), issue: issue(), sender: HUMAN }, gate: false, wakes: [] },

  // Pull requests: lifecycle actions and the awaiting:lore removal; other label changes exit at the gate.
  { name: 'pr opened wakes the reviewers', event: 'pull_request', payload: { action: 'opened', pull_request: pr(), repository: REPO, sender: HUMAN }, ctx: { files: ['Source/A.cpp'] }, gate: true, wakes: ['test-engineer', 'code-reviewer'] },
  { name: 'pr synchronize wakes the code reviewer', event: 'pull_request', payload: { action: 'synchronize', pull_request: pr(), repository: REPO, sender: HUMAN }, ctx: { files: ['Source/A.cpp'] }, gate: true, wakes: ['code-reviewer'] },
  { name: 'pr unlabeled awaiting:lore clears the dependency', event: 'pull_request', payload: { action: 'unlabeled', label: label(LABELS.awaitingLore), pull_request: pr(), repository: REPO, sender: HUMAN }, gate: true, wakes: [] },
  { name: 'pr merged closes its scorecard', event: 'pull_request', payload: { action: 'closed', pull_request: pr({ merged: true, merged_at: '2026-12-16T00:00:00Z' }), repository: REPO, sender: HUMAN }, gate: true, wakes: [] },
  { name: 'pr unlabeled factory:autofix exits at the gate', event: 'pull_request', payload: { action: 'unlabeled', label: label(LABELS.autofix), pull_request: pr(), repository: REPO, sender: HUMAN }, gate: false, wakes: [] },
  { name: 'pr unlabeled kind label exits at the gate', event: 'pull_request', payload: { action: 'unlabeled', label: label('kind:chore'), pull_request: pr(), repository: REPO, sender: HUMAN }, gate: false, wakes: [] },

  // Dispatches: every factory dispatch routes; a session summary is logged by the session, not routed.
  { name: 'dispatch session.summary exits at the gate', event: 'repository_dispatch', payload: { action: 'session.summary', client_payload: {}, sender: BOT_SENDER }, gate: false, wakes: [] },
  { name: 'dispatch review.changes passes the gate', event: 'repository_dispatch', payload: { action: 'review.changes', client_payload: {}, sender: BOT_SENDER }, gate: true, wakes: [] },

  // Factory CI: a success wakes perf, a failure takes factory:ready off and reports build.failed; a cancelled or skipped run exits.
  { name: 'CI success wakes perf-sentinel', event: 'workflow_run', payload: { workflow_run: { name: 'Factory CI', conclusion: 'success', head_branch: 'feature/x', head_sha: 'a'.repeat(40), head_repository: REPO, pull_requests: [{ number: 42 }] }, repository: REPO, sender: BOT_SENDER }, ctx: { files: ['Source/A.cpp'] }, gate: true, wakes: ['perf-sentinel'] },
  { name: 'CI failure passes the gate', event: 'workflow_run', payload: { workflow_run: { name: 'Factory CI', conclusion: 'failure', head_branch: 'feature/x', head_sha: 'a'.repeat(40), head_repository: REPO, pull_requests: [{ number: 42 }] }, repository: REPO, sender: BOT_SENDER }, gate: true, wakes: [] },
  // Named exception: a cancelled run used to take factory:ready off (readyOff). It now exits at the gate; a superseding
  // push already takes the label off through its synchronize event.
  { name: 'CI cancelled exits at the gate (named exception: no readyOff)', event: 'workflow_run', payload: { workflow_run: { name: 'Factory CI', conclusion: 'cancelled', head_branch: 'feature/x', head_sha: 'a'.repeat(40), head_repository: REPO, pull_requests: [{ number: 42 }] }, repository: REPO, sender: BOT_SENDER }, gate: false, wakes: [], allowedLoss: ['readyOff'] },
  { name: 'CI skipped exits at the gate', event: 'workflow_run', payload: { workflow_run: { name: 'Factory CI', conclusion: 'skipped', head_branch: 'feature/x', head_sha: 'a'.repeat(40), head_repository: REPO, pull_requests: [{ number: 42 }] }, repository: REPO, sender: BOT_SENDER }, gate: false, wakes: [], allowedLoss: ['readyOff'] },

  // Pushes: only a version tag routes (release-captain); a push to main wakes no one.
  { name: 'version tag wakes release-captain', event: 'push', payload: { ref: 'refs/tags/v1.0.0', repository: REPO, sender: HUMAN }, gate: true, wakes: ['release-captain'] },
  { name: 'push to main exits at the gate', event: 'push', payload: { ref: 'refs/heads/main', repository: REPO, sender: HUMAN }, gate: false, wakes: [] },

  // Comments: only an amendment reaches route.
  { name: 'ordinary comment exits at the gate', event: 'issue_comment', payload: { action: 'created', issue: issue(), comment: { body: 'Looks good.' }, sender: HUMAN }, gate: false, wakes: [] },
  { name: '/amend passes the gate', event: 'issue_comment', payload: { action: 'created', issue: issue(), comment: { body: '/amend supersedes #1' }, sender: HUMAN }, gate: true, wakes: [] },

  // Sweeps: the schedule routes; a dispatch that is a republish belongs to the republish job.
  { name: 'schedule passes the gate', event: 'schedule', payload: { sender: BOT_SENDER }, gate: true, wakes: [] },
  { name: 'republish dispatch exits at the gate', event: 'workflow_dispatch', payload: { inputs: { republish_run: '123' }, sender: HUMAN }, gate: false, wakes: [] },
  { name: 'manual sweep dispatch passes the gate', event: 'workflow_dispatch', payload: { inputs: { republish_run: '' }, sender: HUMAN }, gate: true, wakes: [] },
];

for (const row of ROWS) {
  test(`route gate: ${row.name}`, () => {
    const gate = runnerGate(row.event, row.payload);
    assert.equal(gate, row.gate, `runnerGate(${row.event}) should be ${row.gate}`);
    const d = route(row.event, row.payload, { env: ENV, ...(row.ctx ?? {}) });
    const wakes = d.wake.map((w) => w.agent);
    if (row.wakes.length) assert.deepEqual(wakes, row.wakes, 'the router must still wake the same agents');
    if (!gate) {
      // Exiting at the gate must lose no wake and no route effect, except the named exceptions.
      assert.deepEqual(wakes, [], 'an event the gate skips must wake nobody');
      for (const effect of ['readyOff', 'clearDependency', 'carry', 'decompose', 'notice']) {
        if (row.allowedLoss?.includes(effect)) continue;
        assert.equal(d[effect], undefined, `an event the gate skips must not set ${effect}`);
      }
    }
    if (row.wakes.length) assert.equal(gate, true, 'an event that wakes an agent must pass the gate');
  });
}

test('the gate table covers every label the router reads on issues and pull requests', () => {
  const issueLabels = new Set(ROWS.filter((r) => r.event === 'issues' && r.payload.action === 'labeled').map((r) => r.payload.label.name));
  for (const name of ROUTE_WAKE_LABELS.issuesLabeled) assert.ok(issueLabels.has(name), `no row for issues labeled ${name}`);
  assert.deepEqual([...ROUTE_WAKE_LABELS.pullRequestUnlabeled], [LABELS.awaitingLore]);
});

// factory.yml's `if:` must say what runnerGate says. The check reads the workflow text; a drift fails here.
// Read with LF line endings: the working copy may be CRLF on Windows.
const workflowText = readFileSync(fileURLToPath(new URL('../.github/workflows/factory.yml', import.meta.url)), 'utf8').replace(/\r\n/g, '\n');
/** The text of one job's block: from its key to the next job key (two-space indent). */
function jobBlock(job) {
  const start = workflowText.indexOf(`\n  ${job}:\n`);
  assert.ok(start >= 0, `job ${job} is in factory.yml`);
  const rest = workflowText.slice(start + 1);
  const next = /\n {2}[a-z][a-z-]*:\n/.exec(rest.slice(1));
  return next ? rest.slice(0, next.index + 1) : rest;
}
function jobIf(job) {
  const block = jobBlock(job);
  const i = block.indexOf('if: >-');
  assert.ok(i >= 0, `${job} has a job-level if`);
  return block.slice(i);
}

for (const job of ['route']) {
  test(`factory.yml ${job} gate names exactly the labels routes.mjs reads`, () => {
    const text = jobIf(job);
    const named = [...text.matchAll(/github\.event\.label\.name == '([^']+)'/g)].map((m) => m[1]).sort();
    const expected = [...ROUTE_WAKE_LABELS.issuesLabeled, ...ROUTE_WAKE_LABELS.pullRequestUnlabeled].sort();
    assert.deepEqual(named, expected.sort());
  });

  test(`factory.yml ${job} gate has the events runnerGate allows`, () => {
    const text = jobIf(job);
    for (const needle of [
      "github.event_name == 'issue_comment' && startsWith(github.event.comment.body, '/amend')",
      "github.event.action != 'session.summary'",
      "github.event.workflow_run.conclusion != 'cancelled' && github.event.workflow_run.conclusion != 'skipped'",
      "github.event_name == 'push' && startsWith(github.ref, 'refs/tags/v')",
      "github.event_name == 'schedule'",
      "github.event_name == 'workflow_dispatch' && inputs.republish_run == ''",
    ]) assert.ok(text.includes(needle), `${job} gate lacks: ${needle}`);
  });
}

test('the reconcile watchdog gate stays on the low-rate set (#135), never on labels, comments or issues', () => {
  const text = jobIf('reconcile-watchdog');
  const events = JSON.parse(text.match(/contains\(fromJSON\('(\[[^']*\])'\), github\.event_name\)/)[1]);
  assert.deepEqual([...events].sort(), ['repository_dispatch', 'schedule', 'workflow_dispatch']);
  assert.ok(!/github\.event\.label\.name/.test(text), 'no label filter on the watchdog');
  assert.ok(!/issue_comment|'issues'|'pull_request'/.test(text), 'no issue, PR or comment wake on the watchdog');
  assert.ok(text.includes("github.event.workflow_run.conclusion != 'cancelled' && github.event.workflow_run.conclusion != 'skipped'"), 'a cancelled or skipped CI run starts no runner');
});

test('the route job can read the Actions API for the scorecard (actions: read)', () => {
  const block = jobIf('route');
  assert.ok(block.includes('github.event.action == \'closed\''), 'the route gate still lets a close through');
  assert.match(jobBlock('route'), /\n\s+actions: read\b/);
});
