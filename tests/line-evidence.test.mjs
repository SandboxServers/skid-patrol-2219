import { test } from 'node:test';
import assert from 'node:assert/strict';
import { buildEvidence, citableKeys, prKey } from '../factory/lib/line-evidence.mjs';
import { detect, renderReport, reportTitle, lineBranch, THRESHOLDS } from '../factory/lib/line-review.mjs';

const NOW = Date.parse('2026-12-14T12:00:00Z');
const at = (day) => `2026-12-${String(day).padStart(2, '0')}T10:00:00Z`;

// A run in the shape scorecard.mjs runEntry() writes into the ledger.
const run = (pr, agent, hop, day, outcome = 'completed', event = 'pull_request.opened') => ({
  key: `9${pr}:1:${agent}:${hop}`, agent, hop, event, outcome, at: at(day), cost: 0.1,
});

test('evidence: completion, fix rounds, causes and halts come from the ledger fields', () => {
  const items = [{
    number: 7, kind: 'pr',
    ledger: { runs: [
      run(7, 'cpp-implementer', 1, 8),
      run(7, 'code-reviewer', 2, 9, 'blocked', 'pull_request_review.changes'),
      run(7, 'cpp-implementer', 3, 10, 'agent_failed', 'review.changes'),
    ] },
  }];
  const { prs } = buildEvidence(items);
  assert.equal(prs.length, 1);
  const [a, b, c] = prs[0].runs;
  assert.equal(a.completed, true);
  assert.equal(a.fixRound, false);
  assert.equal(a.cause, undefined);
  assert.equal(b.fixRound, true);
  assert.equal(b.completed, false);
  assert.equal(b.cause, 'blocked');
  assert.equal(c.cause, 'agent_failed');
  assert.equal(c.stage, 'cpp-implementer');
  assert.equal(prs[0].halted, true, 'the last run did not complete');
  assert.equal(prs[0].haltedAt, 'cpp-implementer');
});

test('evidence: issues are not PR evidence; a PR whose last run completed is not halted', () => {
  const items = [
    { number: 3, kind: 'issue', ledger: { runs: [run(3, 'triage', 1, 8)] } },
    { number: 8, kind: 'pr', ledger: { runs: [run(8, 'code-reviewer', 1, 8)] } },
  ];
  const { prs } = buildEvidence(items);
  assert.deepEqual(prs.map((p) => p.number), [8]);
  assert.equal(prs[0].halted, false);
  assert.equal(prs[0].haltedAt, undefined);
});

test('evidence: a nit ref cites the latest reviewer run of its PR and drops refs with none', () => {
  const items = [
    { number: 101, kind: 'pr', ledger: { runs: [run(101, 'code-reviewer', 1, 8), run(101, 'code-reviewer', 2, 9)] } },
    { number: 102, kind: 'pr', ledger: { runs: [run(102, 'cpp-implementer', 1, 9)] } },
  ];
  const nitItems = [{ key: 'n1', rule: 'style', path: 'Source/A.cpp', refs: [{ pr: 101, line: 4 }, { pr: 102, line: 9 }] }];
  const { nits } = buildEvidence(items, nitItems);
  assert.equal(nits.length, 1);
  assert.deepEqual(nits[0].refs, [{ pr: 101, key: '9101:1:code-reviewer:2', at: at(9) }]);
});

test('detect: the 3-PR nits fixture crosses the repeated threshold with citations', () => {
  // 5 PRs and 20 runs in the window: the nit's three PRs each raised it; two more PRs stay quiet.
  const items = [];
  for (const pr of [101, 102, 103, 104, 105]) {
    items.push({ number: pr, kind: 'pr', ledger: { runs: [1, 2, 3, 4].map((h) => run(pr, 'code-reviewer', h, 8 + h)) } });
  }
  const nitItems = [{ key: 'nit-a', rule: 'naming', path: 'Source/X.cpp', refs: [
    { pr: 101, line: 1 }, { pr: 102, line: 2 }, { pr: 103, line: 3 },
  ] }];
  const evidence = buildEvidence(items, nitItems);
  const result = detect({ ...evidence, now: NOW });
  assert.equal(result.enough, true);
  const repeated = result.candidates.find((c) => c.class_key === 'nit/nit-a');
  assert.ok(repeated, 'the nit is a candidate');
  assert.equal(repeated.signal, 'repeated');
  assert.deepEqual(repeated.prs.sort(), [101, 102, 103]);
  assert.equal(repeated.citations.length, 3);
  for (const k of repeated.citations) assert.ok(citableKeys(evidence).has(k), `${k} is citable`);
});

test('detect: a 2-PR nit is only watched, and too little data proposes nothing', () => {
  const items = [];
  for (const pr of [101, 102, 103, 104, 105]) items.push({ number: pr, kind: 'pr', ledger: { runs: [1, 2, 3, 4].map((h) => run(pr, 'code-reviewer', h, 8 + h)) } });
  const nitItems = [{ key: 'nit-b', rule: 'r', path: 'p', refs: [{ pr: 101, line: 1 }, { pr: 102, line: 1 }] }];
  const watched = detect({ ...buildEvidence(items, nitItems), now: NOW });
  assert.equal(watched.candidates.length, 0);
  assert.deepEqual(watched.watching.map((w) => w.class_key), ['nit/nit-b']);

  const thin = detect({ ...buildEvidence(items.slice(0, 2)), now: NOW });
  assert.equal(thin.enough, false);
  assert.deepEqual(thin.candidates, []);
});

test('citableKeys: run keys and #<pr> for every pull request in the evidence', () => {
  const keys = citableKeys({ prs: [{ number: 5, runs: [{ key: '1:1:code-reviewer:1' }] }], nits: [] });
  assert.ok(keys.has(prKey(5)));
  assert.ok(keys.has('1:1:code-reviewer:1'));
  assert.equal(keys.size, 2);
});

test('report: names the window, the candidates and carries the marker; too little data says so', () => {
  const body = renderReport({
    enough: true, sample: { prs: 5, runs: 20, days: THRESHOLDS.windowDays },
    candidates: [{ class_key: 'nit/x', signal: 'repeated', prs: [1, 2, 3], citations: ['1:1:code-reviewer:1'] }],
    watching: [],
  }, { date: '2026-12-14' });
  assert.ok(body.startsWith(`# ${reportTitle('2026-12-14')}`));
  assert.match(body, /`nit\/x` \(repeated\) in #1, #2, #3\. Evidence: `1:1:code-reviewer:1`\./);
  assert.match(body, /<!-- skid-factory:line-review \{"week":"2026-12-14"\} -->$/);

  const thin = renderReport({ enough: false, sample: { prs: 1, runs: 2, days: 7 }, candidates: [], watching: [] }, { date: '2026-12-14' });
  assert.match(thin, /Too little data/);
  assert.equal(lineBranch('2026-12-14'), 'factory/line-review-2026-12-14');
});
