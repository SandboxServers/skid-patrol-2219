// `republish` pre-flight: each check refuses with a named outcome and makes no GitHub write.
// Runs a copy of factory/ inside a throwaway git repo (so git sees a local origin, never the real one) against a
// stub GitHub API on localhost that records every request.
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, mkdirSync, cpSync, rmSync } from 'node:fs';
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
  sh(repo, 'checkout', 'main');

  server = createServer((req, res) => {
    requests.push({ method: req.method, url: req.url });
    const path = req.url.split('?')[0];
    const send = (code, body) => { res.writeHead(code, { 'content-type': 'application/json' }); res.end(JSON.stringify(body)); };
    if (path === '/repos/o/r/issues/88') return send(200, { title: 't', state: api.state ?? 'open', user: { login: 'h' }, labels: (api.labels ?? ['spec:approved']).map((name) => ({ name })), body: '' });
    if (path === '/repos/o/r/issues/88/comments') return send(200, (api.comments ?? []).map((c) => ({ ...c, user: { login: 'skid-patrol-factory[bot]', type: 'Bot' }, created_at: '2026-01-01T00:00:00Z' })));
    return send(404, { message: `no stub for ${path}` });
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
function artifact({ res = result, bundle = 'good.bundle', pin = pins, run } = {}) {
  const out = join(sandbox, `out${n++}`);
  mkdirSync(out);
  const w = (f, v) => writeFileSync(join(out, f), typeof v === 'string' ? v : JSON.stringify(v));
  w('wake.json', wake); w('result.json', res); w('pins.json', pin); w('base.json', { remote: 'factory/issue-88', tip: null });
  if (run) w('run.json', run);
  if (bundle === 'good.bundle') cpSync(join(sandbox, 'good.bundle'), join(out, 'branch.bundle'));
  else w('branch.bundle', 'not a bundle');
  return out;
}

function republish(out, { dry = false } = {}) {
  requests.length = 0;
  return new Promise((resolveRun) => {
    const p = spawn(process.execPath, [join(repo, 'factory', 'cli.mjs'), 'republish', '--run', '123', '--out', out, ...(dry ? ['--dry-run'] : [])], {
      cwd: repo,
      env: { ...process.env, GITHUB_ACTOR: 'octocat', GH_TOKEN: 'x', GITHUB_REPOSITORY: 'o/r', GITHUB_API_URL: apiUrl, GITHUB_RUN_ID: '', GITHUB_STEP_SUMMARY: '' },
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
