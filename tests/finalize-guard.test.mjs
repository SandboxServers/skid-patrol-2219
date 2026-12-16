// The finalize step's guard, run for real: the step's own `run:` text, under bash -e as GitHub runs it, in a scratch
// folder whose factory/cli.mjs is a stub. The stub mimics the default branch's cli.mjs: the old form (no --commands,
// an unknown subcommand exits 64 with the usage line) and the new one (--commands prints the names).
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, writeFileSync, mkdirSync, mkdtempSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { spawnSync } from 'node:child_process';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');

/** The finalize step's `run:` text, dedented from the workflow's 10-space block. */
function finalizeScript() {
  const lines = wf.split('\n');
  const at = lines.findIndex((l) => l.trim() === '- id: finalize');
  assert.ok(at >= 0, 'the finalize step exists');
  const run = lines.findIndex((l, j) => j > at && l === '        run: |');
  assert.ok(run > at, 'the finalize step has a run block');
  const body = [];
  for (let j = run + 1; j < lines.length; j++) {
    const l = lines[j];
    if (l.trim() !== '' && !l.startsWith('          ')) break;
    body.push(l.startsWith('          ') ? l.slice(10) : '');
  }
  return body.join('\n');
}

// The stub: STUB_COMMANDS lists the subcommands; STUB_PROBE is 'old' (64 + usage line, no --commands), 'names'
// (--commands prints the names) or 'crash' (the probe fails with no usage line); STUB_FINALIZE_EXIT is finalize's exit.
const STUB = `import { appendFileSync, mkdirSync, writeFileSync } from 'node:fs';
const names = (process.env.STUB_COMMANDS ?? '').split('|').filter(Boolean);
const sub = process.argv[2];
const usage = () => { console.error('usage: factory/cli.mjs <' + names.join('|') + '>'); process.exit(64); };
if (sub === '--commands') {
  if (process.env.STUB_PROBE === 'names') { process.stdout.write(names.join('\\n') + '\\n'); process.exit(0); }
  if (process.env.STUB_PROBE === 'crash') { console.error('Error: cannot load module'); process.exit(1); }
  usage();
}
if (!names.includes(sub)) usage();
if (sub === 'finalize') {
  mkdirSync('out', { recursive: true });
  writeFileSync('out/run.json', '{}');
  appendFileSync(process.env.GITHUB_OUTPUT, 'preserve=true\\n');
  process.exit(Number(process.env.STUB_FINALIZE_EXIT ?? 0));
}
process.exit(0);
`;

const BASE = ['route', 'run', 'bundle', 'push', 'apply', 'dispatch'];

function runStep({ commands, probe, finalizeExit = 0 }) {
  const dir = mkdtempSync(join(tmpdir(), 'finalize-guard-'));
  const work = join(dir, 'work');
  mkdirSync(join(work, 'factory'), { recursive: true });
  writeFileSync(join(work, 'factory', 'cli.mjs'), STUB);
  const script = join(dir, 'finalize-step.sh');
  writeFileSync(script, finalizeScript());
  const output = join(dir, 'github-output');
  const summary = join(dir, 'step-summary');
  writeFileSync(output, '');
  writeFileSync(summary, '');
  const r = spawnSync('bash', ['-e', script], {
    cwd: work,
    encoding: 'utf8',
    env: {
      ...process.env,
      WAKE: '{}',
      GITHUB_OUTPUT: output,
      GITHUB_STEP_SUMMARY: summary,
      STUB_COMMANDS: commands.join('|'),
      STUB_PROBE: probe,
      STUB_FINALIZE_EXIT: String(finalizeExit),
    },
  });
  return {
    status: r.status,
    text: `${r.stdout}${r.stderr}`,
    runJson: existsSync(join(work, 'out', 'run.json')),
    outputs: readFileSync(output, 'utf8'),
    summary: readFileSync(summary, 'utf8'),
  };
}

const skipped = (r) => {
  assert.equal(r.status, 0, `the step exits 0; output:\n${r.text}`);
  assert.match(r.text, /::notice::finalize: `factory\/cli\.mjs finalize` is not in the default branch's cli\.mjs/);
  assert.match(r.text, /Skipped\. The outcome is not recorded for this run\./);
  assert.equal(r.runJson, false, 'no out/run.json is written');
  assert.doesNotMatch(r.outputs, /preserve=/, 'no preserve output, so the preserved upload does not run');
  assert.match(r.summary, /Finalize skipped/);
  assert.match(r.summary, /is not in the default branch's cli\.mjs/);
};

test('on a default branch in the old form (64 + usage line), a finalize it lacks is skipped with a notice', { skip: process.platform === 'win32' && 'bash step test' }, () => {
  skipped(runStep({ commands: BASE, probe: 'old' }));
});

test('on a default branch that answers --commands, a finalize it lacks is skipped with a notice', { skip: process.platform === 'win32' && 'bash step test' }, () => {
  skipped(runStep({ commands: [...BASE, 'finish'], probe: 'names' }));
});

test('when the default branch has finalize, the step runs it and records its outputs', { skip: process.platform === 'win32' && 'bash step test' }, () => {
  const r = runStep({ commands: [...BASE, 'finalize'], probe: 'old' });
  assert.equal(r.status, 0);
  assert.equal(r.runJson, true, 'finalize ran');
  assert.match(r.outputs, /preserve=true/);
  assert.doesNotMatch(r.text, /::notice::finalize/);
});

test('a known finalize that fails keeps its exit code: a real failure is not swallowed as a skip', { skip: process.platform === 'win32' && 'bash step test' }, () => {
  for (const code of [1, 3]) {
    const r = runStep({ commands: [...BASE, 'finalize'], probe: 'old', finalizeExit: code });
    assert.equal(r.status, code, `exit ${code} passes through`);
    assert.doesNotMatch(r.text, /::notice::finalize/);
  }
  const names = runStep({ commands: [...BASE, 'finalize'], probe: 'names', finalizeExit: 1 });
  assert.equal(names.status, 1, 'the same under --commands');
});

test('a probe that fails without a usage line is not read as "unknown": finalize is still attempted, as before', { skip: process.platform === 'win32' && 'bash step test' }, () => {
  const r = runStep({ commands: BASE, probe: 'crash' });
  assert.equal(r.status, 64, 'the attempted finalize fails with its usage error, as it did before the guard');
  assert.doesNotMatch(r.text, /::notice::/);
});

test('apply and push are unchanged: no skip, no probe, and their command lines as they were', () => {
  const lines = wf.split('\n');
  const block = (id) => {
    const at = lines.findIndex((l) => l.trim() === `- id: ${id}`);
    assert.ok(at >= 0, `the ${id} step exists`);
    const out = [];
    for (let j = at + 1; j < lines.length && !lines[j].startsWith('      - '); j++) out.push(lines[j]);
    return out.join('\n');
  };
  const apply = block('apply');
  const push = block('push');
  assert.match(apply, /run: node factory\/cli\.mjs apply --wake "\$WAKE" --result out\/result\.json --base "\$BASE"/);
  assert.match(push, /node factory\/cli\.mjs push --wake "\$WAKE" --result out\/result\.json --bundle out\/branch\.bundle/);
  for (const b of [apply, push]) {
    assert.doesNotMatch(b, /--commands|::notice::|Finalize skipped|exit 0/);
  }
});

test('the step runs the probe before finalize and carries the notice text the brief asks for', () => {
  const script = finalizeScript();
  assert.match(script, /node factory\/cli\.mjs --commands/);
  assert.ok(script.indexOf('--commands') < script.indexOf('node factory/cli.mjs finalize --wake "$WAKE" --out out'));
  assert.match(script, /exit 0/);
});
