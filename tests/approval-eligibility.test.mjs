// The shared approval eligibility rule (#176): a decomposed parent is never eligible, a work package waits for its
// native blockers and fails closed, and only a bot-written package marker makes a child. The approval route, the
// reconcile planner and the live check on a factory.reconcile dispatch all call the same function.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { approvalEligibility, planIsDecomposed, packageMarkerOf, packageMarker, workPackagesMarker } from '../factory/lib/packages.mjs';
import { route } from '../factory/lib/routes.mjs';
import { factoryBotLogin } from '../factory/lib/config.mjs';

const BOT = factoryBotLogin();
const bot = { login: BOT, type: 'Bot' };
const human = { login: 'rhea-dev', type: 'User' };
const env = { FACTORY_BOT_LOGIN: BOT };
const CHILD = { parent: 10, id: 'WP2', plan: 'a'.repeat(64) };

const EXECUTION = { complexity: 'large', estimated_turns: 100, decomposition_required: true, rationale: 'Too big for one run.' };
const PACKAGES = [
  { id: 'WP1', title: 'Core types', depends_on: [], acceptance: ['Types compile.'], estimated_turns: 20, scope: 'Core types only.' },
  { id: 'WP2', title: 'Skid hook', depends_on: ['WP1'], acceptance: ['Skid uses the types.'], estimated_turns: 20, scope: 'Skid side only.' },
];
const decomposedBlock = `## Module plan\n\n${workPackagesMarker({ execution: EXECUTION, work_packages: PACKAGES })}\n`;
const plainBlock = `## Module plan\n\n${workPackagesMarker({ execution: { complexity: 'small', estimated_turns: 10, decomposition_required: false, rationale: 'Small.' }, work_packages: [] })}\n`;

// Pure rule ------------------------------------------------------------------------------------------------------

test('eligibility: a decomposed parent is never eligible, by its label or by its plan', () => {
  const byLabel = approvalEligibility({ labels: ['kind:systems', 'factory:decomposed'] });
  assert.equal(byLabel.ok, false);
  assert.equal(byLabel.kind, 'decomposed-parent');
  const byPlan = approvalEligibility({ labels: ['kind:systems'], planDecomposed: true });
  assert.equal(byPlan.kind, 'decomposed-parent');
  assert.match(byPlan.reason, /decomposed parent/);
});

test('eligibility: a plain approved issue with no package marker is eligible, whatever its blockers say', () => {
  assert.deepEqual(approvalEligibility({ labels: ['kind:chore'] }), { ok: true });
  assert.deepEqual(approvalEligibility({ labels: ['kind:chore'], blockers: { open: [9] } }), { ok: true });
});

test('eligibility: a work package with an open blocker is blocked, and names every open blocker', () => {
  const r = approvalEligibility({ labels: ['kind:systems'], packageMarker: CHILD, blockers: { open: [20, 21] } });
  assert.equal(r.ok, false);
  assert.equal(r.kind, 'blocked');
  assert.deepEqual(r.open, [20, 21]);
  assert.equal(r.reason, 'blocked by #20, #21 (open)');
});

test('eligibility: a work package whose blockers are all closed is eligible', () => {
  assert.deepEqual(approvalEligibility({ labels: ['kind:systems'], packageMarker: CHILD, blockers: { open: [] } }), { ok: true });
});

test('eligibility: a work package whose blocker read failed fails closed, and keeps the error', () => {
  const r = approvalEligibility({ labels: ['kind:systems'], packageMarker: CHILD, blockers: { error: 'HTTP 503' } });
  assert.equal(r.ok, false);
  assert.equal(r.kind, 'blockers-unreadable');
  assert.equal(r.error, 'HTTP 503');
  assert.match(r.reason, /could not be read \(HTTP 503\)/);
});

test('eligibility: a work package whose blockers were not read at all fails closed, with no error', () => {
  const r = approvalEligibility({ labels: ['kind:systems'], packageMarker: CHILD });
  assert.equal(r.ok, false);
  assert.equal(r.kind, 'blockers-unreadable');
  assert.equal(r.error, undefined);
  // A malformed read is not a read either.
  assert.equal(approvalEligibility({ packageMarker: CHILD, blockers: { open: 'twenty' } }).kind, 'blockers-unreadable');
  assert.equal(approvalEligibility({ packageMarker: CHILD, blockers: {} }).kind, 'blockers-unreadable');
});

// Bot-only markers -----------------------------------------------------------------------------------------------

test('a forged package marker in a human\'s issue body does not make that issue a child', () => {
  const body = `My own issue.\n\n${packageMarker(CHILD)}`;
  assert.equal(packageMarkerOf(body, human.login, BOT), null);
  // So the ordinary rules apply: no blocker is needed and the issue is eligible.
  assert.deepEqual(approvalEligibility({ labels: ['kind:systems'], packageMarker: packageMarkerOf(body, human.login, BOT) }), { ok: true });
});

test('the same marker from the factory\'s bot is a child, and then its blockers decide', () => {
  const pkg = packageMarkerOf(packageMarker(CHILD), BOT, BOT);
  assert.deepEqual(pkg, CHILD);
  assert.equal(approvalEligibility({ packageMarker: pkg }).kind, 'blockers-unreadable');
});

// The plan's decomposition ----------------------------------------------------------------------------------------

test('planIsDecomposed: a bot-written decomposed plan block is decomposed', () => {
  assert.equal(planIsDecomposed({ body: decomposedBlock, author: BOT }, BOT), true);
});

test('planIsDecomposed: a decomposed plan that is invalid still counts as decomposed (never an implementer\'s)', () => {
  const invalid = `## Module plan\n\n${workPackagesMarker({ execution: EXECUTION, work_packages: [{ ...PACKAGES[1], depends_on: ['WP9'] }, PACKAGES[0]] })}\n`;
  assert.equal(planIsDecomposed({ body: invalid, author: BOT }, BOT), true);
});

test('planIsDecomposed: a human-written block is not trusted, and a plain or absent plan is not decomposed', () => {
  assert.equal(planIsDecomposed({ body: decomposedBlock, author: human.login }, BOT), false);
  assert.equal(planIsDecomposed({ body: plainBlock, author: BOT }, BOT), false);
  assert.equal(planIsDecomposed({ body: '## Module plan\n\nScope only.\n', author: BOT }, BOT), false);
  assert.equal(planIsDecomposed(null, BOT), false);
});

// Live check on a reconcile dispatch (routeReconcile -> liveIssueRefusal) -------------------------------------

const LIVE = { open: true, halted: false, approved: true, approvedBy: 'human', openPr: false, labels: ['spec:approved', 'kind:systems'], package: null, planDecomposed: false };
const rec = (issue) => route('repository_dispatch', {
  action: 'factory.reconcile', sender: bot,
  client_payload: { subject: { type: 'issue', number: 12 }, wake: 'cpp-implementer', hop: 1, round: 0 },
}, { env, issue });

test('route: a reconcile dispatch for a decomposed parent wakes no one, and the reason names the decomposition', () => {
  const byLabel = rec({ ...LIVE, labels: [...LIVE.labels, 'factory:decomposed'] });
  assert.deepEqual(byLabel.wake, []);
  assert.match(byLabel.ignore, /decomposed parent/);
  const byPlan = rec({ ...LIVE, planDecomposed: true });
  assert.deepEqual(byPlan.wake, []);
  assert.match(byPlan.ignore, /decomposed parent/);
});

test('route: a reconcile dispatch for a child with an open blocker wakes no one, and names the blocker', () => {
  const d = rec({ ...LIVE, package: CHILD, blockers: { open: [20] } });
  assert.deepEqual(d.wake, []);
  assert.match(d.ignore, /blocked by #20 \(open\)/);
});

test('route: a reconcile dispatch for a child whose blockers cannot be read wakes no one (fails closed)', () => {
  const failed = rec({ ...LIVE, package: CHILD, blockers: { error: 'HTTP 503' } });
  assert.deepEqual(failed.wake, []);
  assert.match(failed.ignore, /could not be read \(HTTP 503\)/);
  const unread = rec({ ...LIVE, package: CHILD });
  assert.deepEqual(unread.wake, []);
  assert.match(unread.ignore, /blockers not read/);
});

test('route: a reconcile dispatch for a child whose blockers are all closed still wakes the implementer', () => {
  const d = rec({ ...LIVE, package: CHILD, blockers: { open: [] } });
  assert.equal(d.wake.length, 1);
  assert.equal(d.wake[0].agent, 'cpp-implementer');
});

test('route: a reconcile dispatch for an eligible issue still wakes the implementer', () => {
  const d = rec(LIVE);
  assert.equal(d.wake.length, 1);
  assert.equal(d.wake[0].agent, 'cpp-implementer');
  assert.equal(d.wake[0].hop, 1);
});
