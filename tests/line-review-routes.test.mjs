import { test } from 'node:test';
import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import { route, routeLineReview, LINE_REVIEW_CRON } from '../factory/lib/routes.mjs';
import { LABELS } from '../factory/lib/config.mjs';

const human = { login: 'rhea-dev', type: 'User' };
const issue = (n, labels = []) => ({ number: n, labels: labels.map((name) => ({ name })) });
const NOW = new Date('2026-12-14T10:00:00Z');
const quietDocs = { head: 'a'.repeat(40), watermarkText: 'b'.repeat(40) + '\n', reachable: true, watermarkSetAt: NOW, milestoneAtWatermark: 'M1', milestoneAtHead: 'M1', mergedPrs: [], openDocsPr: null, now: NOW };
const agents = (r) => r.wake.map((w) => w.agent);

test('the weekly line-review cron wakes only the line-reviewer, dated for the run', () => {
  assert.equal(LINE_REVIEW_CRON, '0 10 * * 1');
  const r = route('schedule', { schedule: LINE_REVIEW_CRON }, { now: NOW, docs: quietDocs, nits: { open: [] } });
  assert.deepEqual(agents(r), ['line-reviewer']);
  assert.equal(r.wake[0].subject.type, 'line-review');
  assert.equal(r.wake[0].subject.date, '2026-12-14');
  assert.equal(r.wake[0].lane, 'hosted');
});

test('the sweep cron still runs the sweeps, not the line review', () => {
  const r = route('schedule', { schedule: '0 9 * * 1' }, { now: NOW, docs: quietDocs, nits: { open: [] } });
  assert.ok(!agents(r).includes('line-reviewer'));
});

test('a hand-started run with inputs.line_review=true wakes the line-reviewer only', () => {
  const r = route('workflow_dispatch', { inputs: { line_review: 'true' } }, { now: NOW, docs: quietDocs, nits: { open: [] } });
  assert.deepEqual(agents(r), ['line-reviewer']);
});

test('a hand-started run without line_review keeps the sweep behaviour', () => {
  const r = route('workflow_dispatch', { inputs: { line_review: '' } }, { now: NOW, docs: quietDocs, nits: { open: [] } });
  assert.ok(!agents(r).includes('line-reviewer'));
});

test('routeLineReview defaults the date to today when no clock is given', () => {
  const r = routeLineReview({});
  assert.equal(r.wake[0].agent, 'line-reviewer');
  assert.equal(r.wake[0].subject.date, new Date().toISOString().slice(0, 10));
});

test('the line-review report issue is never triaged or spec-written', () => {
  const r = route('issues', { action: 'opened', sender: human, issue: issue(40, [LABELS.lineReview]) }, {});
  assert.deepEqual(r.wake, []);
  assert.match(r.ignore, /line-review report is not triaged/);

  const labelled = route('issues', { action: 'labeled', sender: human, label: { name: LABELS.needsSpec }, issue: issue(40, [LABELS.lineReview, LABELS.needsSpec]) }, {});
  assert.deepEqual(labelled.wake, []);
});

test('an ordinary issue is still triaged', () => {
  const r = route('issues', { action: 'opened', sender: human, issue: issue(41, []) }, {});
  assert.deepEqual(agents(r), ['triage']);
});

test('the route job passes the fired cron in env, so the line review is picked by its schedule', () => {
  const yml = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
  assert.match(yml, /FACTORY_SCHEDULE: \$\{\{ github\.event\.schedule \}\}/);
  const uses = yml.split('\n').filter((l) => l.includes('github.event.schedule'));
  assert.deepEqual(uses.map((l) => l.trim().split(':')[0]), ['FACTORY_SCHEDULE']);
});
