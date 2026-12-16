// Incremental review, part 2a-i (#122): the GitHub reads, the record write and the prompt argument.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import {
  failingChecks, isAncestor, prComments, prPatches, reviewRecordEffects, reviewRoundContext,
} from '../factory/lib/review-wiring.mjs';
import { buildRecord, pinHashes, readRecord } from '../factory/lib/review-round.mjs';
import { buildPrompt } from '../factory/lib/prompts.mjs';

const BOT = 'skid-factory[bot]';
const PR = 122;
const HEAD_A = 'a'.repeat(40);
const HEAD_B = 'b'.repeat(40);
const AT = '2026-12-16T10:00:00Z';
const PINS = {
  brief: { id: 7765074512, sha256: 'a8d70e9160af' },
  plan: null,
  amendments: [{ id: 7766407486, sha256: '25d7e244d8d4' }],
};
const hunk = (...lines) => `@@ -1,${lines.length} +1,${lines.length} @@\n${lines.join('\n')}`;
const file = (path, ...lines) => ({ path, patch: hunk(...lines), status: 'modified', sha: 'f'.repeat(40) });
// docs/big.md is 40 lines and does not change after the record. The size trigger counts the changed files' patches
// against the record's baseline, so a small follow-up on a small file stays under the share.
const BIG_DOC = Array.from({ length: 40 }, (_, i) => `+doc line ${i}`);
const BASE = [file('factory/lib/a.mjs', '+const x = 1;', '-const x = 0;'), file('docs/factory.md', '+new line'), file('docs/big.md', ...BIG_DOC)];

/** A fake gh client. `routes` maps a path prefix to a function (or a value); every call is recorded. */
function fakeGh(routes = {}, { repo = 'SandboxServers/skid-patrol-2219' } = {}) {
  const calls = [];
  const pick = (kind, path) => {
    const key = Object.keys(routes).find((k) => k.startsWith(kind) && path.includes(k.slice(kind.length + 1)));
    if (!key) throw new Error(`unrouted ${kind} ${path}`);
    const v = routes[key];
    return typeof v === 'function' ? v(path) : v;
  };
  return {
    repo,
    calls,
    async req(method, path) { calls.push(`${method} ${path}`); return pick(`req:${method}`, path); },
    async paged(path) { calls.push(`PAGED ${path}`); return pick('paged', path); },
    async gql(query, vars) { calls.push(`GQL ${vars?.number}`); return pick('gql', String(vars?.number)); },
  };
}
const EMPTY_THREADS = { repository: { pullRequest: { reviewThreads: { nodes: [], pageInfo: { hasNextPage: false } } } } };
const commentRows = (comments) => comments.map((c) => ({ id: c.id, user: { login: c.author }, body: c.body }));
const recordComment = (id, head, files, pins = PINS, author = BOT) => ({
  id, author, body: buildRecord({ pr: PR, head, mode: 'full', verdict: 'pass', files, pins: pinHashes(pins), at: AT }).marker,
});
/** A gh whose PR has a full record at HEAD_A with BASE files; `overrides` replace routes. */
function ghWithRecord({ files = BASE, pins = PINS, head = HEAD_B, comments, compare = { status: 'ahead' }, ...overrides } = {}) {
  return fakeGh({
    'paged:/issues/122/comments': commentRows(comments ?? [recordComment(1, HEAD_A, BASE, pins)]),
    'paged:/pulls/122/files': files.map((f) => ({ filename: f.path, status: f.status, sha: f.sha, patch: f.patch })),
    'req:GET:/compare/': compare,
    'gql:122': EMPTY_THREADS,
    ...overrides,
  }, {});
}
const ctxOn = (gh, extra = {}) => reviewRoundContext({ gh, pr: PR, head: HEAD_B, pins: PINS, bot: BOT, enabled: true, ...extra });
const triggersOf = (r) => r.decision.triggers.map((t) => t.trigger);

// ---------- the switch and the reads ----------

test('switch off: reviewRoundContext makes no GitHub call and decides full', async () => {
  const gh = fakeGh({});
  const r = await reviewRoundContext({ gh, pr: PR, head: HEAD_B, pins: PINS, bot: BOT, enabled: false });
  assert.equal(gh.calls.length, 0, 'no record read, no threads, no files');
  assert.equal(r.decision.mode, 'full');
  assert.deepEqual(r.decision.triggers, []);
});

test('switch on, no record: the round is full, for the no-record trigger', async () => {
  const gh = ghWithRecord({ comments: [] });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.deepEqual(triggersOf(r), ['no-record']);
});

test('switch on, clean change against the record: incremental, with the changed paths only', async () => {
  // The record is at HEAD_A. HEAD_B adds two lines to docs/factory.md; the code file and docs/big.md are as they were.
  const files = [BASE[0], file('docs/factory.md', '+new line', '+another line', '+and one more'), BASE[2]];
  const gh = ghWithRecord({ files });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'incremental', JSON.stringify(r.decision.triggers));
  assert.deepEqual(r.decision.changed, ['docs/factory.md']);
  assert.equal(r.record.status, 'ok');
});

test('a forged record from another author is ignored: the round is full, no-record', async () => {
  const gh = ghWithRecord({ comments: [recordComment(1, HEAD_A, BASE, PINS, 'someone-else')] });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.deepEqual(triggersOf(r), ['no-record']);
});

test('a record that does not parse forces a full review (untrusted-record)', async () => {
  const gh = ghWithRecord({ comments: [{ id: 2, author: BOT, body: '<!-- skid-factory:review-round v=1 data=!!! -->' }] });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.deepEqual(triggersOf(r), ['untrusted-record']);
  assert.equal(r.decision.triggers[0].detail, 'bad-record');
});

test('a reviewed SHA that is not an ancestor of head forces a full review', async () => {
  const gh = ghWithRecord({ compare: { status: 'diverged' } });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.deepEqual(triggersOf(r), ['untrusted-record']);
  assert.equal(r.decision.triggers[0].detail, 'not-ancestor');
});

test('a 404 from the compare call (a rewritten SHA) counts as not an ancestor', async () => {
  const gh = ghWithRecord({
    'req:GET:/compare/': () => { throw new Error('GET /repos/x/compare/y -> 404: Not Found'); },
  });
  assert.equal(await isAncestor(gh, HEAD_A, HEAD_B), false);
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
});

test('an unreadable compare (not a 404) makes the ancestry unknown, so the round is full', async () => {
  const gh = ghWithRecord({
    'req:GET:/compare/': () => { throw new Error('GET /repos/x/compare/y -> 500: boom'); },
  });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.equal(r.decision.triggers[0].detail, 'ancestry-unknown');
});

test('unreadable threads force a full review', async () => {
  const gh = ghWithRecord({ 'gql:122': () => { throw new Error('graphql down'); } });
  const r = await ctxOn(gh);
  assert.equal(r.threadsReadable, false);
  assert.equal(r.decision.mode, 'full');
  assert.ok(r.decision.triggers.some((t) => t.trigger === 'untrusted-record' && t.detail === 'threads-unreadable'));
});

test('unreadable comments force a full review (the record cannot be trusted)', async () => {
  const gh = ghWithRecord({ 'paged:/issues/122/comments': () => { throw new Error('boom'); } });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.equal(r.decision.triggers[0].detail, 'comments-unreadable');
});

test('unreadable files force a full review: the changed set is unknown', async () => {
  const gh = ghWithRecord({ 'paged:/pulls/122/files': () => { throw new Error('boom'); } });
  const r = await ctxOn(gh);
  assert.equal(r.decision.mode, 'full');
  assert.equal(r.decision.triggers[0].detail, 'files-unreadable');
});

test('a merge of main with no PR-owned change adds no files to the changed set', async () => {
  // Same PR-owned change at the record; the merge only moved hunks, so the patch lines match.
  const moved = BASE.map((f) => ({ ...f, patch: `@@ -40,2 +44,2 @@\n${f.patch.split('\n').slice(1).join('\n')}` }));
  const r = await ctxOn(ghWithRecord({ files: moved }));
  assert.deepEqual(r.decision.changed, []);
  assert.equal(r.decision.mode, 'incremental', JSON.stringify(r.decision.triggers));
});

test('a boundary path changed since the record forces a full review', async () => {
  const files = [...BASE, file('.github/workflows/factory-agent.yml', '+permissions: write-all')];
  const r = await ctxOn(ghWithRecord({ files }));
  assert.equal(r.decision.mode, 'full');
  assert.ok(triggersOf(r).includes('boundary'));
});

test('a changed brief pin forces a full review (contract-changed)', async () => {
  const pins = { ...PINS, brief: { id: 7765074512, sha256: 'ffffffffffff' } };
  const r = await reviewRoundContext({
    gh: ghWithRecord(), pr: PR, head: HEAD_B, pins, bot: BOT, enabled: true,
  });
  assert.equal(r.decision.mode, 'full');
  assert.ok(triggersOf(r).includes('contract-changed'));
});

test('an amendment withdrawn since the record forces a full review (contract-changed)', async () => {
  const pins = { ...PINS, amendments: [] };
  const r = await reviewRoundContext({ gh: ghWithRecord(), pr: PR, head: HEAD_B, pins, bot: BOT, enabled: true });
  assert.ok(triggersOf(r).includes('contract-changed'));
});

// ---------- the record write ----------

test('reviewRecordEffects: with no record comment it posts one', () => {
  const fx = reviewRecordEffects({ pr: PR, marker: 'MARK', comments: [], bot: BOT, summary: 'full, pass' });
  assert.deepEqual(fx, [{ op: 'comment', issue: PR, body: 'Review-round record: full, pass\n\nMARK' }]);
});

test('reviewRecordEffects: an existing bot record is edited in place, never duplicated', () => {
  const comments = [recordComment(41, HEAD_A, BASE), recordComment(42, HEAD_A, BASE, PINS, 'someone')];
  const fx = reviewRecordEffects({ pr: PR, marker: 'NEW', comments, bot: BOT });
  assert.equal(fx.length, 1);
  assert.equal(fx[0].op, 'updateComment');
  assert.equal(fx[0].id, 41);
  assert.ok(fx[0].body.includes('NEW'));
});

test('reviewRecordEffects: an oversize record writes an invalid marker, which the next round reads as untrusted', () => {
  const fx = reviewRecordEffects({ pr: PR, marker: null, comments: [], bot: BOT });
  assert.equal(fx.length, 1);
  assert.equal(fx[0].op, 'comment');
  const next = readRecord({ comments: [{ id: 1, author: BOT, body: fx[0].body }], bot: BOT, pr: PR });
  assert.deepEqual(next, { status: 'untrusted', reason: 'bad-record' });
});

test('a record written by reviewRecordEffects reads back', () => {
  const marker = buildRecord({ pr: PR, head: HEAD_A, mode: 'full', verdict: 'pass', files: BASE, pins: pinHashes(PINS), at: AT }).marker;
  const [fx] = reviewRecordEffects({ pr: PR, marker, comments: [], bot: BOT });
  const back = readRecord({ comments: [{ id: 1, author: BOT, body: fx.body }], bot: BOT, pr: PR });
  assert.equal(back.status, 'ok');
  assert.equal(back.record.head, HEAD_A);
});

// ---------- reads ----------

test('prComments, prPatches and failingChecks shape GitHub data', async () => {
  const gh = fakeGh({
    'paged:/issues/122/comments': [{ id: 5, user: { login: BOT }, body: 'hi' }],
    'paged:/pulls/122/files': [{ filename: 'a.mjs', status: 'added', sha: 's', patch: '@@' }],
    'req:GET:/commits/': { statuses: [{ context: 'ci/a', state: 'failure' }, { context: 'ci/b', state: 'success' }, { context: 'ci/c', state: 'error' }] },
  });
  assert.deepEqual(await prComments(gh, PR), [{ id: 5, author: BOT, body: 'hi' }]);
  assert.deepEqual(await prPatches(gh, PR), [{ path: 'a.mjs', status: 'added', sha: 's', patch: '@@' }]);
  assert.deepEqual(await failingChecks(gh, HEAD_B), ['ci/a', 'ci/c']);
});

// ---------- the prompt argument ----------

const subj = { type: 'pr', number: PR, headRef: 'factory/issue-122', headSha: 'a'.repeat(40) };
const ctx = { number: 122, title: 'Incremental review', body: 'Body text', comments: [] };
const threads = [{ id: 'T1', path: 'factory/lib/x.mjs', line: 4, body: 'Blocking: fix it', author: BOT, resolved: false, factory: true, comments: [{ author: BOT, body: 'Blocking: fix it' }] }];
const h = (s) => createHash('sha256').update(s).digest('hex');

// Hashes of the prompts built on main before the `incremental` argument existed. Absent, the prompt must not change.
test('buildPrompt is byte-identical when `incremental` is absent', () => {
  const review = buildPrompt('code-reviewer', { subject: subj, hop: 1, event: 'pull_request.opened', data: { docsHint: false }, context: ctx, contract: undefined, nonce: 'abc123def456', contextRole: 'spec', threads });
  const bare = buildPrompt('code-reviewer', { subject: subj, hop: 2, event: 'review.requested', data: {}, nonce: 'abc123def456' });
  const fixer = buildPrompt('review-fixer', { subject: subj, hop: 1, event: 'review.changes', data: { reviewer: 'code-reviewer', comments: [{ path: 'a.mjs', line: 3, body: 'x', thread_id: 'T1' }] }, nonce: 'abc123def456', threads });
  assert.equal(h(review), '34dc1c44fb1e0a5fbc6bf88420245cfb0049274e49df678806b20604033bfcf0');
  assert.equal(h(bare), '5f6835078c769ebc7e311b72974a7a5c523e321455128400dcbc3d674dcaf818');
  assert.equal(h(fixer), 'c806d0517386538469808595de6edaef0a1fce5b8eb310372090a23cf1d3fdca');
  // An empty string is the same as absent.
  assert.equal(buildPrompt('code-reviewer', { subject: subj, hop: 2, event: 'review.requested', data: {}, nonce: 'abc123def456', incremental: '' }), bare);
});

test('buildPrompt puts the incremental package after the threads and before the finish line, and nothing else moves', () => {
  const base = buildPrompt('code-reviewer', { subject: subj, hop: 2, event: 'review.requested', data: {}, nonce: 'abc123def456', threads });
  const pkg = '<ctx-abc123def456 section="previous-review">\nVerdict: pass\n</ctx-abc123def456>';
  const withPkg = buildPrompt('code-reviewer', { subject: subj, hop: 2, event: 'review.requested', data: {}, nonce: 'abc123def456', threads, incremental: pkg });
  assert.equal(withPkg, base.replace('\n\nFinish by returning', `\n\n${pkg}\n\nFinish by returning`));
});
