// The contract pin is posted once per pinned hash set, even when two approvals race (#149). The pre-check reads the
// newest bot pin; post-then-verify keeps the lowest comment id among the bot's pins with this marker, and a loser
// deletes only its own. These tests drive cmdRoute itself, against a fake GitHub that keeps one thread's comments.
process.env.FACTORY_BOT_LOGIN = 'skid-factory[bot]';
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, writeFileSync, rmSync } from 'node:fs';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { cmdRoute } from '../factory/cli.mjs';
import { pinMarker, sha256 } from '../factory/lib/contract.mjs';
import { amendMarker } from '../factory/lib/routes.mjs';
import { LABELS } from '../factory/lib/config.mjs';

const BOT = 'skid-factory[bot]';
const BRIEF = '## Design brief\n\nBuild the intercept run.\n';
const PLAN = '## Module plan\n\nModule: SkidPatrolSkid.\n';
const PIN_TEXT = (brief, plan, amendments = []) => `Contract pinned.\n${pinMarker({
  brief: { id: 1, sha256: sha256(brief) }, plan: plan ? { id: 2, sha256: sha256(plan) } : null, amendments,
})}`;
const PIN_MARK = '<!-- skid-factory:contract brief=';
const pins = (s) => s.comments.filter((c) => c.user?.login === BOT && String(c.body ?? '').includes(PIN_MARK));

function seedComments() {
  return [
    { id: 1, body: BRIEF, user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:00:00Z' },
    { id: 2, body: PLAN, user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:00:01Z' },
  ];
}

/** One thread's state. `pre`/`post` barriers let a test hold each run at the read before and after its post. */
function store({ comments = seedComments(), failDelete = false, pre = null, post = null } = {}) {
  const s = { comments: comments.map((c) => ({ ...c })), nextId: 100, deleted: [], failDelete, posted: 0, pre, post, postsDone: null };
  s.bothPosted = new Promise((r) => { s.postsDone = r; });
  return s;
}

/** A fake gh over the store. Each run gets its own, so the read count is per run. */
function fakeGh(s, { permissions = {} } = {}) {
  const calls = [];
  const gh = {
    repo: 'o/r',
    calls,
    reads: 0,
    paged: async (path) => {
      calls.push(`PAGED ${path}`);
      if (!/\/comments$/.test(path)) return [];
      gh.reads++;
      if (gh.reads === 1 && s.pre) await s.pre();
      if (gh.reads === 2 && s.post) await s.post();
      return s.comments.map((c) => ({ ...c }));
    },
    req: async (method, path, body) => {
      calls.push(`${method} ${path}`);
      if (method === 'GET' && /\/issues\/9$/.test(path)) {
        return { number: 9, title: 'Intercept run', user: { login: 'Cadacious' }, author_association: 'OWNER', labels: [{ name: 'kind:systems' }], body: '', state: 'open' };
      }
      if (method === 'GET' && /\/collaborators\//.test(path)) {
        const login = decodeURIComponent(path.split('/collaborators/')[1].split('/')[0]);
        return permissions[login] ?? { permission: 'none', role_name: 'none' };
      }
      if (method === 'POST' && /\/issues\/9\/comments$/.test(path)) {
        const c = { id: s.nextId++, body: body.body, user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-02T00:00:00Z' };
        s.comments.push(c);
        if (String(body.body).includes(PIN_MARK)) { s.posted++; if (s.posted === 2) s.postsDone(); }
        return c;
      }
      if (method === 'DELETE' && /\/issues\/comments\/\d+$/.test(path)) {
        const id = Number(path.split('/').pop());
        if (s.failDelete) throw new Error('HTTP 500 from the delete');
        s.comments = s.comments.filter((c) => c.id !== id);
        s.deleted.push(id);
        return null;
      }
      return {};
    },
  };
  return gh;
}

/** The approval payload: a human applies spec:approved to issue 9. */
function approvalPayload(dir) {
  const file = join(dir, 'event.json');
  writeFileSync(file, JSON.stringify({
    action: 'labeled',
    label: { name: LABELS.specApproved },
    sender: { login: 'Cadacious', type: 'User' },
    issue: { number: 9, labels: [{ name: 'kind:systems' }] },
    repository: { full_name: 'o/r' },
  }));
  return file;
}

/** Runs the real approval route once. Concurrent runs share the test's one output file, so the env var is never swapped mid-test. */
async function approve(gh, eventFile) {
  await cmdRoute({ event: 'issues', payload: eventFile }, { gh });
  const lines = readFileSync(process.env.GITHUB_OUTPUT, 'utf8').split('\n').filter((l) => l.startsWith('wake='));
  return { wake: lines.length ? JSON.parse(lines[lines.length - 1].slice('wake='.length)) : [] };
}

/** Captures console.error for one call, so a test can check what was logged. */
async function logged(fn) {
  const lines = [];
  const orig = console.error;
  console.error = (...a) => lines.push(a.join(' '));
  try { await fn(); } finally { console.error = orig; }
  return lines.join('\n');
}

/** A temp dir per test, with GITHUB_OUTPUT pointed at a file inside it for the test's duration. */
function withDir(fn) {
  const dir = mkdtempSync(join(tmpdir(), 'pin-dedupe-'));
  const prior = process.env.GITHUB_OUTPUT;
  process.env.GITHUB_OUTPUT = join(dir, 'out');
  writeFileSync(process.env.GITHUB_OUTPUT, '');
  return Promise.resolve().then(() => fn(dir)).finally(() => {
    if (prior === undefined) delete process.env.GITHUB_OUTPUT; else process.env.GITHUB_OUTPUT = prior;
    rmSync(dir, { recursive: true, force: true });
  });
}

test('SkidPatrol.Factory.Pin.Dedupe.ConcurrentApprovalsLeaveOnePin: two approvals that both pre-read an unpinned thread leave exactly one pin, the lowest id', () => withDir(async (dir) => {
  // Both runs read the thread before either posts (pre); both posts land before either re-reads (post). The
  // old code posted and stopped, so both pins stayed and this test failed there.
  let arrived = 0;
  let openPre;
  const preGate = new Promise((r) => { openPre = r; });
  const s = store();
  s.pre = async () => { if (++arrived === 2) openPre(); await preGate; };
  s.post = () => s.bothPosted;
  const ev = approvalPayload(dir);
  await logged(() => Promise.all([approve(fakeGh(s), ev), approve(fakeGh(s), ev)]));
  const left = pins(s);
  assert.equal(left.length, 1, `exactly one pin remains, found ${left.length}`);
  assert.equal(left[0].id, 100, 'the lowest comment id stays');
  assert.deepEqual(s.deleted, [101], 'the loser deleted only its own comment');
  assert.ok(s.comments.some((c) => c.id === 1) && s.comments.some((c) => c.id === 2), 'the seeded brief and plan remain');
}));

test('SkidPatrol.Factory.Pin.Dedupe.FailedDeleteStillSucceedsAndLogs: a loser whose delete fails keeps its pin, the job succeeds, and the failure is logged', () => withDir(async (dir) => {
  let arrived = 0;
  let openPre;
  const preGate = new Promise((r) => { openPre = r; });
  const s = store({ failDelete: true });
  s.pre = async () => { if (++arrived === 2) openPre(); await preGate; };
  s.post = () => s.bothPosted;
  const ev = approvalPayload(dir);
  const text = await logged(() => Promise.all([approve(fakeGh(s), ev), approve(fakeGh(s), ev)]));
  assert.equal(pins(s).length, 2, 'both pins remain: the failed delete is not retried into a crash');
  assert.deepEqual(s.deleted, []);
  assert.match(text, /duplicate contract pin 101 on #9 not deleted/);
}));

test('SkidPatrol.Factory.Pin.Dedupe.HashPinSkipsSecondPin: a re-approval whose hashes the newest pin records posts no second pin, and the wake still carries the contract', () => withDir(async (dir) => {
  const s = store({ comments: [...seedComments(), { id: 50, body: PIN_TEXT(BRIEF, PLAN), user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:01:00Z' }] });
  const res = await approve(fakeGh(s), approvalPayload(dir));
  assert.equal(s.posted, 0, 'no second pin is posted');
  assert.deepEqual(s.deleted, []);
  assert.equal(res.wake.length, 1);
  assert.equal(res.wake[0].contract.brief.id, 1, 'the wake still carries contract');
  assert.equal(pins(s).length, 1);
}));

test('SkidPatrol.Factory.Pin.Dedupe.DifferentHashStillPins: a new brief hash is a new contract and is pinned', () => withDir(async (dir) => {
  const s = store({ comments: [...seedComments(), { id: 50, body: PIN_TEXT('an older brief', PLAN), user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:01:00Z' }] });
  const res = await approve(fakeGh(s), approvalPayload(dir));
  assert.equal(s.posted, 1, 'the new hashes are posted');
  assert.equal(res.wake[0].contract.brief.sha256, sha256(BRIEF));
}));

test('SkidPatrol.Factory.Pin.Dedupe.ABA: A, then B, then A again posts a new pin for A, since the newest pin is B', () => withDir(async (dir) => {
  const older = PIN_TEXT(BRIEF, PLAN);
  const other = PIN_TEXT('brief B', PLAN);
  const s = store({ comments: [...seedComments(),
    { id: 50, body: older, user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:01:00Z' },
    { id: 51, body: other, user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:02:00Z' }] });
  await approve(fakeGh(s), approvalPayload(dir));
  assert.equal(s.posted, 1, 'A after B is a new pin');
  assert.deepEqual(s.deleted, [], 'the new pin for A is kept: the older A pin is history, not a concurrent duplicate');
}));

test('SkidPatrol.Factory.Pin.Dedupe.NonBotMarkerNeitherSuppressesNorDeletes: a person quoting the pin marker does not stop a real pin, and is never deleted', () => withDir(async (dir) => {
  // A human comment with the same marker, older than the run, must not count as the pin: it neither suppresses
  // the post nor is a candidate for the lowest-id contest, so it is never deleted.
  const quoted = { id: 40, body: `Quoting the factory: ${pinMarker({ brief: { id: 1, sha256: sha256(BRIEF) }, plan: { id: 2, sha256: sha256(PLAN) }, amendments: [] })}`, user: { login: 'someone', type: 'User' }, author_association: 'CONTRIBUTOR', created_at: '2026-01-01T00:00:30Z' };
  const s = store({ comments: [...seedComments(), quoted] });
  await approve(fakeGh(s), approvalPayload(dir));
  assert.equal(s.posted, 1, 'a real pin is posted despite the quoted marker');
  assert.ok(s.comments.some((c) => c.id === 40), 'the person’s comment is not deleted');
  assert.deepEqual(s.deleted, []);
}));

test('SkidPatrol.Factory.Pin.Dedupe.NoticesStillPostedWhenPinSkipped: an ignored amendment gets its notice once even when the pin is skipped', () => withDir(async (dir) => {
  const drive = { id: 60, body: '/amend tighten the boost rule', user: { login: 'drive-by', type: 'User' }, author_association: 'CONTRIBUTOR', created_at: '2026-01-02T00:00:00Z' };
  const s = store({ comments: [...seedComments(), { id: 50, body: PIN_TEXT(BRIEF, PLAN), user: { login: BOT, type: 'Bot' }, author_association: 'NONE', created_at: '2026-01-01T00:01:00Z' }, drive] });
  const perms = { 'drive-by': { permission: 'read', role_name: 'read' } };
  const ev = approvalPayload(dir);
  await approve(fakeGh(s, { permissions: perms }), ev);
  assert.equal(s.posted, 0, 'the pin is skipped');
  const notices = () => s.comments.filter((c) => String(c.body ?? '').includes(amendMarker('ignored', 60)));
  assert.equal(notices().length, 1, 'the notice is posted');
  // A second approval finds the notice already left and posts no second one.
  await approve(fakeGh(s, { permissions: perms }), ev);
  assert.equal(notices().length, 1, 'still one notice');
}));

test('SkidPatrol.Factory.Pin.Dedupe.FirstApprovalPostsOnePin: with no pin on the thread, one approval posts exactly one pin and deletes nothing', () => withDir(async (dir) => {
  const s = store();
  const res = await approve(fakeGh(s), approvalPayload(dir));
  assert.equal(pins(s).length, 1);
  assert.deepEqual(s.deleted, []);
  assert.equal(res.wake[0].contract.brief.id, 1);
}));

test('SkidPatrol.Factory.Pin.Dedupe.RouteJobHasNoConcurrencyGroup: the route job and workflow gain no concurrency group', () => {
  const text = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
  assert.doesNotMatch(text, /^concurrency:/m);
  const start = text.indexOf('\n  route:\n');
  const end = text.indexOf('\n  reconcile-watchdog:\n');
  assert.ok(start > 0 && end > start, 'route job found');
  assert.doesNotMatch(text.slice(start, end), /^    concurrency:/m);
});
