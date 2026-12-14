import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { marker, parseMarkers, latestHop, incomingHop, nextHop } from '../factory/lib/hop.mjs';
import { route, classifySender, ROSTER } from '../factory/lib/routes.mjs';
import { validate } from '../factory/lib/validate.mjs';
import { planEffects, allowedLabels, isFactoryBranch, pushTarget } from '../factory/lib/effects.mjs';
import { buildPrompt, TOOLS } from '../factory/lib/prompts.mjs';
import { repoFromRemote } from '../factory/lib/github.mjs';
import { extractStructured } from '../factory/cli.mjs';
import { MAX_HOPS, LABELS } from '../factory/lib/config.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const env = { FACTORY_BOT_LOGIN: 'skid-factory[bot]' };
const human = { login: 'rhea-dev', type: 'User' };
const bot = { login: 'skid-factory[bot]', type: 'Bot' };
const repo = { full_name: 'o/r' };
const issue = (n, labels = []) => ({ number: n, labels: labels.map((name) => ({ name })) });

test('hop markers round-trip and the latest marker wins', () => {
  assert.equal(marker(2, 'triage'), '<!-- skid-factory:hop=2 agent=triage -->');
  assert.deepEqual(parseMarkers(`x ${marker(1)} y ${marker(3, 'a')}`), [{ hop: 1, agent: null }, { hop: 3, agent: 'a' }]);
  assert.equal(latestHop(['body', marker(4, 'a'), 'human comment', marker(1, 'b')]), 1);
  assert.equal(latestHop([]), 0);
  assert.throws(() => marker(-1));
});

test('humans restart the chain; the chain halts after MAX_HOPS', () => {
  assert.equal(incomingHop({ senderIsHuman: true, threadTexts: [marker(4)] }), 0);
  assert.equal(incomingHop({ senderIsHuman: false, dispatchHop: 3 }), 3);
  assert.equal(incomingHop({ senderIsHuman: false, threadTexts: [marker(2)] }), 2);
  assert.equal(nextHop(MAX_HOPS - 1), MAX_HOPS);
  assert.equal(nextHop(MAX_HOPS), null);
});

test('sender classification', () => {
  assert.equal(classifySender(human, env), 'human');
  assert.equal(classifySender(bot, env), 'factory');
  assert.equal(classifySender({ login: 'dependabot[bot]', type: 'Bot' }, env), 'other-bot');
});

test('issue routing: open → triage, labels → spec-writer/architect', () => {
  const r = (action, extra = {}) => route('issues', { action, sender: human, issue: issue(7), ...extra }, { env });
  assert.equal(r('opened').wake[0].agent, 'triage');
  assert.equal(r('labeled', { label: { name: LABELS.needsSpec } }).wake[0].agent, 'spec-writer');
  assert.equal(r('labeled', { label: { name: LABELS.needsPlan } }).wake[0].agent, 'architect');
  assert.equal(r('closed').wake.length, 0);
  assert.equal(route('issues', { action: 'opened', sender: human, issue: issue(7, [LABELS.halted]) }, { env }).wake.length, 0);
});

test('spec:approved: only a human; kind picks the implementer', () => {
  const approve = (sender, labels) => route('issues', { action: 'labeled', sender, label: { name: LABELS.specApproved }, issue: issue(9, labels) }, { env });
  assert.equal(approve(human, ['kind:systems']).wake[0].agent, 'cpp-implementer');
  assert.equal(approve(human, ['kind:story']).wake[0].agent, 'story-writer');
  assert.equal(approve(human, ['kind:content']).wake[0].agent, 'content-builder');
  const v = approve(bot, ['kind:systems']);
  assert.equal(v.wake.length, 0);
  assert.match(v.gateViolation, /only a human/);
});

test('other bots wake nothing', () => {
  assert.equal(route('issues', { action: 'opened', sender: { login: 'x[bot]', type: 'Bot' }, issue: issue(1) }, { env }).wake.length, 0);
});

test('pull requests: reviewers wake; forks and drafts do not', () => {
  const pr = (action, over = {}) => ({ action, sender: human, repository: repo, pull_request: { number: 3, draft: false, labels: [], head: { ref: 'factory/issue-1', sha: 'abc', repo }, ...over } });
  const names = (r) => r.wake.map((w) => w.agent).sort();
  assert.deepEqual(names(route('pull_request', pr('opened'), { env })), ['code-reviewer', 'test-engineer']);
  assert.deepEqual(names(route('pull_request', pr('synchronize'), { env, files: ['Content/Data/Story/Dialogue.csv'] })), ['code-reviewer', 'originality-reviewer']);
  assert.equal(route('pull_request', pr('opened', { head: { ref: 'x', sha: 'a', repo: { full_name: 'fork/r' } } }), { env }).wake.length, 0);
  assert.equal(route('pull_request', pr('opened', { draft: true }), { env }).wake.length, 0);
});

test('dispatch, workflow_run and tag routing', () => {
  const d = (action, client_payload) => route('repository_dispatch', { action, sender: bot, client_payload }, { env });
  assert.equal(d('build.failed', { pr: 4, head_ref: 'factory/issue-4' }).wake[0].agent, 'build-doctor');
  assert.equal(d('build.failed', {}).wake.length, 0);
  assert.equal(d('playtest.reported', { notes: 'x' }).wake[0].agent, 'playtest-analyst');
  assert.equal(d('session.summary', {}).wake.length, 0);
  const run = (conclusion, head = repo) => route('workflow_run', { sender: human, repository: repo, workflow_run: { name: 'Factory CI', conclusion, head_repository: head, head_sha: 's', pull_requests: [] } }, { env });
  assert.equal(run('success').wake[0].agent, 'perf-sentinel');
  assert.equal(run('failure').wake.length, 0);
  assert.equal(run('success', { full_name: 'fork/r' }).wake.length, 0);
  const tag = route('push', { ref: 'refs/tags/v0.1.0', sender: human }, { env });
  assert.deepEqual(tag.wake[0].subject, { type: 'tag', tag: 'v0.1.0' });
});

test('every wake carries the roster lane, model and effort', () => {
  const w = route('issues', { action: 'opened', sender: human, issue: issue(1) }, { env }).wake[0];
  assert.deepEqual({ lane: w.lane, model: w.model, effort: w.effort }, ROSTER.triage);
});

test('label allowlist never passes gate labels', () => {
  assert.deepEqual(allowedLabels(['kind:story', 'spec:approved', 'area:ai', 'factory:halted', 'needs-spec']), ['kind:story', 'area:ai']);
});

test('factory branch names', () => {
  assert.ok(isFactoryBranch('factory/issue-12'));
  for (const bad of ['main', 'factory/../main', 'factory/x.lock', 'factory/', 'feature/x', 'factory/a b']) assert.ok(!isFactoryBranch(bad), bad);
});

test('pushTarget only ever names a factory branch', () => {
  const pr = (headRef) => ({ type: 'pr', number: 2, headRef });
  assert.equal(pushTarget('cpp-implementer', { status: 'ready', branch: 'factory/issue-2' }), 'factory/issue-2');
  assert.equal(pushTarget('cpp-implementer', { status: 'blocked', branch: 'factory/issue-2' }), null);
  assert.equal(pushTarget('story-writer', { status: 'ready', branch: 'main' }), null);
  assert.equal(pushTarget('test-engineer', { committed: true }, pr('factory/issue-2')), 'factory/issue-2');
  assert.equal(pushTarget('test-engineer', { committed: true }, pr('steve/feature')), null);
  assert.equal(pushTarget('build-doctor', { fixed: false }, pr('factory/issue-2')), null);
  assert.equal(pushTarget('code-reviewer', { verdict: 'approve' }, pr('factory/issue-2')), null);
});

test('effects are signed with the hop marker and refuse non-factory branches', () => {
  const subject = { type: 'issue', number: 5 };
  const fx = planEffects('cpp-implementer', { status: 'ready', branch: 'factory/issue-5', title: 'T', body_markdown: 'B' }, { hop: 3, subject });
  const pr = fx.find((e) => e.op === 'createPr');
  assert.match(pr.body, /Closes #5/);
  assert.deepEqual(parseMarkers(pr.body).at(-1), { hop: 3, agent: 'cpp-implementer' });
  assert.throws(() => planEffects('cpp-implementer', { status: 'ready', branch: 'main', title: 'T', body_markdown: 'B' }, { hop: 3, subject }), /not a factory/);
});

test('validate catches schema violations', () => {
  const schema = JSON.parse(readFileSync(join(ROOT, 'factory/schemas/test-engineer.json'), 'utf8'));
  assert.deepEqual(validate(schema, { committed: true, summary_markdown: 's', tests_added: [] }), []);
  assert.ok(validate(schema, { committed: 'yes', summary_markdown: 's', tests_added: [] }).length);
  assert.ok(validate(schema, { committed: true, summary_markdown: 's', tests_added: [], extra: 1 }).length);
  assert.ok(validate(schema, { committed: true }).length);
});

test('extractStructured prefers structured_output, falls back to a JSON block', () => {
  assert.deepEqual(extractStructured({ structured_output: { a: 1 } }), { a: 1 });
  assert.deepEqual(extractStructured({ result: 'Done.\n```json\n{"b":2}\n```' }), { b: 2 });
  assert.throws(() => extractStructured({ result: 'no json here' }));
  // current CLI: an array of events, the answer on the last result event
  const events = [{ type: 'system', subtype: 'init' }, { type: 'assistant' }, { type: 'result', subtype: 'success', structured_output: { c: 3 }, result: '{"c":3}' }];
  assert.deepEqual(extractStructured(events), { c: 3 });
  // a failed run is reported as such, not parsed from prose
  assert.throws(() => extractStructured([{ type: 'result', subtype: 'error_max_turns', num_turns: 60, result: '{"summary":"x"}' }]), /error_max_turns after 60 turns/);
});

test('repoFromRemote parses https and ssh remotes', () => {
  assert.equal(repoFromRemote('https://github.com/SandboxServers/skid-patrol-2219.git'), 'SandboxServers/skid-patrol-2219');
  assert.equal(repoFromRemote('git@github.com:a/b.git'), 'a/b');
});

test('roster, schemas, prompts, tools and agent files agree', () => {
  const agentsDir = join(ROOT, 'plugins/skid-factory/agents');
  const files = readdirSync(agentsDir).filter((f) => f.endsWith('.md'));
  assert.deepEqual(files.map((f) => f.slice(0, -3)).sort(), Object.keys(ROSTER).sort());
  for (const f of files) {
    const name = f.slice(0, -3);
    const fm = readFileSync(join(agentsDir, f), 'utf8').match(/^---\r?\n([\s\S]*?)\r?\n---/)?.[1] ?? '';
    const field = (k) => fm.match(new RegExp(`^${k}:\\s*(.+)$`, 'm'))?.[1].trim();
    assert.equal(field('name'), name, `${f} name`);
    assert.equal(field('model'), ROSTER[name].model, `${f} model`);
    assert.equal(field('effort'), ROSTER[name].effort, `${f} effort`);
    assert.ok(field('description'), `${f} description`);
    if (ROSTER[name].lane === 'cloud') continue; // docs-keeper runs as a scheduled task, not through the CLI
    JSON.parse(readFileSync(join(ROOT, 'factory/schemas', `${name}.json`), 'utf8'));
    assert.ok(TOOLS[name]?.length, `${name} has tools`);
    assert.match(buildPrompt(name, { subject: { type: 'issue', number: 1, headRef: 'factory/x', headSha: 'abc' }, hop: 1, event: 'test', data: {} }), /structured result/);
  }
});

test('agent tools never include GitHub writes or pushes', () => {
  for (const [agent, tools] of Object.entries(TOOLS)) {
    for (const t of tools) assert.doesNotMatch(t, /git push|gh (pr|issue) (create|edit|comment|merge)|gh api/, `${agent}: ${t}`);
  }
});

test('content-builder lists Lore assets in the PR, and only Content/ binaries validate', async () => {
  const { loreAssetsNote } = await import('../factory/lib/effects.mjs');
  const { validate } = await import('../factory/lib/validate.mjs');
  const { readFileSync } = await import('node:fs');
  assert.equal(loreAssetsNote({}), '');
  const note = loreAssetsNote({ lore_assets: ['Content/Maps/E1M01.umap'] }, { runUrl: 'https://example.test/run' });
  assert.match(note, /Binary assets for Lore/);
  assert.match(note, /manifest\.txt/);
  assert.match(note, /`Content\/Maps\/E1M01\.umap`/);
  const schema = JSON.parse(readFileSync(new URL('../factory/schemas/content-builder.json', import.meta.url)));
  const base = { status: 'ready', branch: 'factory/issue-1', title: 't', body_markdown: 'b' };
  assert.equal(validate(schema, { ...base, lore_assets: ['Content/Maps/E1M01.umap'] }).length, 0);
  assert.ok(validate(schema, { ...base, lore_assets: ['Source/evil.cpp'] }).length > 0);
  assert.ok(validate(schema, { ...base, lore_assets: ['Content/../x.uasset'] }).length > 0);
});

test('perf-sentinel: a capture that could not run is an error, not a regression', () => {
  const subject = { type: 'pr', number: 7, headSha: 'abc' };
  const perf = (out) => planEffects('perf-sentinel', { budget_ms: 6.5, report_markdown: 'r', ...out }, { hop: 1, subject }).find((f) => f.op === 'status');
  assert.equal(perf({ within_budget: true, frame_ms: 5.1 }).state, 'success');
  assert.equal(perf({ within_budget: false, frame_ms: 8.2 }).state, 'failure');
  assert.equal(perf({ within_budget: true, frame_ms: null }).state, 'success');
  const notRun = perf({ within_budget: false, frame_ms: null });
  assert.equal(notRun.state, 'error');
  assert.match(notRun.description, /Not measured/);
});
