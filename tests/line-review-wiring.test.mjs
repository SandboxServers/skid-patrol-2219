// The weekly line review's wiring (#73): routing, the reviewer's effects, the report and its publish.
// The detection core is in line-review.test.mjs. These tests use fixtures and a fake GitHub client only.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { isLineReviewEvent, routeLineReview } from '../factory/lib/routes.mjs';
import { planEffects } from '../factory/lib/effects.mjs';
import { detect, prMarker, reportMarker, LINE_REVIEW_CRON } from '../factory/lib/line-review.mjs';
import { evidenceOf, renderReport, weekOf, REPORT_TITLE, publishReport, reportNumber } from '../factory/lib/line-review-facts.mjs';

const NOW = Date.parse('2026-12-14T10:00:00Z');
const WEEK = '2026-12-14';
const at = (daysAgo) => new Date(NOW - daysAgo * 86400000).toISOString();
const run = (pr, i) => ({ key: `${pr}-run${i}`, agent: 'code-reviewer', hop: 1, at: at(1), cost: 1, stage: 'review', completed: true });
// Five PRs of four runs each: enough telemetry (minPrs 5, minRuns 20).
const enoughPrs = () => [1, 2, 3, 4, 5].map((n) => ({ number: n, runs: [1, 2, 3, 4].map((i) => run(n, i)) }));
// One nit class in three distinct PRs: a candidate with citations.
const repeatedNit = () => [{ key: 'abc123', rule: 'naming', path: 'a.mjs', refs: [1, 2, 3].map((pr) => ({ pr, key: `${pr}-run1`, at: at(1) })) }];

// ---------------------------------------------------------------- routing

test('SkidPatrol.Factory.LineReview.Trigger: the weekly cron and the manual input start a line review, nothing else', () => {
  assert.equal(LINE_REVIEW_CRON, '0 10 * * 1');
  assert.equal(isLineReviewEvent('schedule', { schedule: '0 10 * * 1' }), true);
  assert.equal(isLineReviewEvent('schedule', { schedule: '0 9 * * 1' }), false, 'the nit sweep is not a line review');
  assert.equal(isLineReviewEvent('workflow_dispatch', { inputs: { line_review: true } }), true);
  assert.equal(isLineReviewEvent('workflow_dispatch', { inputs: { line_review: 'true' } }), true);
  assert.equal(isLineReviewEvent('workflow_dispatch', { inputs: { line_review: false } }), false);
  assert.equal(isLineReviewEvent('workflow_dispatch', { inputs: { agent: 'x' } }), false);
  assert.equal(isLineReviewEvent('issues', { inputs: { line_review: true } }), false);
});

test('SkidPatrol.Factory.LineReview.RouteIgnoresWithoutFacts: no week, or too little telemetry, wakes nobody and says why', () => {
  assert.deepEqual(routeLineReview({}).wake, []);
  assert.match(routeLineReview({}).ignore, /no line-review facts/);
  const thin = routeLineReview({ lineReview: { week: WEEK, now: NOW, prs: [], nits: repeatedNit() } });
  assert.deepEqual(thin.wake, []);
  assert.match(thin.ignore, /not enough telemetry/);
});

test('SkidPatrol.Factory.LineReview.RouteIgnoresNoCandidate: enough telemetry with no class over its threshold wakes nobody', () => {
  const r = routeLineReview({ lineReview: { week: WEEK, now: NOW, prs: enoughPrs(), nits: [] } });
  assert.deepEqual(r.wake, []);
  assert.match(r.ignore, /no candidate passes the thresholds/);
});

test('SkidPatrol.Factory.LineReview.RouteWakesReviewer: a candidate wakes line-reviewer on the week, with the candidates as data', () => {
  const r = routeLineReview({ lineReview: { week: WEEK, now: NOW, prs: enoughPrs(), nits: repeatedNit(), pulls: [] } });
  assert.equal(r.wake.length, 1);
  const [w] = r.wake;
  assert.equal(w.agent, 'line-reviewer');
  assert.equal(w.lane, 'hosted');
  assert.deepEqual(w.subject, { type: 'line-review', week: WEEK });
  assert.ok(w.data.candidates.some((c) => c.class_key === 'nit/abc123'));
  assert.ok(Array.isArray(w.data.watching));
  assert.equal(w.data.sample.prs, 5);
});

test('SkidPatrol.Factory.LineReview.RouteCooldown: a class named in a line-review PR in the last 14 days is not woken again', () => {
  const pulls = [{ created_at: at(2), body: prMarker(['nit/abc123']) }];
  const r = routeLineReview({ lineReview: { week: WEEK, now: NOW, prs: enoughPrs(), nits: repeatedNit(), pulls } });
  assert.deepEqual(r.wake, []);
  assert.match(r.ignore, /every candidate is in cooldown/);
});

// ---------------------------------------------------------------- the reviewer's effects

const proposal = (over = {}) => ({
  class_key: 'nit/abc123', kind: 'prompt', summary: 'Tighten the naming prompt.',
  files: ['plugins/skid-factory/agents/code-reviewer.md'], evidence: ['1-run1'], ...over,
});
const readyOut = (proposals = [proposal()]) => ({ status: 'ready', branch: `factory/line-review-${WEEK}`, title: 'Line review: tighten naming', body_markdown: 'Why this change.', proposals });
const ctxFor = (over = {}) => ({
  hop: 1, subject: { type: 'line-review', week: WEEK }, lineReport: 7, pushed: true, changedLines: 12, defaultBranch: 'main',
  data: { candidates: [{ class_key: 'nit/abc123', citations: ['1-run1', '2-run1', '3-run1'] }], watching: [] },
  ...over,
});
const notes = (fx) => fx.filter((e) => e.op === 'note').map((e) => e.message).join('\n');

test('SkidPatrol.Factory.LineReview.EffectsBlocked: a blocked reviewer opens nothing and says why', () => {
  const fx = planEffects('line-reviewer', { status: 'blocked', body_markdown: 'cannot read the telemetry' }, ctxFor());
  assert.match(notes(fx), /line-reviewer blocked: cannot read the telemetry/);
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
});

test('SkidPatrol.Factory.LineReview.EffectsNoCandidates: a wake without candidates is refused', () => {
  assert.throws(() => planEffects('line-reviewer', readyOut(), ctxFor({ data: {} })), /no candidates/);
});

test('SkidPatrol.Factory.LineReview.EffectsNoReport: no published report means no pull request (fails closed)', () => {
  assert.throws(() => planEffects('line-reviewer', readyOut(), ctxFor({ lineReport: null })), /not published yet/);
});

test('SkidPatrol.Factory.LineReview.EffectsNoChange: status none says the report stands alone', () => {
  const fx = planEffects('line-reviewer', { status: 'none', body_markdown: 'nothing to change' }, ctxFor());
  assert.match(notes(fx), /no change proposed this week/);
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
});

test('SkidPatrol.Factory.LineReview.EffectsNotPushed: a change that failed its checks opens nothing', () => {
  const fx = planEffects('line-reviewer', readyOut(), ctxFor({ pushed: false }));
  assert.match(notes(fx), /was not pushed/);
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
});

test('SkidPatrol.Factory.LineReview.EffectsOpensPullRequest: a cited prompt proposal opens the PR, linked to the report and marked for the cooldown', () => {
  const fx = planEffects('line-reviewer', readyOut(), ctxFor());
  const pr = fx.find((e) => e.op === 'createPr');
  assert.ok(pr, 'a createPr effect');
  assert.equal(pr.head, `factory/line-review-${WEEK}`);
  assert.equal(pr.base, 'main');
  assert.equal(pr.title, 'Line review: tighten naming');
  assert.match(pr.body, /Report: #7\./);
  assert.ok(pr.body.includes(prMarker(['nit/abc123'])), 'the PR carries its class marker');
});

test('SkidPatrol.Factory.LineReview.EffectsCitations: a proposal citing no known key is dropped', () => {
  const fx = planEffects('line-reviewer', readyOut([proposal({ evidence: ['made-up-run'] })]), ctxFor());
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
  assert.match(notes(fx), /no proposal was allowed/);
});

test('SkidPatrol.Factory.LineReview.EffectsFiles: a proposal outside the allowed files is dropped', () => {
  const fx = planEffects('line-reviewer', readyOut([proposal({ files: ['factory/lib/effects.mjs'] })]), ctxFor());
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
  assert.match(notes(fx), /no proposal was allowed/);
});

test('SkidPatrol.Factory.LineReview.EffectsKinds: route and model proposals stay in the report', () => {
  const fx = planEffects('line-reviewer', readyOut([proposal({ kind: 'route', files: [] }), proposal({ kind: 'model', files: [] })]), ctxFor());
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
  assert.match(notes(fx), /no proposal was allowed/);
});

test('SkidPatrol.Factory.LineReview.EffectsTooLarge: a change over the line limit opens nothing', () => {
  const fx = planEffects('line-reviewer', readyOut(), ctxFor({ changedLines: 201 }));
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
  assert.match(notes(fx), /larger than 200 lines/);
});

test('SkidPatrol.Factory.LineReview.EffectsMaxProposals: more than three proposals keeps three and says so in the PR', () => {
  const many = [1, 2, 3, 4].map((i) => proposal({ class_key: `nit/k${i}`, summary: `Change ${i}.` }));
  const ctx = ctxFor({ data: { candidates: [{ class_key: 'nit/k1', citations: ['1-run1'] }, { class_key: 'nit/k2', citations: ['2-run1'] }, { class_key: 'nit/k3', citations: ['3-run1'] }, { class_key: 'nit/k4', citations: ['1-run1'] }], watching: [] } });
  const pr = planEffects('line-reviewer', readyOut(many), ctx).find((e) => e.op === 'createPr');
  assert.ok(pr, 'a createPr effect');
  assert.match(pr.body, /1 more proposal\(s\) were over the limit of three/);
  assert.ok(pr.body.includes(prMarker(['nit/k1', 'nit/k2', 'nit/k3'])));
});

test('SkidPatrol.Factory.LineReview.EffectsBranch: a branch outside factory/line-review-<week> cannot be pushed', () => {
  const out = { ...readyOut(), branch: 'factory/issue-1' };
  assert.throws(() => planEffects('line-reviewer', out, ctxFor()), /cannot be pushed/);
});

// ---------------------------------------------------------------- the report and its publish

test('SkidPatrol.Factory.LineReview.Report: the week is the UTC date and the report is titled and marked for it', () => {
  assert.equal(weekOf(NOW), WEEK);
  assert.equal(REPORT_TITLE(WEEK), `Line review: week of ${WEEK}`);
  const detected = detect({ prs: [], nits: [], now: NOW });
  const md = renderReport({ week: WEEK, detected, decision: { wake: [], ignore: 'not enough telemetry' } });
  assert.ok(md.includes(reportMarker(WEEK)));
  assert.match(md, /# Line review: week of 2026-12-14/);
  assert.match(md, /Window: the last 7 days/);
});

test('SkidPatrol.Factory.LineReview.Evidence: a PR counts its fix rounds in order and records what halted it', () => {
  const items = [{
    number: 9, kind: 'pr', facts: { halted: true },
    ledger: { runs: [
      { key: '9-a', agent: 'code-reviewer', at: at(3), cost: 2, outcome: 'completed' },
      { key: '9-b', agent: 'cpp-implementer', at: at(2), cost: 3, outcome: 'completed' },
    ] },
  }];
  const { prs: [pr] } = evidenceOf(items, []);
  assert.equal(pr.number, 9);
  assert.equal(pr.runs.length, 2);
  assert.deepEqual(pr.runs.map((r) => r.key), ['9-a', '9-b']);
  assert.equal(pr.runs[1].cost, 3);
  assert.equal(pr.halted, true);
  assert.equal(pr.haltedAt, 'cpp-implementer');
});

test('SkidPatrol.Factory.LineReview.PublishCreates: with no report for the week, a new one is created and returned', async () => {
  const calls = [];
  const gh = {
    paged: async () => [],
    req: async (method, path, body) => { calls.push({ method, path, body }); return { number: 41 }; },
  };
  const n = await publishReport(gh, { week: WEEK, body: 'report body' });
  assert.equal(n, 41);
  assert.equal(calls.length, 1);
  assert.equal(calls[0].method, 'POST');
  assert.equal(calls[0].body.title, REPORT_TITLE(WEEK));
  assert.deepEqual(calls[0].body.labels, ['factory:line-review']);
});

test('SkidPatrol.Factory.LineReview.PublishUpserts: the same week\'s open report is updated in place, not duplicated', async () => {
  const calls = [];
  const open = [{ number: 33, body: `${reportMarker(WEEK)}\nold` }];
  const gh = {
    paged: async () => open,
    req: async (method, path, body) => { calls.push({ method, path, body }); return { number: 99 }; },
  };
  assert.equal(await publishReport(gh, { week: WEEK, body: 'new body' }), 33);
  assert.deepEqual(calls.map((c) => [c.method, c.path]), [['PATCH', '/repos/{repo}/issues/33']]);
});

test('SkidPatrol.Factory.LineReview.PublishSupersedes: an older open report is commented on and closed when a new week\'s report is made', async () => {
  const calls = [];
  const old = [{ number: 20, body: `${reportMarker('2026-12-07')}\nlast week` }];
  const gh = {
    paged: async () => old,
    req: async (method, path, body) => { calls.push({ method, path, body }); return { number: 50 }; },
  };
  assert.equal(await publishReport(gh, { week: WEEK, body: 'new body' }), 50);
  assert.ok(calls.some((c) => c.method === 'POST' && c.path === '/repos/{repo}/issues/20/comments' && /Superseded by #50/.test(c.body.body)));
  assert.ok(calls.some((c) => c.method === 'PATCH' && c.path === '/repos/{repo}/issues/20' && c.body.state === 'closed'));
});

test('SkidPatrol.Factory.LineReview.ReportNumber: the reviewer links to this week\'s report, or null when there is none', async () => {
  const gh = { paged: async () => [{ number: 12, body: reportMarker(WEEK) }, { number: 13, body: reportMarker('2026-12-07') }] };
  assert.equal(await reportNumber(gh, WEEK), 12);
  assert.equal(await reportNumber({ paged: async () => [] }, WEEK), null);
});

// ---------------------------------------------------------------- the CLI registration

test('SkidPatrol.Factory.LineReview.Subcommand: the line-review subcommand is registered for the workflow', () => {
  const here = dirname(fileURLToPath(import.meta.url));
  const r = spawnSync(process.execPath, [join(here, '..', 'factory', 'cli.mjs'), '--commands'], { encoding: 'utf8' });
  assert.equal(r.status, 0);
  assert.ok(r.stdout.split('\n').includes('line-review'));
});
