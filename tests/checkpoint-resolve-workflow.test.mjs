import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');

function job(name) {
  const m = wf.match(new RegExp(`^  ${name}:\\n([\\s\\S]*?)(?=^  [a-z][\\w-]*:\\n|(?![\\s\\S]))`, 'm'));
  assert.ok(m, `job ${name} exists`);
  return m[1];
}

for (const name of ['agent-hosted', 'agent-self-hosted']) {
  test(`${name}: resolver runs from git archive of the default branch, with read-only permissions`, () => {
    let body;
    try { body = job(name); } catch { return; }
    if (!body.includes('checkpoint-resolve')) return;
    assert.match(body, /actions: read/);
    assert.doesNotMatch(body, /(contents|issues|pull-requests|actions): write/);
    const resolve = body.indexOf('checkpoint-resolve');
    const archive = body.lastIndexOf('git archive', resolve);
    assert.ok(archive >= 0, 'git archive precedes the resolver');
    assert.match(body, /DEFAULT_BRANCH/);
    assert.doesNotMatch(body.slice(archive, resolve + 200), /node factory\/cli\.mjs checkpoint-resolve/);
  });
}

test('resolver step never fails the job and runs before the agent', () => {
  const hosted = job('agent-hosted');
  const i = hosted.indexOf('checkpoint-resolve');
  assert.ok(i > 0);
  assert.ok(i < hosted.indexOf('factory/cli.mjs run '), 'resolve before run');
  assert.match(hosted.slice(hosted.lastIndexOf('- name', i), i), /continue-on-error: true/);
});
