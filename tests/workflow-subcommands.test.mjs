import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { COMMANDS } from '../factory/cli.mjs';
import { commandNames, workflowCalls, missingCalls } from '../factory/lib/subcommands.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const cliSource = readFileSync(join(ROOT, 'factory/cli.mjs'), 'utf8');
const workflowDir = join(ROOT, '.github/workflows');
const workflows = readdirSync(workflowDir).filter((f) => /\.ya?ml$/.test(f)).sort()
  .map((f) => ({ file: `.github/workflows/${f}`, text: readFileSync(join(workflowDir, f), 'utf8') }));

test('the subcommand names read from cli.mjs source match the COMMANDS table it exports', () => {
  assert.deepEqual(commandNames(cliSource), Object.keys(COMMANDS));
});

test('every subcommand a workflow calls exists in cli.mjs on this branch', () => {
  const missing = missingCalls(workflows, Object.keys(COMMANDS));
  const named = missing.map((m) => `${m.file}:${m.line} calls "${m.sub}", which cli.mjs does not list`);
  assert.deepEqual(named, [], 'a workflow calls a subcommand cli.mjs lacks');
});

test('the workflows call at least the subcommands we know they use, so the scan is not empty', () => {
  const called = new Set(workflows.flatMap((w) => workflowCalls(w.text).map((c) => c.sub)));
  for (const sub of ['route', 'run', 'bundle', 'push', 'apply', 'finalize', 'scope', 'dispatch']) assert.ok(called.has(sub), `${sub} is called`);
});

test('the pwsh lane calls are read too (they spell the call the same way)', () => {
  const pwshCall = 'node factory/cli.mjs run --wake "$env:WAKE" --out out/result.json --max-turns 150';
  assert.deepEqual(workflowCalls(`      - run: ${pwshCall}\n`), [{ sub: 'run', line: 1 }]);
});

test('a fixture workflow that calls a missing subcommand fails the check, naming the file, line and subcommand', () => {
  const fixture = [
    'name: fixture',
    'jobs:',
    '  a:',
    '    steps:',
    '      - run: node factory/cli.mjs route',
    '      - run: node factory/cli.mjs finalise --out out',
    '',
  ].join('\n');
  const missing = missingCalls([{ file: '.github/workflows/fixture.yml', text: fixture }], Object.keys(COMMANDS));
  assert.deepEqual(missing, [{ file: '.github/workflows/fixture.yml', line: 6, sub: 'finalise' }]);
});

test('an alias that stays in the table is still found, so finish passes', () => {
  assert.ok('finish' in COMMANDS);
  const missing = missingCalls([{ file: 'x.yml', text: 'node factory/cli.mjs finish --out out' }], Object.keys(COMMANDS));
  assert.deepEqual(missing, []);
});
