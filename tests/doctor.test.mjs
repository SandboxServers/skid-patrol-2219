// `factory/cli.mjs doctor --issue N` (#203): a read-only report. Nothing here touches GitHub: the fake clients are
// in-process, and the CLI test talks to a local HTTP server that records every request.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { execFile } from 'node:child_process';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { doctorReport, readOnly, renderDoctor, runDoctor, ageText } from '../factory/lib/doctor.mjs';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const cli = join(ROOT, 'factory', 'cli.mjs');
const REPO = 'owner/repo';
const NOW = Date.parse('2026-03-10T12:00:00Z');

// Every field the report must print, in order (acceptance criterion (a)).
const FIELDS = [
  'issue', 'approval', 'approved at', 'pin', 'pinned hashes', 'branch', 'manifest', 'pull request',
  'last run', 'runner', 'slot', 'outcome', 'failed_step', 'class', 'recovery', 'scope', 'human action',
  'last useful progress', 'unreadable',
];

const SHA = 'a'.repeat(64);

/** A facts object as readDoctorFacts returns it, for an issue that was approved and whose last run hit an infra failure. */
function snapshot(over = {}) {
  return {
    issue: { number: 203, title: 'Factory stabilization WP7', labels: ['spec:approved', 'area:factory'] },
    runsRead: true,
    approval: { approvedAt: '2026-03-09T08:00:00Z' },
    pin: {
      id: 4411, at: '2026-03-09T08:00:01Z',
      pin: { brief: { id: 4400, sha256: SHA }, plan: { id: 4401, sha256: 'b'.repeat(64) }, amendments: [{ id: 4500 }] },
    },
    resolve: { ok: true },
    branch: 'factory/issue-203',
    manifest: { state: 'current' },
    pr: { number: 301, headSha: 'c0ffee'.repeat(7).slice(0, 40), branch: 'factory/issue-203' },
    run: {
      agent: 'cpp-implementer', at: '2026-03-10T10:00:00Z', runner: 'win-unreal-2', slot: 'slot-1', outcome: 'failed',
      failed_step: 'build', infra: { class: 'workspace_corrupt', recovery: 'clean', check: 'git status', infra_attempt: 1 },
    },
    progress: { at: '2026-03-10T11:30:00Z', kind: 'commit on head' },
    unreadable: [],
    ...over,
  };
}

/**
 * An in-process GitHub stand-in. `routes` maps "METHOD path" (with `{repo}` already expanded) to a value or a
 * function. Any write (a non-GET request, a paged POST, an upload) throws and is recorded, so a test can prove a
 * command never wrote. `fail` makes every read reject, as an outage would.
 */
function fakeGh({ routes = {}, fail = false } = {}) {
  const calls = [];
  const expand = (p) => String(p).replace('{repo}', REPO);
  const answer = (method, path) => {
    const p = expand(path);
    calls.push({ method, path: p });
    if (method !== 'GET') throw new Error(`write attempted: ${method} ${p}`);
    if (fail) throw new Error(`GET ${p} -> 500: boom`);
    const key = `GET ${p.split('?')[0]}`;
    const hit = Object.keys(routes).find((k) => key === k || key.endsWith(k));
    if (!hit) throw new Error(`GET ${p} -> 404: Not Found`);
    const v = routes[hit];
    return typeof v === 'function' ? v(p) : v;
  };
  return {
    repo: REPO,
    calls,
    req: async (method, path) => answer(method, path),
    paged: async (path) => answer('GET', path),
    gql: async (query) => {
      calls.push({ method: 'GQL', path: String(query).slice(0, 40) });
      if (/\bmutation\b/i.test(query)) throw new Error('write attempted: GraphQL mutation');
      if (fail) throw new Error('gql -> 500: boom');
      return { repository: { pullRequest: { reviewThreads: { nodes: [], pageInfo: { hasNextPage: false, endCursor: null } } } } };
    },
    upload: async () => { calls.push({ method: 'UPLOAD' }); throw new Error('write attempted: upload'); },
  };
}

const HAPPY_ROUTES = {
  'GET /repos/owner/repo/issues/5': { number: 5, title: 'Doctor', state: 'open', labels: [{ name: 'spec:approved' }], body: '', user: { login: 'human' } },
  'GET /repos/owner/repo/issues/5/events': [{ event: 'labeled', label: { name: 'spec:approved' }, created_at: '2026-03-09T08:00:00Z' }],
  'GET /repos/owner/repo/issues/5/comments': [],
  'GET /repos/owner/repo/pulls': [{ number: 9, head: { sha: 'abc123', ref: 'factory/issue-5' } }],
  'GET /repos/owner/repo/contents/lore-manifest.json': { encoding: 'base64', content: Buffer.from(`${JSON.stringify({ lore_revision: 'd'.repeat(64), assets: [] })}\n`).toString('base64') },
  'GET /repos/owner/repo/issues/9/comments': [],
  'GET /repos/owner/repo/commits/abc123': { commit: { committer: { date: '2026-03-10T11:00:00Z' } } },
  'GET /repos/owner/repo/actions/runs': { workflow_runs: [] },
  'GET /repos/owner/repo/issues/5/dependencies/blocked_by': [],
};

test('the report prints every field, in order, from a fixture snapshot (criterion a)', () => {
  const fields = doctorReport(snapshot(), { now: NOW });
  assert.deepEqual(fields.map((f) => f.field), FIELDS);
  const text = renderDoctor(203, fields);
  assert.match(text.split('\n')[0], /^factory doctor: issue #203 \(read-only; no model call; no GitHub writes\)$/);
  for (const name of FIELDS) assert.match(text, new RegExp(`^${name}: `, 'm'), `missing field ${name}`);
});

test('the fixture snapshot shows the approval, pin, last failure and its recovery', () => {
  const text = renderDoctor(203, doctorReport(snapshot(), { now: NOW }));
  assert.match(text, /^approval: approved \(label spec:approved\)$/m);
  assert.match(text, /^pinned hashes: match/m);
  assert.match(text, /^failed_step: build$/m);
  assert.match(text, /^class: workspace_corrupt$/m);
  assert.match(text, /^scope: slot$/m);
  assert.match(text, /^last useful progress: 2026-03-10T11:30:00Z \(commit on head, 30 min ago\)$/m);
});

test('a read that failed is reported as unknown, never as absent', () => {
  const text = renderDoctor(203, doctorReport(snapshot({
    issue: null, pin: null, resolve: null, runsRead: false, run: null, unreadable: ['issue: GET /repos/owner/repo/issues/203 -> 500: boom'],
  }), { now: NOW }));
  assert.match(text, /^approval: unknown \(the issue could not be read\)$/m);
  assert.match(text, /^pin: unknown \(the issue could not be read\)$/m);
  assert.match(text, /^last run: unknown \(the scorecard could not be read\)$/m);
  assert.match(text, /^unreadable: issue: GET/m);
});

test('a write-refusing client refuses writes before they leave the process', async () => {
  const gh = fakeGh({ routes: HAPPY_ROUTES });
  const g = readOnly(gh);
  assert.equal(g.repo, REPO);
  await assert.rejects(() => g.req('POST', '/repos/{repo}/issues/5/comments', { body: 'x' }), /doctor is read-only; refused POST/);
  await assert.rejects(() => g.req('PATCH', '/repos/{repo}/issues/5', {}), /refused PATCH/);
  await assert.rejects(() => g.gql('mutation { addComment { id } }'), /refused a GraphQL mutation/);
  await assert.rejects(() => g.upload(), /refused an upload/);
  // The refused calls never reached the underlying client.
  assert.deepEqual(gh.calls.filter((c) => c.method !== 'GET' && c.method !== 'GQL'), []);
});

test('runDoctor on a healthy issue reads only, and prints the approval and the PR (criterion b)', async () => {
  const gh = fakeGh({ routes: HAPPY_ROUTES });
  const text = await runDoctor({ issue: '5', gh, env: {}, now: NOW });
  assert.match(text, /^approval: approved/m);
  assert.match(text, /^pull request: #9 \(head abc123\)$/m);
  assert.match(text, /^manifest: current$/m);
  assert.match(text, /^unreadable: none$/m);
  const writes = gh.calls.filter((c) => c.method !== 'GET' && c.method !== 'GQL');
  assert.deepEqual(writes, [], 'doctor made a write');
});

test('runDoctor never writes, even when the reads hit a fake that would accept a write (criterion b)', async () => {
  // A client whose every request would succeed, including writes: the proxy must stop them, not the fake.
  const gh = fakeGh({ routes: HAPPY_ROUTES });
  const original = gh.req;
  gh.req = async (method, path) => (method === 'GET' ? original(method, path) : { ok: true });
  await runDoctor({ issue: '5', gh, env: {}, now: NOW });
  assert.equal(gh.calls.filter((c) => c.method !== 'GET' && c.method !== 'GQL').length, 0);
});

test('runDoctor exits with text, not a throw, when every read fails (criterion b and c)', async () => {
  const gh = fakeGh({ fail: true });
  const text = await runDoctor({ issue: '5', gh, env: {}, now: NOW });
  assert.match(text, /^factory doctor: issue #5/);
  assert.match(text, /^issue: unreadable$/m);
  assert.match(text, /^approval: unknown/m);
  assert.match(text, /^unreadable: .*issue: GET .*-> 500: boom/m);
  assert.deepEqual(gh.calls.filter((c) => c.method !== 'GET' && c.method !== 'GQL'), []);
});

test('a missing token is reported in the text rather than thrown', async () => {
  const text = await runDoctor({ issue: '5', gh: () => { throw new Error('GH_TOKEN is not set'); }, env: {}, now: NOW });
  assert.match(text, /^unreadable: doctor: GH_TOKEN is not set$/m);
});

test('a bare --issue (parsed as true) or a non-number prints the usage line', async () => {
  for (const issue of [true, undefined, 'abc', '0', '5x']) {
    const text = await runDoctor({ issue, gh: fakeGh(), env: {}, now: NOW });
    assert.match(text, /^usage: factory\/cli\.mjs doctor --issue <number>/, `issue=${String(issue)}`);
  }
});

test('ageText reports minutes, hours and days, and "just now" for a future time', () => {
  assert.equal(ageText(-5), 'just now');
  assert.equal(ageText(5 * 60000), '5 min');
  assert.equal(ageText(3 * 3600000), '3 h');
  assert.equal(ageText(3 * 86400000), '3 d');
});

test('the CLI exits 0 and prints the report when the API returns 500 for every request (criterion c)', async () => {
  const seen = [];
  const server = createServer((req, res) => {
    seen.push(req.method);
    res.writeHead(500, { 'content-type': 'application/json' });
    res.end(JSON.stringify({ message: 'boom' }));
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const { port } = server.address();
  try {
    const { stdout, code } = await new Promise((resolve) => {
      execFile(process.execPath, [cli, 'doctor', '--issue', '5'], {
        env: { ...process.env, GH_TOKEN: 'test-token', GITHUB_REPOSITORY: REPO, GITHUB_API_URL: `http://127.0.0.1:${port}`, FACTORY_BOT_LOGIN: 'skid-factory[bot]' },
        timeout: 60000,
      }, (err, out) => resolve({ stdout: out, code: err ? err.code ?? 1 : 0 }));
    });
    assert.equal(code, 0, 'doctor must exit 0 when reads fail');
    assert.match(stdout, /^factory doctor: issue #5 \(read-only/m);
    assert.match(stdout, /^approval: unknown/m);
    assert.match(stdout, /^unreadable: /m);
    assert.ok(seen.length > 0, 'the client should have reached the server');
    assert.deepEqual([...new Set(seen)], ['GET'], `non-GET requests seen: ${seen.join(', ')}`);
  } finally {
    server.close();
  }
});

test('check-subcommands sees doctor in the CLI table, and passes when a workflow calls it (criterion c)', async () => {
  const { readFile } = await import('node:fs/promises');
  const { commandNames, checkSubcommands } = await import('../factory/lib/subcommands.mjs');
  const src = await readFile(join(ROOT, 'factory/cli.mjs'), 'utf8');
  assert.ok(commandNames(src).includes('doctor'));
  const { COMMANDS } = await import('../factory/cli.mjs');
  assert.equal(typeof COMMANDS.doctor, 'function');
  // A base that lacks doctor, with a workflow that calls it: head has it, so nothing is missing.
  const base = src.replace(/ doctor: cmdDoctor,/, '');
  assert.ok(!commandNames(base).includes('doctor'));
  const wf = [{ path: '.github/workflows/x.yml', file: 'x.yml', text: 'run: node factory/cli.mjs doctor --issue 1' }];
  const ok = checkSubcommands({ headSource: src, baseSource: base, workflows: wf, body: 'New CLI subcommands: doctor' });
  assert.equal(ok.ok, true, ok.message);
  const bad = checkSubcommands({ headSource: src, baseSource: base, workflows: wf, body: '' });
  assert.equal(bad.ok, false);
  assert.deepEqual(bad.missing, ['doctor']);
  // Once the base has doctor, nothing needs declaring.
  assert.equal(checkSubcommands({ headSource: src, baseSource: src, workflows: wf, body: '' }).ok, true);
});
  assert.equal(ok.ok ?? ok.missing?.length === 0, true, JSON.stringify(ok));
  const bad = checkSubcommands({ headSource: base, baseSource: base, workflows: wf, body: '' });
  assert.notEqual(JSON.stringify(bad), JSON.stringify(ok));
});

test('docs/factory.md documents the doctor subcommand', async () => {
  const { readFile } = await import('node:fs/promises');
  const md = await readFile(join(ROOT, 'docs/factory.md'), 'utf8');
  assert.match(md, /doctor --issue/);
});
