import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { spawnSync } from 'node:child_process';

const SCRIPT = resolve('factory/check-subcommands.mjs');
const cli = (names) => `const COMMANDS = {\n${names.map((n) => `  ${n}: () => 0,`).join('\n')}\n};\n`;
const wf = (sub) => `jobs:\n  a:\n    steps:\n      - run: node factory/cli.mjs ${sub}\n`;

function git(cwd, ...a) {
  const r = spawnSync('git', ['-c', 'user.email=t@t', '-c', 'user.name=t', ...a], { cwd, encoding: 'utf8' });
  assert.equal(r.status, 0, r.stderr);
  return r.stdout.trim();
}

/** A repo whose base has `apply`, and whose head adds `prune` called from a changed workflow. */
function repo(body) {
  const dir = mkdtempSync(join(tmpdir(), 'subcheck-'));
  git(dir, 'init', '-q');
  mkdirSync(join(dir, 'factory'));
  mkdirSync(join(dir, '.github/workflows'), { recursive: true });
  writeFileSync(join(dir, 'factory/cli.mjs'), cli(['apply']));
  writeFileSync(join(dir, '.github/workflows/w.yml'), wf('apply'));
  git(dir, 'add', '-A'); git(dir, 'commit', '-qm', 'base');
  const base = git(dir, 'rev-parse', 'HEAD');
  writeFileSync(join(dir, 'factory/cli.mjs'), cli(['apply', 'prune']));
  writeFileSync(join(dir, '.github/workflows/w.yml'), wf('prune'));
  git(dir, 'add', '-A'); git(dir, 'commit', '-qm', 'head');
  const event = join(dir, 'event.json');
  writeFileSync(event, JSON.stringify({ pull_request: { body } }));
  return { dir, base, event };
}

function run({ dir, base, event }) {
  return spawnSync('node', [SCRIPT, '--base', base, '--event', event], { cwd: dir, encoding: 'utf8' });
}

test('script: a workflow PR adding a subcommand fails without the line and prints the line to add', () => {
  const r = run(repo('Adds prune.'));
  assert.equal(r.status, 1);
  assert.match(r.stderr, /New CLI subcommands: prune/);
  assert.match(r.stderr, /prune \(\.github\/workflows\/w\.yml:4\)/);
});

test('script: the same PR passes once the body carries the line', () => {
  const r = run(repo('Adds prune.\n\nNew CLI subcommands: prune\n'));
  assert.equal(r.status, 0, r.stderr);
});

test('script: a null PR body counts as no line', () => {
  const x = repo('');
  writeFileSync(x.event, JSON.stringify({ pull_request: { body: null } }));
  assert.equal(run(x).status, 1);
});

test('script: a base commit that is not in the checkout is an error, not a pass', () => {
  const x = repo('New CLI subcommands: prune');
  const r = run({ ...x, base: 'f'.repeat(40) });
  assert.equal(r.status, 1);
  assert.match(r.stderr, /not in the checkout/);
});

test('docs/factory.md states the skip and the description rule', () => {
  const d = readFileSync('docs/factory.md', 'utf8');
  assert.match(d, /New CLI subcommands:/);
  assert.match(d, /Finalize skipped/);
});
