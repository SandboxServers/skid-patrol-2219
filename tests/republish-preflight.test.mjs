// `republish` pre-flight: each check refuses with a named outcome and makes no GitHub write.
// Runs a copy of factory/ inside a throwaway git repo (so git sees a local origin, never the real one) against a
// stub GitHub API on localhost that records every request.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, readFileSync, mkdirSync, cpSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawn, spawnSync } from 'node:child_process';
import { createServer } from 'node:http';
import { createHash } from 'node:crypto';

const REAL = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const sha = (s) => createHash('sha256').update(s).digest('hex');
const BRIEF = 'Design brief body';
const PLAN = 'Module plan body';
const BOT = 'skid-patrol-factory[bot]';   // the stub's bot; the CLI under test is told the same login, not the runner's ambient one

let sandbox; let origin; let repo; let server; let base; let apiUrl;
let api = {};          // what the stub answers, replaced per test
const requests = [];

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
      if (path === '/repos/o/r/issues/88/comments') return send(200, [...(api.comments ?? []), ...(api.posted ?? [])].map((c) => ({ ...c, user: bot, created_at: '2026-01-01T00:00:00Z' })));
      if (path === '/repos/o/r/issues/comments/11') return send(200, { id: 11, body: api.startBody ?? '', user: bot, created_at: '2026-01-01T00:00:00Z' });
      return send(404, { message: `no stub for ${path}` });
    }
    // Writes are recorded and answered, so a publish can finish against the stub.
    if (req.method === 'POST' && path === '/repos/o/r/pulls') return send(201, { number: 97, html_url: 'https://example.test/pull/97', body: '' });
    if (req.method === 'POST' && path === '/repos/o/r/issues/88/comments') {
      const c = { id: 1000 + (api.posted ?? []).length, body: JSON.parse(body || '{}').body ?? '' };
      api.posted = [...(api.posted ?? []), c];
      return send(201, c);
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
function artifact({ res = result, bundle = 'good.bundle', pin = pins, run = { outcome: 'publication_failed', run_id: 123 } } = {}) {
  const out = join(sandbox, `out${n++}`);
  mkdirSync(out);
  const w = (f, v) => writeFileSync(join(out, f), typeof v === 'string' ? v : JSON.stringify(v));
  w('wake.json', wake); w('result.json', res); w('pins.json', pin); w('base.json', { remote: 'factory/issue-88', tip: null });
  if (run) w('run.json', run);
  if (bundle === 'good.bundle' || bundle === 'wf.bundle') cpSync(join(sandbox, bundle), join(out, 'branch.bundle'));
  else w('branch.bundle', 'not a bundle');
  return out;
}

function republish(out, { dry = false, env = {} } = {}) {
  requests.length = 0;
  return new Promise((resolveRun) => {
    const p = spawn(process.execPath, [join(repo, 'factory', 'cli.mjs'), 'republish', '--run', '123', '--out', out, ...(dry ? ['--dry-run'] : [])], {
      cwd: repo,
      env: { ...process.env, FACTORY_BOT_LOGIN: BOT, FACTORY_CAN_WRITE_WORKFLOWS: '', GITHUB_ACTOR: 'octocat', GH_TOKEN: 'x', GITHUB_REPOSITORY: 'o/r', GITHUB_API_URL: apiUrl, GITHUB_RUN_ID: '', GITHUB_STEP_SUMMARY: '', ...env },
    });
    let stdout = ''; let stderr = '';
    p.stdout.on('data', (d) => { stdout += d; });
    p.stderr.on('data', (d) => { stderr += d; });
    p.on('close', (status) => resolveRun({ status, stdout, stderr }));
  });
}

const noWrites = () => assert.deepEqual(requests.filter((r) => r.method !== 'GET'), [], 'a refusal must not write to GitHub');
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
  const start = requests.find((q) => q.method === 'PATCH' && q.url === '/repos/o/r/issues/comments/11');
  assert.match(JSON.parse(start.body).body, /<!-- skid-factory:republished run=123 -->/);
});

test('running republish twice leaves one PR: the second is refused by the start-comment marker, with no write', async () => {
  reset(); dropRemoteBranch();
  assert.equal((await republish(artifact())).status, 0);
  assert.equal(posts('/repos/o/r/pulls').length, 1);
  api.startBody = JSON.parse(requests.find((q) => q.method === 'PATCH').body).body;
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
