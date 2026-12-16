import { test } from 'node:test';
import assert from 'node:assert/strict';
import { planEffects, pushPlan } from '../factory/lib/effects.mjs';
import { lineReport } from '../factory/lib/github.mjs';
import { lineBranch, prMarker, reportMarker, reportTitle } from '../factory/lib/line-review.mjs';

const DATE = '2026-12-14';
const RUN = 'r9:1:code-reviewer:1';
const CITABLE = [RUN, '#101', '#102', '#103', '#104'];

const candidate = (class_key) => ({ class_key, signal: 'repeated', rule: 'x', prs: [101, 102, 103], citations: ['#101', '#102', '#103'] });
const review = (candidates = [candidate('nit/nit-a')]) => ({
  date: DATE,
  enough: true,
  candidates,
  watching: [],
  cooling: [],
  citable: CITABLE,
  report_markdown: `# Line review: week ending ${DATE}\n\nCandidates: nit-a.\n\n${reportMarker(DATE)}`,
});
const proposal = (over = {}) => ({
  class_key: 'nit/nit-a',
  kind: 'prompt',
  summary: 'Tighten the code-reviewer lens for nit-a.',
  files: ['plugins/skid-factory/agents/code-reviewer.md'],
  evidence: ['#101', '#102'],
  ...over,
});
const ready = (proposals = [proposal()]) => ({ status: 'ready', branch: lineBranch(DATE), title: 'Tighten code-reviewer on nit-a', body_markdown: 'Notes from the model.', proposals });
const none = () => ({ status: 'none', branch: '', title: '', body_markdown: 'No proposal could be made.', proposals: [] });
const ctxFor = (lineReviewValue, extra = {}) => ({
  hop: 1,
  subject: { type: 'line-review', date: DATE },
  lineReview: lineReviewValue,
  defaultBranch: 'main',
  pushed: true,
  changedLines: 40,
  ...extra,
});

const reports = (fx) => fx.filter((e) => e.op === 'lineReport');
const prs = (fx) => fx.filter((e) => e.op === 'createPr');

test('line-reviewer: a ready proposal opens one pull request on the date branch and reports', () => {
  const fx = planEffects('line-reviewer', ready(), ctxFor(review()));
  assert.equal(reports(fx).length, 1);
  assert.equal(reports(fx)[0].title, reportTitle(DATE));
  assert.equal(reports(fx)[0].date, DATE);
  const [pr] = prs(fx);
  assert.ok(pr, 'a pull request is planned');
  assert.equal(pr.head, lineBranch(DATE));
  assert.equal(pr.base, 'main');
  assert.equal(pr.title, 'Line review: Tighten code-reviewer on nit-a');
  assert.ok(pr.body.includes(prMarker(['nit/nit-a'])), 'the cooldown marker names the class');
  assert.match(pr.body, /Evidence: `#101`, `#102`/);
  assert.match(pr.body, /review and merge/);
});

test('line-reviewer: the report keeps its marker last and names the decision', () => {
  const [report] = reports(planEffects('line-reviewer', ready(), ctxFor(review())));
  assert.match(report.body, /Proposals in pull request factory\/line-review-2026-12-14/);
  assert.match(report.body, /Line reviewer notes/);
  assert.ok(report.body.trimEnd().endsWith(reportMarker(DATE)), 'the marker ends the report');
});

test('line-reviewer: none reports only, with no pull request and no push', () => {
  const fx = planEffects('line-reviewer', none(), ctxFor(review([])));
  assert.equal(reports(fx).length, 1);
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /No pull request this week/);
});

test('line-reviewer: a missing evidence file refuses rather than reporting blind', () => {
  assert.throws(() => planEffects('line-reviewer', ready(), ctxFor(undefined)), /no evidence file/);
});

test('line-reviewer: a blocked run reports the block and opens nothing', () => {
  const fx = planEffects('line-reviewer', { status: 'blocked', branch: '', title: '', body_markdown: 'the model timed out', proposals: [] }, ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /did not finish: the model timed out/);
});

test('line-reviewer: a citation that names no evidence drops the proposal', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ evidence: ['#999', 'r0:1:cpp-implementer:1'] })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /no citation names evidence we have/);
});

test('line-reviewer: a proposal with no citation at all is dropped (uncited)', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ evidence: [] })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
});

test('line-reviewer: a route proposal is report-only, even with files', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ kind: 'route', files: ['factory/lib/routes.mjs'] })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /route change: report only/);
});

test('line-reviewer: a proposal with no files is report-only', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ files: [] })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /no files to change/);
});

test('line-reviewer: a proposal that touches a refused file is report-only', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ files: ['factory/lib/policy.mjs'] })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /refused files: factory\/lib\/policy\.mjs/);
});

test('line-reviewer: a proposal naming a class that is not a candidate is dropped', () => {
  const fx = planEffects('line-reviewer', ready([proposal({ class_key: 'nit/invented' })]), ctxFor(review()));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /no candidate nit\/invented/);
});

test('line-reviewer: more than three proposals keeps three and reports the rest', () => {
  const keys = ['nit/a', 'nit/b', 'nit/c', 'nit/d'];
  const cands = keys.map(candidate);
  const props = keys.map((k) => proposal({ class_key: k, summary: `Fix ${k}` }));
  const fx = planEffects('line-reviewer', ready(props), ctxFor(review(cands)));
  const [pr] = prs(fx);
  assert.ok(pr.body.includes(prMarker(['nit/a', 'nit/b', 'nit/c'])));
  assert.ok(!pr.body.includes('nit/d'));
  assert.match(reports(fx)[0].body, /`nit\/d`: over 3 proposals: report only/);
});

test('line-reviewer: a branch over 200 changed lines opens no pull request', () => {
  const fx = planEffects('line-reviewer', ready(), ctxFor(review(), { changedLines: 250 }));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /over 200 changed lines \(250\)/);
});

test('line-reviewer: an unreadable change size fails closed (no pull request)', () => {
  const fx = planEffects('line-reviewer', ready(), ctxFor(review(), { changedLines: undefined }));
  assert.equal(prs(fx).length, 0);
  assert.match(reports(fx)[0].body, /over 200 changed lines \(unknown\)/);
});

test('line-reviewer: ready with no new commits reports and does not open a pull request', () => {
  const fx = planEffects('line-reviewer', ready(), ctxFor(review(), { pushed: false }));
  assert.equal(prs(fx).length, 0);
  assert.equal(reports(fx).length, 1);
  assert.ok(fx.some((e) => e.op === 'note' && /no new commits/.test(e.message)));
});

test('line-reviewer: a branch other than the date branch is refused', () => {
  assert.throws(() => planEffects('line-reviewer', { ...ready(), branch: 'factory/other' }, ctxFor(review())), /is not factory\/line-review-2026-12-14/);
});

test('pushPlan: the date branch of a ready line-review run is pushed; nothing else is', () => {
  const subject = { type: 'line-review', date: DATE };
  assert.deepEqual(pushPlan('line-reviewer', ready(), subject), { local: lineBranch(DATE), remote: lineBranch(DATE), newPrInto: null });
  assert.equal(pushPlan('line-reviewer', none(), subject), null);
  assert.equal(pushPlan('line-reviewer', { ...ready(), branch: 'factory/main-fix' }, subject), null);
});

// The executor's lineReport op: one open report issue at a time, idempotent per window.
const fakeGh = (open = []) => {
  const calls = [];
  return {
    calls,
    async req(method, path, body) {
      calls.push({ method, path, body });
      if (method === 'GET') return open;
      if (method === 'POST' && path === '/repos/{repo}/issues') return { number: 99, title: body.title, body: body.body };
      return {};
    },
  };
};
const reportIssue = (number, title, body = 'x') => ({ number, title, body, labels: [{ name: 'factory:line-review' }] });
const writes = (gh) => gh.calls.filter((c) => c.method !== 'GET');

test('lineReport: files a new report when none is open, labelled factory:line-review', async () => {
  const gh = fakeGh([]);
  const e = { op: 'lineReport', date: DATE, title: reportTitle(DATE), body: 'body' };
  const result = await lineReport(gh, e);
  assert.equal(result.number, 99);
  assert.deepEqual(writes(gh), [{ method: 'POST', path: '/repos/{repo}/issues', body: { title: reportTitle(DATE), body: 'body', labels: ['factory:line-review'] } }]);
});

test('lineReport: an open report for the same window is updated in place, and an unchanged one is skipped', async () => {
  const same = reportIssue(5, reportTitle(DATE), 'old');
  const gh = fakeGh([same]);
  await lineReport(gh, { op: 'lineReport', date: DATE, title: reportTitle(DATE), body: 'new' });
  assert.deepEqual(writes(gh), [{ method: 'PATCH', path: '/repos/{repo}/issues/5', body: { body: 'new' } }]);

  const gh2 = fakeGh([reportIssue(5, reportTitle(DATE), 'same')]);
  const e2 = { op: 'lineReport', date: DATE, title: reportTitle(DATE), body: 'same' };
  await lineReport(gh2, e2);
  assert.equal(writes(gh2).length, 0, 'a replay writes nothing');
  assert.equal(e2.skipped, 'unchanged');
});

test('lineReport: a new window closes each earlier open report with a link to the new one', async () => {
  const gh = fakeGh([reportIssue(4, 'Line review: week ending 2026-12-07')]);
  await lineReport(gh, { op: 'lineReport', date: DATE, title: reportTitle(DATE), body: 'b' });
  const w = writes(gh);
  assert.deepEqual(w[1], { method: 'POST', path: '/repos/{repo}/issues/4/comments', body: { body: 'Superseded by #99.' } });
  assert.deepEqual(w[2], { method: 'PATCH', path: '/repos/{repo}/issues/4', body: { state: 'closed', state_reason: 'completed' } });
  assert.equal(w.length, 3);
});

test('lineReport: pull requests and unlabelled issues are never closed', async () => {
  const pr = { number: 7, title: 'Line review: x', body: '', labels: [{ name: 'factory:line-review' }], pull_request: {} };
  const gh = fakeGh([pr]);
  await lineReport(gh, { op: 'lineReport', date: DATE, title: reportTitle(DATE), body: 'b' });
  assert.equal(writes(gh).filter((c) => c.path.includes('/issues/7')).length, 0);
});

test('lineReport: a title that is not the window title is refused', async () => {
  await assert.rejects(lineReport(fakeGh([]), { op: 'lineReport', date: DATE, title: 'Something else', body: 'b' }), /not the report title/);
});
