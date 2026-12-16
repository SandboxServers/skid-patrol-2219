import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');

/** The apply job's text, from its header to the next top-level job (or the end of the file). */
function applyJob() {
  const start = wf.indexOf('\n  apply:\n');
  assert.ok(start > 0, 'the apply job exists');
  const rest = wf.slice(start + 1);
  const next = rest.slice(1).search(/\n {2}[a-z][a-z-]*:\n/);
  return next < 0 ? rest : rest.slice(0, next + 1);
}

test('the finalize step runs always and only the preserved upload follows it', () => {
  const job = applyJob();
  const steps = job.split(/\n {6}- /).slice(1);
  const last = steps[steps.length - 1];
  const upload = steps.findIndex((s) => /factory-\$\{\{ matrix\.wake\.agent \}\}-preserved/.test(s));
  const finalize = steps.findIndex((s) => /id: finalize/.test(s));
  assert.ok(finalize >= 0, 'a step with id finalize exists');
  assert.equal(finalize, upload - 1, 'the upload step follows finalize directly');
  assert.match(steps[finalize], /if: always\(\)/);
  assert.match(steps[finalize], /node factory\/cli\.mjs finalize --wake "\$WAKE" --out out/);
  assert.doesNotMatch(job, /node factory\/cli\.mjs finish\b/, 'finish is no longer run by the workflow');
  assert.match(last, /factory-\$\{\{ matrix\.wake\.agent \}\}-preserved/);
});

test('the finalize step gets the step outcomes as env, not interpolated into run', () => {
  const job = applyJob();
  const finalize = job.split(/\n {6}- /).find((s) => /id: finalize/.test(s));
  assert.match(finalize, /PUSH_OUTCOME: \$\{\{ steps\.push\.outcome \}\}/);
  assert.match(finalize, /APPLY_OUTCOME: \$\{\{ steps\.apply\.outcome \}\}/);
  assert.match(finalize, /JOB_STATUS: \$\{\{ job\.status \}\}/);
  const runLines = finalize.split('\n').filter((l) => /^ {8}run:/.test(l) || /node factory/.test(l));
  for (const l of runLines) assert.doesNotMatch(l, /\$\{\{/, `no expression in run: ${l.trim()}`);
});

test('the preserved artifact is uploaded only when the finalizer asks, for 30 days, with exactly the recorded files', () => {
  const job = applyJob();
  const step = job.split(/\n {6}- /).find((s) => /-preserved/.test(s));
  assert.ok(step, 'the preserved upload step exists');
  assert.match(step, /uses: actions\/upload-artifact@v4/);
  assert.match(step, /if: always\(\) && steps\.finalize\.outputs\.preserve == 'true'/);
  assert.match(step, /retention-days: 30/);
  const files = [...step.matchAll(/out\/([\w.-]+)/g)].map((m) => m[1]);
  assert.deepEqual(files.sort(), ['base.json', 'branch.bundle', 'failure.json', 'pins.json', 'result.json', 'run.json', 'wake.json']);
  assert.doesNotMatch(step, /transcript/, 'the transcript never goes in the preserved artifact');
});

test('workflow permissions stay default-deny at the top, and the apply job grants only what it writes', () => {
  assert.match(wf, /^permissions: \{\}$/m);
  const job = applyJob();
  assert.match(job, /contents: write/);
  assert.match(job, /statuses: write/);
});
