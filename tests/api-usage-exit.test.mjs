import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const lib = fileURLToPath(new URL('../factory/lib/github.mjs', import.meta.url));
const script = `
import { client } from ${JSON.stringify(lib)};
globalThis.fetch = async () => ({ ok: true, status: 200, headers: new Map([['x-ratelimit-remaining', '123'], ['x-ratelimit-limit', '5000']]), text: async () => '{}' });
const gh = client({ token: 't', repo: 'o/r', api: 'http://x' });
for (let i = 1; i <= 3; i++) await gh.req('GET', '/repos/{repo}/issues/' + i + '/comments');
await gh.req('POST', '/repos/{repo}/issues/1/labels');
for (const r of ['a','b','c','d','e','f','g','h']) await gh.req('GET', '/repos/{repo}/' + r);
`;

function run(env) {
  const dir = mkdtempSync(join(tmpdir(), 'api-usage-'));
  const summary = join(dir, 'summary.md');
  const r = spawnSync(process.execPath, ['--input-type=module', '-e', script], {
    cwd: dir, encoding: 'utf8',
    env: { PATH: process.env.PATH, GH_TOKEN: 't', GITHUB_REPOSITORY: 'o/r', GITHUB_STEP_SUMMARY: summary, ...env },
  });
  return { r, summary };
}

test('prints top 8 routes, busiest first, once at exit, and writes the step summary', () => {
  const { r, summary } = run({});
  assert.equal(r.status, 0, r.stderr);
  assert.equal(r.stderr.match(/api-usage:/g).length, 1);
  assert.match(r.stderr, /api-usage: 12 calls, 123\/5000 left/);
  const rows = r.stderr.split('\n').filter((l) => /^ {2}\d+ /.test(l));
  assert.equal(rows.length, 8);
  assert.equal(rows[0], '  3  GET /repos/{repo}/issues/{n}/comments');
  const md = readFileSync(summary, 'utf8');
  assert.match(md, /<details><summary>api-usage: 12 calls/);
  assert.match(md, /3  GET \/repos\/\{repo\}\/issues\/\{n\}\/comments/);
});

test('SKID_API_USAGE=0 prints and writes nothing', () => {
  const { r, summary } = run({ SKID_API_USAGE: '0' });
  assert.equal(r.status, 0, r.stderr);
  assert.doesNotMatch(r.stderr, /api-usage/);
  assert.equal(existsSync(summary), false);
});
