// The republish job's shape in factory.yml: human-only, gated on its input, least privilege, no inputs in run: blocks.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const yml = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');

function republishJob() {
  const start = yml.indexOf('\n  republish:\n');
  assert.ok(start > 0, 'republish job exists');
  const end = yml.indexOf('\n  apply:\n', start);
  return yml.slice(start, end);
}

/** Every `run:` block's body, so the checks can see what the shell actually receives. */
function runBlocks(text) {
  const blocks = [];
  const lines = text.split('\n');
  for (let i = 0; i < lines.length; i++) {
    const m = /^(\s*)(- )?run: \|/.exec(lines[i]);
    if (!m) continue;
    const indent = m[1].length + (m[2] ? 2 : 0);
    const body = [];
    for (let j = i + 1; j < lines.length && (lines[j].trim() === '' || lines[j].search(/\S/) > indent); j++) body.push(lines[j]);
    blocks.push(body.join('\n'));
  }
  return blocks;
}

test('workflow_dispatch takes the republish inputs, with empty defaults', () => {
  assert.match(yml, /workflow_dispatch:\n    inputs:\n      republish_run:\n[\s\S]*?default: ''\n      agent:\n/);
});

test('the republish job runs only for a dispatch that names a run', () => {
  assert.match(republishJob(), /if: github\.event_name == 'workflow_dispatch' && inputs\.republish_run != ''/);
});

test('the republish job grants only what a republish needs, per job', () => {
  const job = republishJob();
  assert.match(job, /permissions:\n      actions: read/);
  assert.doesNotMatch(job, /permissions: write-all/);
  assert.match(yml.slice(0, yml.indexOf('\n  route:\n')), /^permissions: \{\}$/m);
});

test('the republish job is serialized per run, never cancelled', () => {
  const job = republishJob();
  assert.match(job, /concurrency:\n      group: factory-republish-\$\{\{ inputs\.republish_run \}\}\n      cancel-in-progress: false/);
});

test('no inputs or event fields reach a run: block directly', () => {
  for (const block of runBlocks(republishJob())) {
    assert.doesNotMatch(block, /\$\{\{/, block);
  }
});

test('the republish job checks out the default branch only', () => {
  const job = republishJob();
  assert.match(job, /ref: \$\{\{ github\.event\.repository\.default_branch \}\}/);
  assert.match(job, /persist-credentials: false/);
});

test('the republish job never wakes an agent or merges', () => {
  const job = republishJob();
  assert.doesNotMatch(job, /cli\.mjs route|cli\.mjs run|merge/);
  assert.doesNotMatch(job, /spec:approved/);
});

test('workflow_dispatch takes a boolean republish_resume, off by default', () => {
  assert.match(yml, /republish_resume:\n\s+description: '[^']*'\n\s+type: boolean\n\s+default: false/);
});

test('the republish job has a 15-minute cap, under the 30-minute claim window', () => {
  assert.match(republishJob(), /\n    timeout-minutes: 15\n/);
});

test('republish_resume reaches the CLI through env, never through the run block', () => {
  const job = republishJob();
  assert.match(job, /\n          RESUME: \$\{\{ inputs\.republish_resume \}\}\n/);
  assert.match(job, /if \[ "\$RESUME" = "true" \]; then resume_args=\(--resume\); fi/);
});
