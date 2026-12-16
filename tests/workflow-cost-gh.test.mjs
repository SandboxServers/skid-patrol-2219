// The GitHub read path of the Workflow cost (#179, WP1), with a fake gh: the runs list capped at 1000 and split,
// the merge-only wake count, a read that fails (the card records it and does not throw), and the merged-PR measurement.
import test from 'node:test';
import assert from 'node:assert/strict';
import { listRuns, mergeWakes, workflowCostFor, measureMerged, RUN_LIST_CAP } from '../factory/lib/workflow-cost-gh.mjs';
import { finalizeCard } from '../factory/lib/scorecard-gh.mjs';

const BOT = 'skid-factory[bot]';
process.env.FACTORY_BOT_LOGIN = BOT;

const iso = (ms) => new Date(ms).toISOString().replace(/\.\d{3}Z$/, 'Z');
const job = (name, { conclusion = 'success', minutes = 2 } = {}) => ({
  name, conclusion, labels: ['ubuntu-latest'],
  created_at: '2026-12-16T10:00:00Z', started_at: '2026-12-16T10:01:00Z',
  completed_at: conclusion === 'skipped' ? '2026-12-16T10:01:00Z' : iso(Date.parse('2026-12-16T10:01:00Z') + minutes * 60000),
});

/** An Actions API that answers the runs list the way GitHub does: newest first, at most `cap` runs per query, paged. */
function apiGh({ runs = [], jobs = {}, commits = {}, cap = RUN_LIST_CAP, issues = {}, pulls = {} } = {}) {
  const calls = [];
  const gh = {
    calls,
    async paged() { return []; },
    async req(method, path) {
      calls.push(path);
      let m;
      if ((m = /\/actions\/runs\?created=([^&]+)&per_page=(\d+)&page=(\d+)/.exec(path))) {
        const [a, b] = decodeURIComponent(m[1]).split('..').map((s) => Date.parse(s));
        const hit = runs.filter((r) => { const t = Date.parse(r.created_at); return t >= a && t <= b; })
          .sort((x, y) => Date.parse(y.created_at) - Date.parse(x.created_at)).slice(0, cap);
        const per = Number(m[2]);
        const page = Number(m[3]);
        return { total_count: hit.length, workflow_runs: hit.slice((page - 1) * per, page * per) };
      }
      if ((m = /\/actions\/runs\/(\d+)\/jobs/.exec(path))) return { total_count: (jobs[m[1]] ?? []).length, jobs: jobs[m[1]] ?? [] };
      if ((m = /\/commits\/([0-9a-f]+)$/.exec(path))) { if (commits[m[1]] === 'boom') throw new Error('502'); return { parents: commits[m[1]] ?? [] }; }
      if ((m = /\/issues\/(\d+)$/.exec(path))) return issues[m[1]] ?? { created_at: '2026-12-16T09:00:00Z', title: 'Thing' };
      if ((m = /\/pulls\/(\d+)$/.exec(path))) return pulls[m[1]] ?? { created_at: '2026-12-16T09:00:00Z', merged_at: '2026-12-16T12:00:00Z' };
      throw new Error(`req ${method} ${path}`);
    },
  };
  return gh;
}

test('the runs list is read by the day, and a day that hits the 1000 cap is split and read whole', async () => {
  const start = Date.parse('2026-12-16T00:00:00Z');
  // 1500 runs, 40 s apart: more than the cap in one day, so the day has to be split.
  const runs = Array.from({ length: 1500 }, (_, i) => ({ id: i + 1, created_at: iso(start + i * 40000) }));
  const gh = apiGh({ runs, cap: RUN_LIST_CAP });
  const got = await listRuns(gh, iso(start), iso(start + 864e5));
  assert.equal(got.length, 1500, 'every run is read, once');
  assert.equal(new Set(got.map((r) => r.id)).size, 1500);
  assert.ok(gh.calls.length > 2, 'the day was split, not read as one capped list');
});

test('a small window is one list query, and nothing is split', async () => {
  const start = Date.parse('2026-12-16T00:00:00Z');
  const runs = [1, 2, 3].map((i) => ({ id: i, created_at: iso(start + i * 60000) }));
  const gh = apiGh({ runs });
  const got = await listRuns(gh, iso(start), iso(start + 3600000));
  assert.equal(got.length, 3);
  assert.equal(gh.calls.length, 1);
});

test('merge-only wakes: a reviewer that ran on a merge-commit push counts; a skipped reviewer and a repeated sha do not', async () => {
  const merge = 'd'.repeat(40);
  const plain = 'e'.repeat(40);
  const gh = apiGh({ commits: { [merge]: ['1', '2'], [plain]: ['1'] } });
  const pairs = [
    { run: { id: 1, event: 'pull_request.synchronize', head_sha: merge }, jobs: [job('agent-hosted (code-reviewer, ubuntu-latest, sonnet)')] },
    { run: { id: 2, event: 'pull_request.synchronize', head_sha: merge }, jobs: [job('agent-hosted (test-engineer, ubuntu-latest, sonnet)')] },
    { run: { id: 3, event: 'pull_request.synchronize', head_sha: plain }, jobs: [job('agent-hosted (code-reviewer, ubuntu-latest, sonnet)')] },
    { run: { id: 4, event: 'pull_request.synchronize', head_sha: plain }, jobs: [job('agent-hosted (code-reviewer, ubuntu-latest, sonnet)', { conclusion: 'skipped' })] },
    { run: { id: 5, event: 'pull_request.opened', head_sha: merge }, jobs: [job('agent-hosted (code-reviewer, ubuntu-latest, sonnet)')] },
    { run: { id: 6, event: 'pull_request.synchronize', head_sha: merge }, jobs: [job('route')] },
  ];
  assert.equal(await mergeWakes(gh, pairs), 2, 'runs 1 and 2 woke reviewers on a merge commit');
  assert.equal(gh.calls.filter((p) => p.endsWith(merge)).length, 1, 'each commit is read once');
  assert.equal(gh.calls.filter((p) => p.endsWith(plain)).length, 1, 'a plain commit is read once, and only when a reviewer woke');
});

test('a commit that cannot be read is not counted as a merge commit', async () => {
  const sha = 'f'.repeat(40);
  const gh = apiGh({ commits: { [sha]: 'boom' } });
  const pairs = [{ run: { id: 1, event: 'pull_request.synchronize', head_sha: sha }, jobs: [job('agent-hosted (code-reviewer, ubuntu-latest)')] }];
  assert.equal(await mergeWakes(gh, pairs), 0, 'a failed read is not a merge commit');
});

test('workflowCostFor counts this PR only, and its wakes and computed time sit beside the counts', async () => {
  const runs = [
    { id: 1, name: 'Factory', event: 'issues', conclusion: 'success', head_sha: 'a'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:05:00Z', pull_requests: [{ number: 9 }] },
    { id: 2, name: 'Factory', event: 'issues', conclusion: 'success', head_sha: 'a'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:06:00Z', pull_requests: [{ number: 10 }] },
  ];
  const gh = apiGh({ runs, jobs: { 1: [job('route')] } });
  const now = '2026-12-16T13:00:00Z';
  const block = await workflowCostFor(gh, { number: 9, facts: { created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T12:00:00Z', head_ref: 'factory/issue-9', shas: [], head_sha: null, issue: null }, ledgerRuns: [], now });
  assert.equal(block.started, 1);
  assert.deepEqual(block.re_review, { new_push: 0, fix_round: 0, rerun: 0 });
  assert.equal(block.recovery_runs, 0);
  assert.equal(block.merge_only_wakes, 0);
  assert.equal(block.computed_at, now);
  assert.equal(block.minutes_wasted, 2, 'run 1 woke no agent: its route job is the whole of its cost');
});

test('a failed Actions read makes workflowCostFor throw, so the caller records the cause and does not fail', async () => {
  const gh = { async req() { throw new Error('502 Bad Gateway'); }, async paged() { return []; } };
  await assert.rejects(workflowCostFor(gh, { number: 9, facts: { created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T12:00:00Z' } }), /502/);
});

test('finalizeCard records an unread Workflow cost on the card and still publishes the roll-up', async () => {
  const comments = [{ id: 1, user: { login: BOT }, body: `<!-- skid-factory:scorecard ${JSON.stringify({ v: 1, runs: [], threads: [] })} -->` }];
  const patched = [];
  const gh = {
    async paged(path) { return /\/comments$/.test(path) ? comments.map((c) => ({ ...c })) : []; },
    async req(method, path, body) {
      let m;
      if (method === 'PATCH' && (m = /\/issues\/comments\/(\d+)$/.exec(path))) { patched.push(body.body); return {}; }
      if (/\/pulls\/9$/.test(path)) return { created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T12:00:00Z', changed_files: 1, additions: 1, deletions: 0 };
      if (/\/actions\/runs\?/.test(path)) throw new Error('502 Bad Gateway');
      throw new Error(`req ${method} ${path}`);
    },
  };
  const result = await finalizeCard(gh, { type: 'pr', number: 9 });
  assert.ok(result, 'the card was found and finalized');
  const last = patched.at(-1);
  assert.match(last, /could not be read \(502 Bad Gateway\)/);
});

test('measureMerged: each PR gets its own block, and a run no PR claims is Unattributed', async () => {
  const runs = [
    { id: 1, name: 'Factory', event: 'issues', conclusion: 'success', head_sha: 'a'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:05:00Z', pull_requests: [{ number: 9 }] },
    { id: 2, name: 'Factory', event: 'schedule', conclusion: 'success', head_sha: 'b'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:30:00Z', pull_requests: [] },
    { id: 3, name: 'Factory', event: 'issue_comment', conclusion: 'skipped', head_sha: 'c'.repeat(40), head_branch: 'main', created_at: '2026-12-16T10:31:00Z', pull_requests: [] },
  ];
  const gh = apiGh({ runs, jobs: { 1: [job('route')], 2: [job('watchdog', { minutes: 3 })], 3: [job('route', { conclusion: 'skipped' })] } });
  const facts = { created_at: '2026-12-16T10:00:00Z', merged_at: '2026-12-16T12:00:00Z', head_ref: 'factory/issue-9', shas: [], head_sha: null, issue: null };
  const { blocks, unattributed } = await measureMerged(gh, [{ number: 9, facts }], { now: '2026-12-16T13:00:00Z' });
  assert.equal(blocks.length, 1);
  assert.equal(blocks[0].workflow.started, 1);
  assert.equal(unattributed.runs, 2, 'the scheduled run and the skipped one belong to no PR');
  assert.deepEqual([...unattributed.causes].sort((x, y) => x.cause.localeCompare(y.cause)), [{ cause: 'Factory / issue_comment', runs: 1 }, { cause: 'Factory / schedule', runs: 1 }]);
  assert.equal(unattributed.minutes, null, 'minutes of an unclaimed run are not read, so they are null, not zero');
  assert.ok(!gh.calls.some((p) => /\/actions\/runs\/[23]\/jobs/.test(p)), 'no job list is read for an unclaimed run');
  assert.ok(gh.calls.some((p) => p.includes('/actions/runs/1/jobs')), 'the claimed run is read');
});
