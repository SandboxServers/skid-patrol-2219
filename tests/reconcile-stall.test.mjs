// Reconcile: stalled items (check 8), approved issues with no area: label (check 9), and the reader's progress
// lookup within PROGRESS_LOOKUP_CAP. Hand-built snapshots and a fake GitHub client; no fixture files.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { reconcile, signature, PROGRESS_LOOKUP_CAP } from '../factory/lib/reconcile.mjs';
import { readSnapshot } from '../factory/lib/reconcile-gh.mjs';
import { CI_WORKFLOW_NAME, LABELS } from '../factory/lib/config.mjs';
import { SCORECARD_TAG } from '../factory/lib/scorecard.mjs';

const H = 60 * 60 * 1000;
const NOW = Date.parse('2026-06-01T12:00:00Z');
const ago = (hours) => new Date(NOW - hours * H).toISOString();
const NO_PROGRESS = { commitAt: null, resolvedAt: [], lastRun: null };
const REPO = 'o/r';
const ENV = { FACTORY_BOT_LOGIN: 'skid-factory[bot]' };
const HUMAN = { login: 'rhea-dev', type: 'User' };
const BOT = { login: 'skid-factory[bot]', type: 'Bot' };
const NO_ROOT = '/nonexistent-reconcile-root';
const CLOSED = '/repos/{repo}/pulls?state=closed&sort=updated&direction=desc&per_page=30';

/** An open human pull request, created `createdHours` ago, with no progress read unless given. */
function pr(n, over = {}) {
  return {
    number: n, state: 'open', merged: false, mergedAt: null, draft: false, fork: false, bot: false, member: true,
    labels: [], linked: null, agent: null, autofix: false, factoryBranch: false,
    headRef: `feature-${n}`, headSha: `sha${n}`, headAt: ago(1), createdAt: ago(10), closedAt: null,
    texts: [], comments: [], reviews: [], files: [], statuses: [], progress: { ...NO_PROGRESS }, ...over,
  };
}

/** An approved issue with a brief and a plan, approved 10 h ago, with an area label and no progress read. */
function approved(n, over = {}) {
  return {
    number: n, state: 'open', labels: ['spec:approved', 'kind:systems', 'area:factory'], bot: false, member: true, fork: false,
    texts: [], comments: [], approvedAt: ago(10), approvedBot: false, hasBrief: true, hasPlan: true,
    mergedPrs: null, decomposed: false, package: null, blockers: { open: [], closed: [] },
    progress: { ...NO_PROGRESS }, ...over,
  };
}

const snapshot = ({ issues = [], prs = [], runs = [] } = {}) => ({
  trackingIssue: 50, tracking: null, issues, prs, runs, runWindow: null, applyFailures: [], milestone: null,
});
const stalls = (r) => r.findings.filter((f) => f.key.startsWith('stalled:'));
const stallKeys = (r) => stalls(r).map((f) => f.key);

// --- Check 8: resets -----------------------------------------------------------------------------------------------

test('stall: nothing but the creation of a pull request is stalled after 6 h, reported (not escalated)', () => {
  const r = reconcile(snapshot({ prs: [pr(5)] }), NOW);
  assert.deepEqual(stallKeys(r), ['stalled:5']);
  assert.equal(stalls(r)[0].action, 'report');
  assert.equal(stalls(r)[0].why, undefined);
  assert.match(stalls(r)[0].message, /PR #5 has had no useful progress for 10 h; no useful progress since /);
  assert.match(stalls(r)[0].message, /no run recorded/);
});

test('stall: under 6 h is not stalled; exactly 6 h is', () => {
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5, { createdAt: ago(5) })] }), NOW)), []);
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5, { createdAt: ago(6) })] }), NOW)), ['stalled:5']);
});

test('stall: a head commit after the baseline resets the clock (the commit is named as the last useful progress)', () => {
  const r = reconcile(snapshot({ prs: [pr(5, { progress: { commitAt: ago(2), resolvedAt: [], lastRun: null } })] }), NOW);
  assert.deepEqual(stallKeys(r), []);
  // A commit older than the stall window still resets it: the clock starts at the commit, not at the creation.
  const old = reconcile(snapshot({ prs: [pr(5, { progress: { commitAt: ago(7), resolvedAt: [], lastRun: null } })] }), NOW);
  assert.deepEqual(stallKeys(old), ['stalled:5']);
  assert.match(stalls(old)[0].message, /last useful progress: commit on head at /);
});

test('stall: a resolved review thread after the baseline resets the clock', () => {
  const r = reconcile(snapshot({ prs: [pr(5, { progress: { commitAt: null, resolvedAt: [ago(1)], lastRun: null } })] }), NOW);
  assert.deepEqual(stallKeys(r), []);
});

test('stall: a passing Factory CI run on the head resets the clock; a failing one, or a pass on an older head, does not', () => {
  const run = (over) => ({ id: 1, runAttempt: 1, name: CI_WORKFLOW_NAME, status: 'completed', conclusion: 'success', headSha: 'sha5', createdAt: ago(2), updatedAt: ago(1), url: 'u', ...over });
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5)], runs: [run({})] }), NOW)), []);
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5)], runs: [run({ conclusion: 'failure' })] }), NOW)), ['stalled:5']);
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5)], runs: [run({ headSha: 'old' })] }), NOW)), ['stalled:5']);
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5)], runs: [run({ name: 'Other workflow' })] }), NOW)), ['stalled:5']);
});

test('stall: a closed native blocker after the approval resets an approved issue', () => {
  const closed = approved(12, { blockers: { open: [], closed: [{ number: 41, closedAt: ago(1) }] } });
  assert.deepEqual(stallKeys(reconcile(snapshot({ issues: [closed] }), NOW)), []);
  const stillStalled = approved(12, { blockers: { open: [], closed: [{ number: 41, closedAt: ago(30) }] } });
  assert.deepEqual(stallKeys(reconcile(snapshot({ issues: [stillStalled] }), NOW)), ['stalled:12']);
});

test('stall: an event before the baseline does not reset; the stall keeps the baseline and names the earlier progress', () => {
  const r = reconcile(snapshot({ prs: [pr(5, { progress: { commitAt: ago(11), resolvedAt: [], lastRun: null } })] }), NOW);
  assert.deepEqual(stallKeys(r), ['stalled:5']);
  assert.match(stalls(r)[0].message, /no useful progress since /);
  assert.match(stalls(r)[0].message, /earlier progress: commit on head at /);
});

test('stall: comments, labels and a failing run do not reset the clock', () => {
  const pull = pr(5, {
    labels: ['kind:systems'],
    comments: [{ id: 1, body: 'ping', createdAt: ago(1), author: 'rhea-dev', authorType: 'User', association: 'OWNER' }],
    progress: { commitAt: null, resolvedAt: [], lastRun: null },
  });
  const failing = { id: 2, runAttempt: 2, name: CI_WORKFLOW_NAME, status: 'completed', conclusion: 'failure', headSha: 'sha5', createdAt: ago(2), updatedAt: ago(1), url: 'u' };
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pull], runs: [failing] }), NOW)), ['stalled:5']);
});

test('stall: an item whose progress was not read this sweep gets no stall finding (fails closed)', () => {
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5, { progress: undefined })] }), NOW)), []);
  assert.deepEqual(stallKeys(reconcile(snapshot({ prs: [pr(5, { progress: null })] }), NOW)), []);
  assert.deepEqual(stallKeys(reconcile(snapshot({ issues: [approved(12, { progress: undefined })] }), NOW)), []);
});

// --- Check 8: escalation and the tracking signature --------------------------------------------------------------

test('stall: at 24 h the same item escalates with a human-needed note', () => {
  const r = reconcile(snapshot({ prs: [pr(5, { createdAt: ago(25) })] }), NOW);
  assert.equal(stalls(r)[0].key, 'stalled:5');
  assert.equal(stalls(r)[0].action, 'escalate');
  assert.match(stalls(r)[0].why, /a human is needed/);
  assert.equal(byKey(reconcile(snapshot({ prs: [pr(5, { createdAt: ago(23) })] }), NOW).findings, 'stalled:5').action, 'report');
});

test('stall: an approved issue escalates the same way, from its approval', () => {
  const r = reconcile(snapshot({ issues: [approved(12, { approvedAt: ago(25) })] }), NOW);
  assert.equal(byKey(r.findings, 'stalled:12').action, 'escalate');
});

test('stall: the tracking signature changes only when the level changes, not as the hours grow', () => {
  const s = snapshot({ prs: [pr(5, { createdAt: ago(10) })] });
  const sig = (at) => { const r = reconcile(s, at); return signature(r.findings, r.repairs); };
  const reported = sig(NOW);
  assert.equal(sig(NOW + 2 * H), reported);
  assert.notEqual(sig(NOW + 15 * H), reported);
  assert.equal(sig(NOW + 16 * H), sig(NOW + 15 * H));
});

function byKey(list, key) {
  return list.find((f) => f.key === key);
}

// --- Check 8: skips and report-only -----------------------------------------------------------------------------

test('stall: draft, halted, closed and human-waiting items get no stall finding', () => {
  const s = snapshot({
    prs: [
      pr(1, { draft: true, createdAt: ago(30) }),
      pr(2, { labels: ['factory:halted'] }),
      pr(3, { labels: ['factory:ready'] }),
      pr(4, { state: 'closed' }),
    ],
    issues: [
      approved(12, { labels: ['spec:approved', 'kind:systems', 'area:factory', 'factory:halted'] }),
      approved(13, { labels: ['spec:approved', 'kind:systems', 'area:factory', LABELS.awaitingLore] }),
    ],
  });
  assert.deepEqual(stallKeys(reconcile(s, NOW)), []);
});

test('stall: blocked children (open or unread blockers) and decomposed parents get no stall finding', () => {
  const child = { package: { parent: 10, id: 'WP2', plan: 'a'.repeat(64) } };
  const s = snapshot({
    issues: [
      approved(12, { ...child, blockers: { open: [40], closed: [] } }),
      approved(13, { ...child, blockers: { error: 'GET failed' } }),
      approved(14, { ...child, blockers: undefined }),
      approved(15, { decomposed: true }),
    ],
  });
  assert.deepEqual(stallKeys(reconcile(s, NOW)), []);
});

test('stall: an approved issue that still carries spec:ready is not human-waiting; spec:ready alone still is', () => {
  // spec:ready is never removed on approval (decomposed children and the parent keep it), so it must not hide a stall.
  const stillReady = approved(12, { labels: ['spec:ready', 'spec:approved', 'area:factory'] });
  assert.deepEqual(stallKeys(reconcile(snapshot({ issues: [stillReady] }), NOW)), ['stalled:12']);
  // Not yet approved: spec:ready means waiting for the human's approval, so no stall finding.
  const awaiting = approved(13, { labels: ['spec:ready', 'area:factory'] });
  assert.deepEqual(stallKeys(reconcile(snapshot({ issues: [awaiting] }), NOW)), []);
});

test('stall: an approved issue with an open linked pull request is judged through the pull request only', () => {
  const s = snapshot({
    issues: [approved(12)],
    prs: [pr(5, { linked: 12, createdAt: ago(10) })],
  });
  assert.deepEqual(stallKeys(reconcile(s, NOW)), ['stalled:5']);
});

test('stall: a stall finding plans no wake, no label and no repair', () => {
  // PR #5 has no review, so check 3 plans its own wake either way. The stall must add nothing to the repairs.
  const stalled = reconcile(snapshot({ prs: [pr(5, { createdAt: ago(25) })] }), NOW);
  const moving = reconcile(snapshot({ prs: [pr(5, { createdAt: ago(25), progress: { commitAt: ago(1), resolvedAt: [], lastRun: null } })] }), NOW);
  assert.equal(stalls(stalled)[0].action, 'escalate');
  assert.deepEqual(stallKeys(moving), []);
  assert.deepEqual(stalled.repairs, moving.repairs);
  assert.ok(stalled.repairs.every((x) => !x.key.startsWith('stalled:')));
  assert.ok(stalled.findings.filter((f) => f.check === 8).every((f) => f.action === 'report' || f.action === 'escalate'));
});

test('stall: an approved issue with no run gets the same repairs with or without the stall finding (no wake of its own)', () => {
  const stalled = snapshot({ issues: [approved(12, { progress: { ...NO_PROGRESS } })] });
  const moving = snapshot({ issues: [approved(12, { progress: { commitAt: ago(1), resolvedAt: [], lastRun: null } })] });
  const a = reconcile(stalled, NOW);
  const b = reconcile(moving, NOW);
  assert.deepEqual(stallKeys(a), ['stalled:12']);
  assert.deepEqual(stallKeys(b), []);
  assert.deepEqual(a.repairs, b.repairs);
});

test('stall: the last run recorded on the item is named with its outcome and failed step', () => {
  const lastRun = { agent: 'implementer', outcome: 'failed', failedStep: 'build', at: ago(3) };
  const r = reconcile(snapshot({ prs: [pr(5, { progress: { commitAt: null, resolvedAt: [], lastRun } })] }), NOW);
  assert.match(stalls(r)[0].message, /last run: implementer failed \(failed step build\) at /);
});

// --- Check 9: no area: label ------------------------------------------------------------------------------------

test('no-area: an approved open issue with no area: label is reported; with one it is not', () => {
  const r = reconcile(snapshot({
    issues: [
      approved(12, { labels: ['spec:approved', 'kind:systems'] }),
      approved(13),
    ],
  }), NOW);
  const f = byKey(r.findings, 'no-area:12');
  assert.equal(f.action, 'report');
  assert.equal(f.check, 9);
  assert.equal(byKey(r.findings, 'no-area:13'), undefined);
});

test('no-area: not for unapproved, closed, fork or non-member issues', () => {
  const r = reconcile(snapshot({
    issues: [
      { ...approved(12, { labels: ['kind:systems'] }) },
      { ...approved(13, { labels: ['spec:approved'], state: 'closed' }) },
      { ...approved(14, { labels: ['spec:approved'], fork: true }) },
      { ...approved(15, { labels: ['spec:approved'], bot: true, member: false }) },
    ],
  }), NOW);
  assert.deepEqual(r.findings.filter((f) => f.key.startsWith('no-area:')).map((f) => f.key), []);
});

// --- The reader: the progress lookup and its cap -----------------------------------------------------------------

/** A client for readSnapshot. `commits` maps a head sha to its committer date; `threads(number)` is the review-thread page. */
function fakeGh({ open = [], paged = {}, commits = {}, threads = () => ({ nodes: [], pageInfo: { hasNextPage: false } }), fail = [] } = {}) {
  const calls = [];
  return {
    repo: REPO,
    calls,
    async paged(path) {
      calls.push(`paged ${path}`);
      if (fail.includes(path)) throw new Error(`GET ${path} -> 500`);
      if (path === '/repos/{repo}/pulls?state=open') return open;
      return paged[path] ?? [];
    },
    async req(method, path) {
      calls.push(`${method} ${path}`);
      if (path.startsWith('/repos/{repo}/actions/runs?')) return { total_count: 0, workflow_runs: [] };
      if (fail.includes(path)) throw new Error(`GET ${path} -> 500`);
      if (path === CLOSED) return [];
      if (path.endsWith('/status?per_page=100')) return { statuses: [] };
      const m = /^\/repos\/\{repo\}\/commits\/([^/]+)$/.exec(path);
      if (m && m[1] in commits) return { commit: { committer: { date: commits[m[1]] } } };
      throw new Error(`GET ${path} -> 404`);
    },
    async gql(query, vars) {
      calls.push(`gql ${vars.number}`);
      return { repository: { pullRequest: { reviewThreads: threads(vars.number) } } };
    },
  };
}

/** A GitHub pull request record, as the pulls list returns it. */
function prRecord(n, createdAt) {
  return {
    number: n, state: 'open', draft: false, merged_at: null, created_at: createdAt, updated_at: createdAt, closed_at: null,
    body: 'Work.', user: HUMAN, author_association: 'OWNER', labels: [],
    head: { ref: `feature-${n}`, sha: `sha${n}`, repo: { full_name: REPO } }, base: { repo: { full_name: REPO } },
  };
}

const quiet = () => {};

test('reader: a head commit after the baseline and a resolved review thread reset the stall; a failed read gives no finding', async () => {
  const open = [prRecord(1, ago(10)), prRecord(2, ago(10)), prRecord(3, ago(10)), prRecord(4, ago(10))];
  const gh = fakeGh({
    open,
    commits: { sha1: ago(2), sha2: ago(30), sha3: ago(30) },
    threads: (number) => (number !== 2 ? { nodes: [], pageInfo: { hasNextPage: false } } : {
      nodes: [{ id: 't2', isResolved: true, isOutdated: false, path: 'a.js', line: 1, comments: { nodes: [{ databaseId: 9, author: { login: 'rhea-dev' }, authorAssociation: 'OWNER', body: 'fixed', createdAt: ago(1) }] } }],
      pageInfo: { hasNextPage: false },
    }),
    fail: ['/repos/{repo}/commits/sha4'],
  });
  const logged = [];
  const s = await readSnapshot(gh, { env: ENV, root: NO_ROOT, now: NOW, log: (m) => logged.push(m) });
  assert.equal(s.prs.find((p) => p.number === 1).progress.commitAt, ago(2));
  assert.deepEqual(s.prs.find((p) => p.number === 2).progress.resolvedAt, [ago(1)]);
  assert.equal(s.prs.find((p) => p.number === 4).progress, null);
  assert.ok(logged.some((m) => /#4 not read/.test(m)));
  assert.deepEqual(stallKeys(reconcile(s, NOW)), ['stalled:3']);
});

test('reader: the last run recorded in the factory scorecard on a pull request is read without another call', async () => {
  const ledger = `<!-- ${SCORECARD_TAG} ${JSON.stringify({ v: 1, runs: [{ agent: 'implementer', outcome: 'failed', failed_step: 'build', at: ago(3) }] })} -->`;
  const gh = fakeGh({
    open: [prRecord(6, ago(10))],
    commits: { sha6: ago(30) },
    paged: { '/repos/{repo}/issues/6/comments': [{ id: 1, body: ledger, user: BOT, author_association: 'NONE', created_at: ago(3) }] },
  });
  const s = await readSnapshot(gh, { env: ENV, root: NO_ROOT, now: NOW, log: quiet });
  assert.deepEqual(s.prs.find((p) => p.number === 6).progress.lastRun, { agent: 'implementer', outcome: 'failed', failedStep: 'build', at: ago(3) });
  const r = reconcile(s, NOW);
  assert.match(byKey(r.findings, 'stalled:6').message, /last run: implementer failed \(failed step build\) at /);
});

test(`reader: at most PROGRESS_LOOKUP_CAP (${PROGRESS_LOOKUP_CAP}) stall candidates get a commit read and a thread read, the oldest first`, async () => {
  const count = PROGRESS_LOOKUP_CAP + 3;
  const open = [];
  const commits = {};
  for (let n = 1; n <= count; n += 1) {
    // Pull request 1 is the oldest (19 h); later numbers are newer. All are past the stall window.
    open.push(prRecord(n, ago(20 - n)));
    commits[`sha${n}`] = ago(30);
  }
  const gh = fakeGh({ open, commits });
  const s = await readSnapshot(gh, { env: ENV, root: NO_ROOT, now: NOW, log: quiet });
  const commitReads = gh.calls.filter((c) => /^GET \/repos\/\{repo\}\/commits\/[^/]+$/.test(c));
  assert.deepEqual(commitReads, Array.from({ length: PROGRESS_LOOKUP_CAP }, (_, i) => `GET /repos/{repo}/commits/sha${i + 1}`));
  assert.equal(gh.calls.filter((c) => c.startsWith('gql ')).length, PROGRESS_LOOKUP_CAP);
  assert.deepEqual(stallKeys(reconcile(s, NOW)), Array.from({ length: PROGRESS_LOOKUP_CAP }, (_, i) => `stalled:${i + 1}`));
});

test('reader: a pull request younger than the stall window is not a candidate, so it costs no progress read', async () => {
  const gh = fakeGh({ open: [prRecord(1, ago(2))], commits: { sha1: ago(30) } });
  const s = await readSnapshot(gh, { env: ENV, root: NO_ROOT, now: NOW, log: quiet });
  assert.equal(s.prs[0].progress, undefined);
  assert.equal(gh.calls.filter((c) => c.startsWith('gql ')).length, 0);
  assert.equal(gh.calls.filter((c) => /commits\/sha1$/.test(c)).length, 0);
});
