// `republish` pre-flight: each check refuses with a named outcome and makes no GitHub write.
// Runs a copy of factory/ inside a throwaway git repo (so git sees a local origin, never the real one) against a
// stub GitHub API on localhost that records every request. No token leaves the test: the stub accepts any.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, readFileSync, mkdirSync, cpSync, rmSync, chmodSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve, delimiter } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawn, spawnSync } from 'node:child_process';
import { createServer } from 'node:http';
import { createHash } from 'node:crypto';

const REAL = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const sha = (s) => createHash('sha256').update(s).digest('hex');
const BRIEF = 'Design brief body';
const PLAN = 'Module plan body';
const BOT = 'skid-patrol-factory[bot]';   // the stub's bot; the CLI under test is told the same login, not the runner's ambient one
const PR_HEAD = 'a'.repeat(40);           // the head a PR-subject wake pinned

let sandbox; let origin; let repo; let server; let base; let apiUrl;
let api = {};          // what the stub answers, replaced per test
const requests = [];
let remoteAtClaim = null;   // whether the remote branch existed when the claim was written (it must not)

const sh = (cwd, ...args) => {
  const r = spawnSync('git', args, { cwd, encoding: 'utf8' });
  assert.equal(r.status, 0, `git ${args.join(' ')}: ${r.stderr}`);
  return r.stdout.trim();
};

before(async () => {
  sandbox = mkdtempSync(join(tmpdir(), 'republish-pre-'));
  origin = join(sandbox, 'origin.git');
  repo = join(sandbox, 'repo');
  sh(sandbox, 'init', '--bare', '-b', 'main', origin);
  mkdirSync(repo);
  sh(repo, 'init', '-b', 'main');
  sh(repo, 'config', 'user.email', 't@example.com');
  sh(repo, 'config', 'user.name', 't');
  cpSync(join(REAL, 'factory'), join(repo, 'factory'), { recursive: true });
  cpSync(join(REAL, 'plugins'), join(repo, 'plugins'), { recursive: true });
  sh(repo, 'add', '.');
  sh(repo, 'commit', '-m', 'base');
  sh(repo, 'remote', 'add', 'origin', origin);
  sh(repo, 'push', 'origin', 'main');
  base = sh(repo, 'rev-parse', 'HEAD');
  sh(repo, 'checkout', '-b', 'factory/issue-88');
  writeFileSync(join(repo, 'work.txt'), 'work');
  sh(repo, 'add', 'work.txt');
  sh(repo, 'commit', '-m', 'work');
  sh(repo, 'bundle', 'create', join(sandbox, 'good.bundle'), `main..factory/issue-88`);
  sh(repo, 'checkout', '-B', 'factory/issue-88', 'main');
  mkdirSync(join(repo, '.github', 'workflows'), { recursive: true });
  writeFileSync(join(repo, '.github', 'workflows', 'x.yml'), 'name: x\n');
  sh(repo, 'add', '.github');
  sh(repo, 'commit', '-m', 'workflow change');
  sh(repo, 'bundle', 'create', join(sandbox, 'wf.bundle'), `main..factory/issue-88`);
  sh(repo, 'checkout', 'main');
  sh(repo, 'branch', '-D', 'factory/issue-88');

  server = createServer(async (req, res) => {
    let body = '';
    for await (const chunk of req) body += chunk;
    requests.push({ method: req.method, url: req.url, body });
    const path = req.url.split('?')[0];
    const send = (code, payload) => { res.writeHead(code, { 'content-type': 'application/json' }); res.end(JSON.stringify(payload)); };
    const bot = { login: BOT, type: 'Bot' };
    if (req.method === 'GET') {
      if (path === '/repos/o/r/issues/88') return send(200, { title: 't', state: api.state ?? 'open', user: { login: 'h' }, labels: (api.labels ?? ['spec:approved']).map((name) => ({ name })), body: '' });
      if (path === '/repos/o/r/issues/88/comments') {
        // Paged like GitHub: per_page and page select a slice, oldest first. Without per_page the whole list comes back.
        const q = new URL(req.url, 'http://stub').searchParams;
        const all = [...(api.comments ?? []), ...(api.posted ?? [])].map((c) => ({ ...c, user: c.user ?? bot, created_at: '2026-01-01T00:00:00Z' }));
        const per = Number(q.get('per_page') ?? all.length);
        const page = Number(q.get('page') ?? 1);
        return send(200, all.slice((page - 1) * per, page * per));
      }
      if (path === '/repos/o/r/issues/comments/11') return send(200, { id: 11, body: api.startBody ?? '', user: bot, created_at: '2026-01-01T00:00:00Z' });
      if (path === '/repos/o/r/pulls/97') return send(200, api.pr ?? { state: 'open', body: 'Closes #88', head: { sha: api.liveHead ?? PR_HEAD, ref: 'factory/issue-88' } });
      if (path === '/repos/o/r/pulls') return send(200, api.openPrs ?? []);   // the open-PR lookup a duplicate create falls back to
      return send(404, { message: `no stub for ${path}` });
    }
    // GraphQL is how review threads are read: an empty thread list, so nothing is replied to.
    if (req.method === 'POST' && path === '/graphql') return send(200, { data: { repository: { pullRequest: { reviewThreads: { nodes: [], pageInfo: { hasNextPage: false } } } } } });
    // Writes are recorded and answered, so a publish can finish against the stub.
    if (req.method === 'POST' && path === '/repos/o/r/pulls') {
      if (api.prExists) return send(422, { message: 'Validation Failed', errors: [{ resource: 'PullRequest', code: 'custom', message: 'A pull request already exists for o:factory/issue-88.' }] });
      return send(201, { number: 97, html_url: 'https://example.test/pull/97', body: '' });
    }
    if (req.method === 'POST' && path === '/repos/o/r/issues/88/comments') {
      const c = { id: 1000 + (api.posted ?? []).length, body: JSON.parse(body || '{}').body ?? '' };
      api.posted = [...(api.posted ?? []), c];
      return send(201, c);
    }
    if (req.method === 'PATCH' && path.startsWith('/repos/o/r/issues/comments/')) {
      // A later read must see what was written: the start comment, and a scorecard card the republish updates.
      const id = Number(path.split('/').pop());
      const text = JSON.parse(body || '{}').body ?? '';
      if (id === 11 && text.includes('republishing run=')) {
        if (api.failClaim) return send(500, { message: 'stub: the claim write failed' });
        remoteAtClaim = sh(origin, 'ls-remote', origin, 'refs/heads/factory/issue-88') !== '';
      }
      if (id === 11 && text.includes('republished run=') && api.failFinal > 0) { api.failFinal -= 1; return send(500, { message: 'stub: the final write failed' }); }
      if (id === 11) api.startBody = text;
      const edit = (list) => list?.map((c) => (c.id === id ? { ...c, body: text } : c));
      api = { ...api, comments: edit(api.comments), posted: edit(api.posted) };
      return send(200, { id, body: text });
    }
    return send(201, {});
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  apiUrl = `http://127.0.0.1:${server.address().port}`;
});

after(() => { server?.close(); rmSync(sandbox, { recursive: true, force: true }); });

const wake = { agent: 'cpp-implementer', hop: 2, round: 0, event: 'issues', start: 11, subject: { type: 'issue', number: 88 } };
const result = { status: 'ready', branch: 'factory/issue-88', title: 'T', body_markdown: 'B' };
const pins = { brief: { id: 1, sha256: sha(BRIEF) }, plan: { id: 2, sha256: sha(PLAN) }, amendments: [] };
const goodComments = [{ id: 1, body: BRIEF }, { id: 2, body: PLAN }];

let n = 0;
// run: the preserved run.json (publication_failed for run 123 by default); null leaves it out.
// wakeOf: the wake.json to preserve (a PR-subject or later-round wake).
function artifact({ res = result, bundle = 'good.bundle', pin = pins, run = { outcome: 'publication_failed', run_id: 123 }, wakeOf = wake } = {}) {
  const out = join(sandbox, `out${n++}`);
  mkdirSync(out);
  const w = (f, v) => writeFileSync(join(out, f), typeof v === 'string' ? v : JSON.stringify(v));
  w('wake.json', wakeOf); w('result.json', res); w('pins.json', pin); w('base.json', { remote: 'factory/issue-88', tip: null });
  if (run) w('run.json', run);
  if (bundle === 'good.bundle' || bundle === 'wf.bundle') cpSync(join(sandbox, bundle), join(out, 'branch.bundle'));
  else w('branch.bundle', 'not a bundle');
  return out;
}

function republish(out, { dry = false, env = {}, resume = false } = {}) {
  requests.length = 0;
  return new Promise((resolveRun) => {
    const p = spawn(process.execPath, [join(repo, 'factory', 'cli.mjs'), 'republish', '--run', '123', '--out', out, ...(dry ? ['--dry-run'] : []), ...(resume ? ['--resume'] : [])], {
      cwd: repo,
      env: { ...process.env, FACTORY_BOT_LOGIN: BOT, FACTORY_CAN_WRITE_WORKFLOWS: '', GITHUB_ACTOR: 'octocat', GH_TOKEN: 'x', GITHUB_REPOSITORY: 'o/r', GITHUB_API_URL: apiUrl, GITHUB_RUN_ID: '', GITHUB_RUN_ATTEMPT: '1', GITHUB_STEP_SUMMARY: '', ...env },
    });
    let stdout = ''; let stderr = '';
    p.stdout.on('data', (d) => { stdout += d; });
    p.stderr.on('data', (d) => { stderr += d; });
    p.on('close', (status) => resolveRun({ status, stdout, stderr }));
  });
}

// GraphQL is a read (review threads), so it is not a write.
const noWrites = () => assert.deepEqual(requests.filter((r) => r.method !== 'GET' && r.url !== '/graphql'), [], 'a refusal must not write to GitHub');
async function refuses(out, outcome, reason) {
  const r = await republish(out);
  assert.equal(r.status, 1, r.stderr);
  assert.match(r.stderr, new RegExp(`republish refused: ${outcome}: .*${reason}`));
  noWrites();
}
const reset = (extra = {}) => { api = { comments: goodComments, ...extra }; };

test('a good artifact passes every check, and --dry-run prints the plan and writes nothing', async () => {
  reset();
  const r = await republish(artifact({ run: { outcome: 'publication_failed', run_id: 123 } }), { dry: true });
  assert.equal(r.status, 0, r.stderr);
  const plan = JSON.parse(r.stdout);
  assert.equal(plan.dry_run, true);
  assert.equal(plan.branch, 'factory/issue-88');
  assert.ok(Array.isArray(plan.effects) && plan.effects.length > 0);
  noWrites();
  assert.equal(sh(origin, 'rev-parse', '--verify', '-q', 'refs/heads/main'), base);
  assert.equal(spawnSync('git', ['rev-parse', '--verify', '-q', 'refs/heads/factory/issue-88'], { cwd: origin }).status, 1, 'dry run pushed nothing');
});

test('a result that fails the schema is validation_failed', async () => {
  reset();
  await refuses(artifact({ res: { status: 'ready' } }), 'validation_failed', 'refusing to republish invalid output');
});

test('a bundle that fails git bundle verify is validation_failed', async () => {
  reset();
  await refuses(artifact({ bundle: 'bad' }), 'validation_failed', 'the bundle does not verify');
});

test('a closed issue is stale', async () => {
  reset({ state: 'closed' });
  await refuses(artifact(), 'stale', 'issue #88 is closed');
});

test('a remote branch that moved since the run started is stale', async () => {
  reset();
  sh(repo, 'checkout', '-q', '-b', 'moved', 'main');
  writeFileSync(join(repo, 'other.txt'), 'x');
  sh(repo, 'add', 'other.txt');
  sh(repo, 'commit', '-m', 'someone else');
  sh(repo, 'push', 'origin', 'moved:refs/heads/factory/issue-88');
  sh(repo, 'checkout', '-q', 'main');
  try { await refuses(artifact(), 'stale', 'moved since the run started'); }
  finally { sh(origin, 'update-ref', '-d', 'refs/heads/factory/issue-88'); }
});

test('an edited pinned brief is blocked', async () => {
  reset({ comments: [{ id: 1, body: `${BRIEF} edited` }, { id: 2, body: PLAN }] });
  await refuses(artifact(), 'blocked', 'was edited after approval');
});

test('a deleted pinned plan is blocked', async () => {
  reset({ comments: [{ id: 1, body: BRIEF }] });
  await refuses(artifact(), 'blocked', 'no longer on issue #88');
});

test('spec:approved removed from the issue is blocked', async () => {
  reset({ labels: ['factory:in-pr'] });
  await refuses(artifact(), 'blocked', 'issue #88 no longer carries spec:approved');
});

test('a run that completed is refused before any GitHub call', async () => {
  reset();
  const r = await republish(artifact({ run: { outcome: 'completed', run_id: 123 } }));
  assert.equal(r.status, 1);
  assert.match(r.stderr, /republish refused: completed/);
  assert.equal(requests.length, 0);
});

// The publish tests share one origin: each starts from an origin with no factory/issue-88 branch.
const remoteBranch = () => sh(repo, 'ls-remote', 'origin', 'refs/heads/factory/issue-88');
const dropRemoteBranch = () => { sh(origin, 'update-ref', '-d', 'refs/heads/factory/issue-88'); sh(repo, 'update-ref', '-d', 'refs/remotes/origin/factory/issue-88', ''); };
const posts = (url) => requests.filter((q) => q.method === 'POST' && q.url === url);
// Every write to the start comment, in order: the claim first, then the final marker (and any retry of it).
const startPatches = () => requests.filter((q) => q.method === 'PATCH' && q.url === '/repos/o/r/issues/comments/11');
const claimFor = (at, job = '9') => `<!-- skid-factory:republishing run=123 by=octocat at=${at} job=${job} -->`;
const minutesAgo = (min) => new Date(Date.now() - min * 60 * 1000).toISOString();

test('a branch that changes workflow files is refused before any write, dry-run or not, without the switch', async () => {
  reset(); dropRemoteBranch();
  const out = artifact({ bundle: 'wf.bundle' });
  await refuses(out, 'permission_denied', 'changes .github/workflows/x.yml');
  const dry = await republish(out, { dry: true });
  assert.equal(dry.status, 1, dry.stderr);
  assert.match(dry.stderr, /republish refused: permission_denied/);
  noWrites();
  assert.equal(remoteBranch(), '', 'nothing was pushed');
});

test('with FACTORY_CAN_WRITE_WORKFLOWS=true the same workflow change publishes', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact({ bundle: 'wf.bundle' }), { env: { FACTORY_CAN_WRITE_WORKFLOWS: 'true' } });
  assert.equal(r.status, 0, r.stderr);
  assert.equal(posts('/repos/o/r/pulls').length, 1);
});

test('a republish publishes once: one PR, no model call, a republish record, the original record left alone', async () => {
  reset(); dropRemoteBranch();
  const out = artifact();
  const r = await republish(out);
  assert.equal(r.status, 0, r.stderr);
  assert.doesNotMatch(r.stderr, /scorecard not updated|start comment not updated/);
  assert.equal(posts('/repos/o/r/pulls').length, 1);
  const rec = JSON.parse(readFileSync(join(out, 'republish', 'run.json'), 'utf8'));
  assert.equal(rec.outcome, 'completed');
  assert.equal(rec.model_calls, 0);
  assert.equal(rec.cost_usd, 0);
  assert.equal(rec.republished_from, 123);
  assert.equal(rec.agent, 'cpp-implementer');
  assert.equal(rec.hop, 2);
  assert.equal(JSON.parse(readFileSync(join(out, 'run.json'), 'utf8')).outcome, 'publication_failed');
  const start = startPatches().at(-1);
  assert.match(JSON.parse(start.body).body, /<!-- skid-factory:republished run=123 -->/);
});

test('running republish twice leaves one PR: the second is refused by the start-comment marker, with no write', async () => {
  reset(); dropRemoteBranch();
  assert.equal((await republish(artifact())).status, 0);
  assert.equal(posts('/repos/o/r/pulls').length, 1);
  api.startBody = JSON.parse(startPatches().at(-1).body).body;
  await refuses(artifact(), 'completed', 'run 123 was already republished');
});

test('--dry-run publishes nothing: no write to GitHub and no branch on the remote', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact(), { dry: true });
  assert.equal(r.status, 0, r.stderr);
  noWrites();
  assert.equal(remoteBranch(), '');
});

test('a preserved run without run.json is refused: its publish outcome is unknown', async () => {
  reset();
  await refuses(artifact({ run: null }), 'validation_failed', 'the run kept no run.json');
});

// --- Coverage added for the review: a moved PR head, round and hop kept, no label or merge, no claude run,
// --- the scorecard entry, and an open PR updated rather than duplicated.

const prWake = (headSha = PR_HEAD) => ({ ...wake, subject: { type: 'pr', number: 97, headRef: 'factory/issue-88', headSha } });

test('a pull request whose head moved since the run started is stale, with no write', async () => {
  reset({ liveHead: 'b'.repeat(40) });
  await refuses(artifact({ wakeOf: prWake() }), 'stale', 'pull request #97 moved from aaaaaaaaaaaa to bbbbbbbbbbbb while the agent ran');
});

test('a pull request whose head still matches the run passes the stale check', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact({ wakeOf: prWake() }), { dry: true });
  assert.equal(r.status, 0, r.stderr);
  assert.equal(JSON.parse(r.stdout).branch, 'factory/issue-88');
  noWrites();
});

test('a republish keeps the run\'s hop and round: the PR, the start comment and the record all carry them', async () => {
  reset(); dropRemoteBranch();
  const out = artifact({ wakeOf: { ...wake, round: 2 } });
  const r = await republish(out);
  assert.equal(r.status, 0, r.stderr);
  const marker = '<!-- skid-factory:hop=2 agent=cpp-implementer round=2 -->';
  const [pr] = posts('/repos/o/r/pulls');
  assert.ok(JSON.parse(pr.body).body.includes(marker), 'the PR body carries the hop marker with the round');
  const start = startPatches().at(-1);
  assert.ok(JSON.parse(start.body).body.includes(marker), 'the start comment carries the same marker');
  const rec = JSON.parse(readFileSync(join(out, 'republish', 'run.json'), 'utf8'));
  assert.equal(rec.hop, 2, 'the hop is not incremented');
});

test('a republish never adds spec:approved and never merges', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact());
  assert.equal(r.status, 0, r.stderr);
  const labelPosts = requests.filter((q) => q.method === 'POST' && /\/issues\/\d+\/labels$/.test(q.url));
  for (const q of labelPosts) assert.doesNotMatch(q.body, /spec:approved/, `labels written: ${q.body}`);
  assert.equal(requests.filter((q) => /merge/i.test(q.url)).length, 0, 'no merge request');
  assert.equal(requests.filter((q) => q.method === 'PUT').length, 0, 'no PUT (merge and similar)');
});

test('a republish never runs claude: a claude shim on PATH and in CLAUDE_BIN is never called', async () => {
  reset(); dropRemoteBranch();
  const shimDir = mkdtempSync(join(sandbox, 'shim-'));
  const marker = join(shimDir, 'called');
  const shim = join(shimDir, 'claude');
  writeFileSync(shim, `#!/bin/sh\necho called >> "${marker}"\nexit 99\n`);
  chmodSync(shim, 0o755);
  const r = await republish(artifact(), { env: { CLAUDE_BIN: shim, PATH: `${shimDir}${delimiter}${process.env.PATH}` } });
  assert.equal(r.status, 0, r.stderr);
  assert.equal(existsSync(marker), false, 'republish ran claude');
});

test('the republish adds its own run to the scorecard; the original publication_failed entry is left as it was', async () => {
  const seed = '<!-- skid-factory:scorecard {"v":1,"runs":[{"key":"123:1:cpp-implementer:2","agent":"cpp-implementer","hop":2,"outcome":"publication_failed","calls":3,"cost":0.42}],"threads":[]} -->';
  reset({ comments: [...goodComments, { id: 500, user: { login: BOT, type: 'Bot' }, body: `**Scorecard**\n\n${seed}` }] });
  dropRemoteBranch();
  const r = await republish(artifact(), { env: { GITHUB_RUN_ID: '999' } });
  assert.equal(r.status, 0, r.stderr);
  assert.doesNotMatch(r.stderr, /scorecard not updated/);
  const cardWrites = requests.filter((q) => q.method === 'PATCH' && q.url === '/repos/o/r/issues/comments/500');
  assert.ok(cardWrites.length >= 1, 'the existing card is updated, not replaced');
  assert.ok(posts('/repos/o/r/issues/88/comments').every((p) => !p.body.includes('skid-factory:scorecard')), 'no second card');
  const ledger = JSON.parse(/<!-- skid-factory:scorecard (\{[\s\S]*?\}) -->/.exec(JSON.parse(cardWrites.at(-1).body).body)[1]);
  assert.equal(ledger.runs.length, 2);
  assert.deepEqual(ledger.runs.find((x) => x.key === '123:1:cpp-implementer:2'), { key: '123:1:cpp-implementer:2', agent: 'cpp-implementer', hop: 2, outcome: 'publication_failed', calls: 3, cost: 0.42 });
  const rep = ledger.runs.find((x) => x.key === '999:1:cpp-implementer:2');
  assert.ok(rep, 'the republish has its own entry');
  assert.equal(rep.republished_from, 123);
  assert.equal(rep.outcome, 'completed');
  assert.equal(rep.calls, 0);
  assert.equal(rep.cost, 0);
});

test('a republish whose PR is already open adds a comment to that PR instead of opening a second one', async () => {
  reset({ prExists: true, openPrs: [{ number: 97, html_url: 'https://example.test/pull/97', body: '' }] });
  dropRemoteBranch();
  const r = await republish(artifact());
  assert.equal(r.status, 0, r.stderr);
  assert.equal(posts('/repos/o/r/pulls').length, 1, 'one attempt to open; GitHub refused it as a duplicate');
  assert.equal(posts('/repos/o/r/issues/97/comments').length, 1, 'the body goes to the open PR');
  assert.ok(posts('/repos/o/r/issues/88/comments').some((p) => JSON.parse(p.body).body === 'Pull request #97 updated.'));
});

// --- The claim: written before anything is pushed or posted, read by the next run, resumed only once stale.

test('the claim is written before the branch is pushed and before any effect is posted', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact());
  assert.equal(r.status, 0, r.stderr);
  const claim = startPatches()[0];
  assert.match(JSON.parse(claim.body).body, /<!-- skid-factory:republishing run=123 by=octocat at=\S+ job=local -->/);
  assert.equal(remoteAtClaim, false, 'the branch was not on origin when the claim went in');
  const firstWrite = requests.findIndex((q) => q.method !== 'GET' && q.url !== '/graphql');
  assert.equal(requests[firstWrite], claim, 'the claim is the first write');
  assert.notEqual(remoteBranch(), '', 'the branch was pushed after the claim');
});

test('a claim that cannot be written stops the republish: nothing is pushed or posted', async () => {
  reset({ failClaim: true }); dropRemoteBranch();
  const r = await republish(artifact());
  assert.equal(r.status, 1, r.stderr);
  assert.match(r.stderr, /republish refused: publication_failed: the republish claim could not be written/);
  const writes = requests.filter((q) => q.method !== 'GET' && q.url !== '/graphql');
  assert.equal(writes.length, 1, 'the failed claim is the only write attempted');
  assert.equal(writes[0].method, 'PATCH');
  assert.equal(remoteBranch(), '', 'nothing was pushed');
});

test('a final write that fails three times leaves the claim behind, so the next run is refused as in progress', async () => {
  reset({ failFinal: 3 }); dropRemoteBranch();
  const first = await republish(artifact());
  assert.equal(first.status, 0, first.stderr);
  assert.match(first.stderr, /start comment not updated \(attempt 3 of 3\)/);
  assert.match(first.stderr, /the claim stays on the start comment/);
  assert.equal(posts('/repos/o/r/pulls').length, 1, 'the publish itself went out');
  await refuses(artifact(), 'blocked', 'is being republished by octocat');
});

test('a final write that fails twice then lands is retried and the run completes', async () => {
  reset({ failFinal: 2 }); dropRemoteBranch();
  const r = await republish(artifact());
  assert.equal(r.status, 0, r.stderr);
  assert.doesNotMatch(r.stderr, /attempt 3 of 3/);
  assert.equal(startPatches().filter((q) => q.body.includes('republished run=123')).length, 3, 'two failures, then the write that landed');
  assert.match(api.startBody, /<!-- skid-factory:republished run=123 -->/);
});

test('a claim left by a crash that is still fresh refuses the next run with a named reason and no write', async () => {
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(5))}` }); dropRemoteBranch();
  await refuses(artifact(), 'blocked', 'is being republished by octocat \\(job 9');
  assert.equal(remoteBranch(), '', 'nothing was pushed');
});

test('a stale claim refuses a plain re-run and names the resume switch, with no write', async () => {
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(31))}` }); dropRemoteBranch();
  await refuses(artifact(), 'blocked', 'republish_resume=true');
  assert.equal(remoteBranch(), '', 'nothing was pushed');
});

test('--dry-run reports the claim state and writes nothing, even while a claim is fresh', async () => {
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(5))}` }); dropRemoteBranch();
  const r = await republish(artifact(), { dry: true });
  assert.equal(r.status, 0, r.stderr);
  assert.equal(JSON.parse(r.stdout).marker_state, 'in_progress');
  noWrites();
  reset(); dropRemoteBranch();
  const none = await republish(artifact(), { dry: true });
  assert.equal(JSON.parse(none.stdout).marker_state, 'none');
});

test('--resume on a stale claim reuses the open pull request instead of opening a second one', async () => {
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(31))}`, prExists: true, openPrs: [{ number: 97, html_url: 'https://example.test/pull/97', body: '' }] });
  dropRemoteBranch();
  const r = await republish(artifact(), { resume: true });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /--resume: skipped createPr \(an open pull request for the head already exists\)/);
  assert.equal(posts('/repos/o/r/pulls').length, 0, 'no create attempt');
  assert.match(api.startBody, /PR #97/);
  assert.match(api.startBody, /<!-- skid-factory:republished run=123 -->/);
});

test('--resume on a stale claim skips a comment that already landed, by its effect tag', async () => {
  // A part-PR (closes: false) whose body still has a closing keyword plans a comment effect.
  const out = artifact({ res: { ...result, closes: false, body_markdown: 'B\n\nCloses #88' } });
  reset(); dropRemoteBranch();
  const plan = JSON.parse((await republish(out, { dry: true })).stdout);
  const landed = plan.effects.find((e) => e.op === 'comment');
  assert.ok(landed, 'the plan has a comment effect');
  const tag = /<!-- skid-factory:republish-effect run=123 i=\d+ -->/.exec(landed.body)[0];
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(31))}`, posted: [{ id: 900, body: `an earlier post\n\n${tag}`, user: { login: BOT, type: 'Bot' } }] });
  dropRemoteBranch();
  const r = await republish(out, { resume: true });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /--resume: skipped comment \(the comment is already posted\)/);
  const again = posts('/repos/o/r/issues/88/comments').filter((p) => p.body.includes(tag));
  assert.equal(again.length, 0, 'the landed comment is not posted twice');
  assert.equal(posts('/repos/o/r/pulls').length, 1, 'the pull request, which did not land, is still opened');
});

test('--resume finds a landed comment past the first 100 comments of a busy thread', async () => {
  const out = artifact({ res: { ...result, closes: false, body_markdown: 'B\n\nCloses #88' } });
  reset(); dropRemoteBranch();
  const plan = JSON.parse((await republish(out, { dry: true })).stdout);
  const landed = plan.effects.find((e) => e.op === 'comment');
  assert.ok(landed, 'the plan has a comment effect');
  const tag = /<!-- skid-factory:republish-effect run=123 i=\d+ -->/.exec(landed.body)[0];
  // 2 pinned comments + 120 others, then the earlier attempt's post: the tagged comment is the 123rd, on page 2.
  const filler = Array.from({ length: 120 }, (_, i) => ({ id: 2000 + i, body: `discussion ${i}`, user: { login: 'someone', type: 'User' } }));
  reset({
    startBody: `Start text\n\n${claimFor(minutesAgo(31))}`,
    comments: [...goodComments, ...filler],
    posted: [{ id: 900, body: `an earlier post\n\n${tag}`, user: { login: BOT, type: 'Bot' } }],
  });
  dropRemoteBranch();
  const r = await republish(out, { resume: true });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /--resume: skipped comment \(the comment is already posted\)/);
  const again = posts('/repos/o/r/issues/88/comments').filter((p) => p.body.includes(tag));
  assert.equal(again.length, 0, 'the comment on page 2 is found, so it is not posted again');
  assert.equal(posts('/repos/o/r/pulls').length, 1, 'the pull request, which did not land, is still opened');
});

test('--resume with no claim is ignored, with a note, and the run publishes as a first run', async () => {
  reset(); dropRemoteBranch();
  const r = await republish(artifact(), { resume: true });
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /--resume ignored: run 123 has no republish claim/);
  assert.equal(posts('/repos/o/r/pulls').length, 1);
});

test('--resume on a fresh claim does not override it: the run is still refused as in progress, with no write', async () => {
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(5))}` }); dropRemoteBranch();
  const r = await republish(artifact(), { resume: true });
  assert.equal(r.status, 1, r.stderr);
  assert.match(r.stderr, /republish refused: blocked: .*is being republished/);
  noWrites();
  assert.equal(remoteBranch(), '', 'nothing was pushed');
});

test('--resume on a stale claim posts a comment that is missing exactly once', async () => {
  const out = artifact({ res: { ...result, closes: false, body_markdown: 'B\n\nCloses #88' } });
  reset({ startBody: `Start text\n\n${claimFor(minutesAgo(31))}` }); dropRemoteBranch();
  const r = await republish(out, { resume: true });
  assert.equal(r.status, 0, r.stderr);
  const tagged = posts('/repos/o/r/issues/88/comments').filter((p) => /republish-effect run=123 i=\d+/.test(p.body));
  assert.equal(tagged.length, 1, 'the missing comment is posted once, with its tag');
});
