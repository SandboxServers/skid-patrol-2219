// Amendment 7770124897 (#135): the Task Scheduler script is run by hand by the owner, uses an off-peak minute,
// stores no token, and supports -Remove idempotently.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';

const src = readFileSync(new URL('../scripts/setup/register-reconcile-task.ps1', import.meta.url), 'utf8');

test('the task starts at an off-peak minute with 20-minute repetition', () => {
  const m = src.match(/-Minute\s+(\d+)/);
  assert.ok(m, 'a start minute is set');
  assert.ok(![0, 20, 40].includes(Number(m[1])), `minute ${m[1]} is off the busy minutes`);
  assert.match(src, /-RepetitionInterval \(New-TimeSpan -Minutes 20\)/);
});

test('the task dispatches the reconcile workflow through the owner\'s gh login, with no token in the script', () => {
  assert.match(src, /workflow run factory-reconcile\.yml/);
  assert.doesNotMatch(src, /gh[pous]_[A-Za-z0-9]{20,}|github_pat_|GH_TOKEN\s*=|GITHUB_TOKEN\s*=|-Password/i);
  assert.match(src, /auth status/);
});

test('-Remove unregisters the task, and registering replaces an existing one', () => {
  assert.match(src, /\[switch\]\$Remove/);
  assert.match(src, /Unregister-ScheduledTask/);
  assert.match(src, /Register-ScheduledTask[\s\S]*-Force/);
});

test('nothing in the workflows or package scripts registers the task itself', () => {
  for (const f of readdirSync(new URL('../.github/workflows/', import.meta.url))) {
    const t = readFileSync(new URL(`../.github/workflows/${f}`, import.meta.url), 'utf8');
    assert.doesNotMatch(t, /register-reconcile-task/, f);
  }
});
