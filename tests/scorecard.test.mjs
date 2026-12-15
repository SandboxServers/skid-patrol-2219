import { test } from 'node:test';
import assert from 'node:assert/strict';
import { runEntry, addRun, parseLedger, summarize, processFacts, render, SCORECARD_TAG } from '../factory/lib/scorecard.mjs';
import { recordRun, refreshCard, fetchFacts } from '../factory/lib/scorecard-gh.mjs';

import { factoryBotLogin } from '../factory/lib/config.mjs';
const BOT = factoryBotLogin();
const tel = (o = {}) => ({ agent: 'code-reviewer', model: 'sonnet', effort: 'high', hop: 1, run_id: '1', outcome: 'result', started_at: '2026-12-14T00:00:00Z', wall_ms: 1000, cost_usd: 1, ...o });

test('scorecard: runEntry defaults missing telemetry and keys by run, agent and hop', () => {
  const e = runEntry({ agent: 'triage' });
  assert.equal(e.key, 'local:triage:0');
  assert.equal(e.cost, 0);
  assert.equal(e.calls, 0);
  assert.equal(e.sha, null);
  assert.equal(runEntry(tel({ wall_ms: 12345 })).wall_s, 12.3);
});

test('scorecard: parseLedger tolerates corrupt or foreign JSON', () => {
  assert.deepEqual(parseLedger(`<!-- ${SCORECARD_TAG} {"runs": 5} -->`).runs, []);
  assert.deepEqual(parseLedger(`<!-- ${SCORECARD_TAG} {not json} -->`).runs, []);
  assert.deepEqual(parseLedger(undefined).runs, []);
});

test('scorecard: ledger is capped at 200 runs, keeping the newest', () => {
  let l = { v: 1, runs: [] };
  for (let i = 0; i < 205; i++) l = addRun(l, runEntry(tel({ run_id: String(i) })));
  assert.equal(l.runs.length, 200);
  assert.equal(l.runs.at(-1).key, '204:code-reviewer:1');
  assert.equal(l.runs[0].key, '5:code-reviewer:1');
});

test('scorecard: summarize counts non-result outcomes as failed and handles no input tokens', () => {
  const rs = [runEntry(tel()), runEntry(tel({ run_id: '2', outcome: 'stopped' }))];
  const s = summarize(rs);
  assert.equal(s.total.failed, 1);
  assert.equal(s.total.cache_hit, null);
  assert.equal(summarize([]).total.runs, 0);
});

test('scorecard: processFacts reports state, approval wait, human commits and fix runs', () => {
  const runs = [runEntry(tel({ agent: 'review-fixer' })), runEntry(tel({ agent: 'cpp-implementer', run_id: '2', event: 'review.changes' })), runEntry(tel({ run_id: '3' }))];
  const p = processFacts({ created_at: '2026-12-14T00:00:00Z', merged_at: '2026-12-14T03:00:00Z', approved_at: '2026-12-14T01:30:00Z', commits: [{ bot: true }, { bot: false }, { bot: false }], reviews: 1, files: 2, additions: 5, deletions: 1 }, runs);
  assert.equal(p.state, 'merged');
  assert.equal(p.open_h, 3);
  assert.equal(p.approval_wait_h, 1.5);
  assert.equal(p.commits, 3);
  assert.equal(p.human_commits, 2);
  assert.equal(p.fix_runs, 2);
  assert.equal(p.diff, '2 files, +5/-1');
  assert.equal(processFacts({ created_at: '2026-12-14T00:00:00Z', closed_at: '2026-12-14T01:00:00Z' }, []).state, 'closed');
  assert.equal(processFacts({ created_at: '2026-12-14T00:00:00Z' }, []).state, 'open');
});

test('scorecard: render omits empty sections and flags failed runs', () => {
  const ledger = addRun({ v: 1, runs: [] }, runEntry(tel({ outcome: 'stopped' })));
  const body = render({ ledger, facts: {}, subject: { type: 'issue', number: 1 } });
  assert.match(body, /1 run\(s\) stopped or failed/);
  assert.doesNotMatch(body, /Wait for approval/);
  assert.match(body, /\| code-reviewer \(sonnet\/high\) \| 1 \|/);
});

function fakeGh({ comments = [], pr, issue, events = [] }) {
  const calls = [];
  return {
    calls,
    async paged(path) {
      if (path.endsWith('/comments')) return comments;
      if (path.endsWith('/commits')) return [{ author: { login: BOT } }, { author: { login: 'steve' } }];
      if (path.endsWith('/reviews')) return [{ user: { login: BOT } }, { user: { login: 'steve' } }];
      if (path.endsWith('/events')) return events;
      throw new Error(path);
    },
    async req(method, path, body) {
      calls.push({ method, path, body });
      if (method === 'GET' && path.includes('/pulls/')) return pr;
      if (method === 'GET') return issue;
      return {};
    },
  };
}
const PR = { created_at: '2026-12-14T00:00:00Z', merged_at: null, closed_at: null, changed_files: 1, additions: 2, deletions: 3 };

test('scorecard: fetchFacts separates bot from human commits and counts only bot reviews', async () => {
  const f = await fetchFacts(fakeGh({ pr: PR }), { type: 'pr', number: 5 }, BOT);
  assert.deepEqual(f.commits.map((c) => c.bot), [true, false]);
  assert.equal(f.reviews, 1);
});

test('scorecard: fetchFacts finds when an issue was approved and survives an events failure', async () => {
  const issue = { created_at: '2026-12-14T00:00:00Z' };
  const ev = [{ event: 'labeled', label: { name: 'spec:approved' }, created_at: '2026-12-14T02:00:00Z' }];
  const { LABELS } = await import('../factory/lib/config.mjs');
  ev[0].label.name = LABELS.specApproved;
  assert.equal((await fetchFacts(fakeGh({ issue, events: ev }), { type: 'issue', number: 2 }, BOT)).approved_at, '2026-12-14T02:00:00Z');
  const gh = fakeGh({ issue });
  gh.paged = async () => { throw new Error('boom'); };
  assert.equal((await fetchFacts(gh, { type: 'issue', number: 2 }, BOT)).approved_at, null);
});

test('scorecard: recordRun creates one comment, then updates the bot\'s own and ignores impostors', async () => {
  const subject = { type: 'pr', number: 5 };
  const gh = fakeGh({ pr: PR });
  await recordRun(gh, subject, tel());
  const post = gh.calls.find((c) => c.method === 'POST');
  assert.ok(post, 'first run posts');
  assert.equal(parseLedger(post.body.body).runs.length, 1);

  const mine = { id: 77, user: { login: BOT }, body: post.body.body };
  const fake = { id: 99, user: { login: 'mallory' }, body: `<!-- ${SCORECARD_TAG} {"runs":[]} -->` };
  const gh2 = fakeGh({ pr: PR, comments: [fake, mine] });
  await recordRun(gh2, subject, tel({ run_id: '2' }));
  const patch = gh2.calls.find((c) => c.method === 'PATCH');
  assert.match(patch.path, /comments\/77$/);
  assert.equal(parseLedger(patch.body.body).runs.length, 2);
  assert.equal(gh2.calls.some((c) => c.method === 'POST'), false);

  await recordRun(gh2, subject, tel({ run_id: '2' }));
  const gh3 = fakeGh({ pr: PR, comments: [{ ...mine, body: patch.body.body }] });
  await recordRun(gh3, subject, tel({ run_id: '2' }));
  assert.equal(parseLedger(gh3.calls.find((c) => c.method === 'PATCH').body.body).runs.length, 2, 'redelivery not double counted');
});

test('scorecard: refreshCard does nothing without a card and picks up a merge with one', async () => {
  const subject = { type: 'pr', number: 5 };
  assert.equal(await refreshCard(fakeGh({ pr: PR }), subject), null);
  const body = render({ ledger: addRun({ v: 1, runs: [] }, runEntry(tel())), facts: {}, subject });
  const gh = fakeGh({ pr: { ...PR, merged_at: '2026-12-14T02:00:00Z' }, comments: [{ id: 3, user: { login: BOT }, body }] });
  const out = await refreshCard(gh, subject);
  assert.match(out, /\| State \| merged \|/);
  assert.equal(gh.calls.filter((c) => c.method === 'PATCH').length, 1);
});
