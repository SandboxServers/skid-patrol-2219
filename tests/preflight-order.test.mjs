// The preflight order in .github/workflows/factory.yml (#198): tooling, resolve manifest, Lore sync, validate, then the
// agent. Read from the workflow text, so the order is checked without running Actions.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const wf = readFileSync(join(root, '.github/workflows/factory.yml'), 'utf8');

// A job's text: from its two-space header to the next job header.
function jobText(name) {
  const header = new RegExp(`^  ${name}:\\s*$`, 'm');
  const m = header.exec(wf);
  assert.ok(m, `factory.yml has the ${name} job`);
  const rest = wf.slice(m.index + m[0].length);
  const next = /^  [a-z][a-z0-9-]*:\s*$/m.exec(rest);
  return wf.slice(m.index, next ? m.index + m[0].length + next.index : wf.length);
}

// The step names of a job, in order.
function stepNames(job) {
  return [...job.matchAll(/^      - name: (.+)$/gm)].map((m) => m[1].trim());
}

const STRICT = 'agent-windows';
const HOSTED = 'agent-hosted';
const ORDER = [
  'Preflight (runner health)',
  'Resolve manifest',
  'Lore content',
  'Validate Lore',
  'Mark start',
  'Run agent (read-only token)',
];

test('preflight order (#198): the strict job runs tooling, resolve manifest, Lore sync, validate, then the agent', () => {
  const names = stepNames(jobText(STRICT));
  let last = -1;
  for (const step of ORDER) {
    const at = names.indexOf(step);
    assert.ok(at >= 0, `the strict job has the "${step}" step`);
    assert.ok(at > last, `"${step}" comes after the step before it`);
    last = at;
  }
});

test('preflight order (#198): the first preflight is the tooling stage, and so is the re-check after a clean', () => {
  const job = jobText(STRICT);
  const first = job.slice(job.indexOf('- name: Preflight (runner health)'), job.indexOf('- name: Clean a corrupt checkout'));
  assert.match(first, /Stage\s*=\s*'tooling'/, 'the runner-health preflight runs the tooling stage');
  assert.doesNotMatch(first, /Stage\s*=\s*'validate'/);
  const recheck = job.slice(job.indexOf('- name: Re-check after the clean'), job.indexOf('- name: Classify a failed preflight'));
  assert.match(recheck, /Stage\s*=\s*'tooling'/, 'the re-check after the clean runs the tooling stage');
});

test('preflight order (#198): the validate stage is the only place the Lore asset check runs, and it runs after the sync', () => {
  const job = jobText(STRICT);
  const validate = job.slice(job.indexOf('- name: Validate Lore'), job.indexOf('- name: Classify a failed Lore validation'));
  assert.match(validate, /Stage\s*=\s*'validate'/);
  assert.match(validate, /continue-on-error: true/, 'the classify step decides the failure, as for the preflight');
  const tooling = job.slice(job.indexOf('- name: Preflight (runner health)'), job.indexOf('- name: Resolve manifest'));
  assert.doesNotMatch(tooling, /Stage\s*=\s*'validate'/, 'the tooling preflight never checks Lore assets');
});

test('preflight order (#198): the hosted lane has no Lore step, and the Lore steps are in the strict job', () => {
  const hosted = jobText(HOSTED);
  assert.doesNotMatch(hosted, /Lore|sync-content|Validate Lore|Resolve manifest|lore-manifest/, 'the hosted job does not touch Lore');
  const strict = jobText(STRICT);
  for (const step of ['Resolve manifest', 'Lore content', 'Validate Lore']) {
    assert.ok(stepNames(strict).includes(step), `the strict job has "${step}"`);
  }
});

test('preflight order (#198): the Lore steps share the agent job, so a Lore failure stops before the model call', () => {
  const job = jobText(STRICT);
  const start = job.indexOf('- name: Resolve manifest');
  const agent = job.indexOf('- name: Run agent (read-only token)');
  assert.ok(start > 0 && agent > start);
  assert.doesNotMatch(job.slice(start, agent), /^  [a-z][a-z0-9-]*:\s*$/m, 'no job boundary between the manifest and the agent');
});
