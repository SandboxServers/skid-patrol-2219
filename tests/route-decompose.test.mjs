// Routing for decomposed work (#92): an invalid plan is refused, a valid one wakes `decompose` and no
// implementer, a child waits for its open blockers, and a created child wakes no triage.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { route } from '../factory/lib/routes.mjs';
import { renderPackageTable, workPackagesMarker, packageMarker } from '../factory/lib/packages.mjs';
import { factoryBotLogin } from '../factory/lib/config.mjs';
import { stripUnknown } from '../factory/lib/validate.mjs';

const ENV = { FACTORY_BOT_LOGIN: factoryBotLogin() };
const HUMAN = { login: 'Cadacious', type: 'User' };

const EXECUTION = { complexity: 'large', estimated_turns: 100, decomposition_required: true, rationale: 'Too big for one run.' };
const PACKAGES = [
  { id: 'WP1', title: 'Core types', depends_on: [], acceptance: ['Types compile.'], estimated_turns: 20, scope: 'Core types only.' },
  { id: 'WP2', title: 'Skid hook', depends_on: ['WP1'], acceptance: ['Skid uses the types.'], estimated_turns: 20, scope: 'Skid side only.' },
];

/** The plan comment body as the architect's apply step writes it: a table plus the hidden block. */
const planBody = (packages = PACKAGES, execution = EXECUTION) =>
  `## Module plan\n\n${renderPackageTable(packages)}\n\n${workPackagesMarker({ execution, work_packages: packages })}\n`;

const approval = (number, labels, body = 'Parent body.') => ({
  action: 'labeled',
  label: { name: 'spec:approved' },
  issue: { number, title: `Issue ${number}`, body, labels: labels.map((name) => ({ name })) },
  sender: HUMAN,
});
const parentLabels = ['kind:systems', 'area:skid', 'spec:approved'];
const brief = { body: '## Design brief\n\nGoal.' };
const parentCtx = (plan) => ({ env: ENV, spec: { brief, plan: plan === undefined ? { body: planBody() } : plan } });

const agents = (decision) => decision.wake.map((w) => w.agent);

test('an approved, valid decomposed plan wakes decompose and no implementer', () => {
  const d = route('issues', approval(10, parentLabels), parentCtx());
  assert.deepEqual(agents(d), []);
  assert.deepEqual(d.decompose, { issue: 10, count: 2 });
});

test('an approved parent with an invalid decomposition is refused, naming the failed rule', () => {
  const bad = [{ ...PACKAGES[1], depends_on: ['WP9'] }, PACKAGES[0]];
  const d = route('issues', approval(10, parentLabels), parentCtx({ body: planBody(bad) }));
  assert.deepEqual(agents(d), []);
  assert.equal(d.decompose, undefined);
  assert.match(d.notice, /Not started: the decomposition is invalid/);
  assert.match(d.notice, /unknown-dependency/);
});

test('an approved parent with a cycle is refused with the cycle rule named', () => {
  const cyc = [
    { ...PACKAGES[0], depends_on: ['WP2'] },
    { ...PACKAGES[1], depends_on: ['WP1'] },
  ];
  const d = route('issues', approval(10, parentLabels), parentCtx({ body: planBody(cyc) }));
  assert.match(d.notice, /cycle/);
  assert.equal(d.decompose, undefined);
});

test('an unsized (not decomposed) plan still routes to the implementer as before', () => {
  const plain = { execution: { complexity: 'small', estimated_turns: 10, decomposition_required: false, rationale: 'Small.' }, work_packages: [] };
  const body = `## Module plan\n\n${workPackagesMarker(plain)}\n`;
  const d = route('issues', approval(10, ['kind:chore', 'area:factory', 'spec:approved']), { env: ENV, spec: { brief, plan: { body } } });
  assert.equal(d.decompose, undefined);
  assert.deepEqual(agents(d), ['cpp-implementer']);
});

// A child's own module plan is the package scope that decompose posts: no work-packages block, so it is not decomposed.
const CHILD_PLAN = '## Module plan\n\nScope: the core types only.\n';

const child = (labels = ['kind:systems', 'area:skid', 'spec:approved']) =>
  approval(21, labels, `Goal.\n\n${packageMarker({ parent: 10, id: 'WP2', plan: 'a'.repeat(64) })}`);

test('a child is refused while a blocker is open, and the notice names it', () => {
  const d = route('issues', child(), { env: ENV, spec: { brief, plan: { body: CHILD_PLAN } }, blockers: { open: [20] } });
  assert.deepEqual(agents(d), []);
  assert.match(d.notice, /Not started: blocked by #20 \(open\)/);
  assert.match(d.notice, /Re-add `spec:approved` when it merges/);
});

test('a child is accepted once its blockers have closed, and the implementer starts', () => {
  const d = route('issues', child(), { env: ENV, spec: { brief, plan: { body: CHILD_PLAN } }, blockers: { open: [] } });
  assert.equal(d.notice, undefined);
  assert.deepEqual(agents(d), ['cpp-implementer']);
});

test('a child whose blockers cannot be read fails closed, and nothing starts', () => {
  const d = route('issues', child(), { env: ENV, spec: { brief, plan: { body: CHILD_PLAN } }, blockers: { error: 'HTTP 503' } });
  assert.deepEqual(agents(d), []);
  assert.match(d.notice, /could not read the blockers/);
});

test('a child approved with no blocker read at all also fails closed', () => {
  const d = route('issues', child(), { env: ENV, spec: { brief, plan: { body: CHILD_PLAN } } });
  assert.deepEqual(agents(d), []);
  assert.match(d.notice, /could not read the blockers/);
});

test('an opened issue carrying the package marker wakes no one (no triage over a created child)', () => {
  const payload = {
    action: 'opened',
    issue: { number: 21, title: 'Parent — WP2: Skid hook', body: packageMarker({ parent: 10, id: 'WP2', plan: 'a'.repeat(64) }), labels: [{ name: 'kind:systems' }] },
    sender: { login: factoryBotLogin(), type: 'Bot' },
  };
  const d = route('issues', payload, { env: ENV });
  assert.deepEqual(agents(d), []);
  assert.match(d.ignore, /planned by its parent/);
});

test('an opened issue without the marker still goes to triage', () => {
  const payload = { action: 'opened', issue: { number: 22, title: 'Plain', body: 'Plain body.', labels: [] }, sender: HUMAN };
  assert.deepEqual(agents(route('issues', payload, { env: ENV })), ['triage']);
});

test('a decomposed approval from a bot is refused as a gate violation, not decomposed', () => {
  const payload = { ...approval(10, parentLabels), sender: { login: 'some-app[bot]', type: 'Bot' } };
  const d = route('issues', payload, parentCtx());
  assert.equal(d.decompose, undefined);
  assert.deepEqual(agents(d), []);
});

test('schema rollout: an older schema strips the new architect fields and the result still passes', () => {
  // The default branch's older schema has no `execution` or `work_packages`; apply strips them, with a warning.
  const older = { type: 'object', additionalProperties: false, properties: { plan: { type: 'string' } }, required: ['plan'] };
  const result = { plan: 'x', execution: EXECUTION, work_packages: PACKAGES };
  const { value, stripped } = stripUnknown(older, result);
  assert.deepEqual(value, { plan: 'x' });
  assert.deepEqual(stripped, ['$.execution', '$.work_packages']);
});
