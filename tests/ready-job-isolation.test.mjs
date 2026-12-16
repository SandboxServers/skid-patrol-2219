// #102: the ready ping moved to its own job, so a burst of applies on one PR keeps every other effect.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { cmdReady } from '../factory/cli.mjs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
const cli = readFileSync(new URL('../factory/cli.mjs', import.meta.url), 'utf8');

function job(name) {
  const start = wf.indexOf(`\n  ${name}:\n`);
  assert.ok(start > 0, `${name} job exists`);
  const rest = wf.slice(start + 1);
  const next = rest.slice(1).search(/\n {2}[a-z][a-z-]*:\n/);
  return next < 0 ? rest : rest.slice(0, next + 1);
}

test('the apply job stays keyed on the agent and does not cancel, so no apply in a burst is dropped', () => {
  const apply = job('apply');
  assert.match(apply.match(/group: (.*)/)[1], /matrix\.wake\.agent/);
  assert.match(apply, /cancel-in-progress: false/);
});

test('the ready job waits for apply so it reads the statuses and comments apply wrote', () => {
  assert.match(job('ready'), /needs: \[route, apply\]/);
});

test('apply no longer runs the readiness check itself', () => {
  assert.doesNotMatch(cli, /await announceIfReady\(gh, (w\.subject\.number|n),/);
});

test('ready command does nothing for a non-PR subject or an agent that sets no ready inputs', async () => {
  const origErr = console.error; console.error = () => {};
  try {
    await cmdReady({ wake: JSON.stringify({ agent: 'code-reviewer', subject: { type: 'issue', number: 3 } }) });
    await cmdReady({ wake: JSON.stringify({ agent: 'triage', subject: { type: 'pr', number: 3 } }) });
    await cmdReady({ wake: JSON.stringify({}) });
  } finally { console.error = origErr; }
});
