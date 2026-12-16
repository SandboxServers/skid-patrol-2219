// Workflow wiring and script guarantees for the runner preflight (#93): it runs before any model call, compile or
// package step, and the script never starts or kills anything.

import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');
const idx = (text, needle) => { const i = text.indexOf(needle); assert.ok(i >= 0, `missing: ${needle}`); return i; };

test('agent-windows runs the preflight before the lore sync and the model call', () => {
  const wf = read('.github/workflows/factory.yml');
  const win = wf.slice(wf.indexOf('agent-windows:'));
  const p = idx(win, 'scripts/setup/preflight.ps1');
  assert.ok(p < idx(win, 'Run agent (read-only token)'));
  assert.ok(p < idx(win, 'scripts/lore/sync-content.ps1'));
  assert.ok(p < idx(win, 'Mark start'));
});

test('the CI unreal job runs the preflight before any compile', () => {
  const wf = read('.github/workflows/factory-ci.yml');
  const pre = idx(wf, 'scripts/setup/preflight.ps1');
  assert.ok(pre < idx(wf, 'scripts/unreal/build.ps1'));
  assert.match(wf, /infra: \$\{\{ steps\.infra\.outputs\.infra \}\}/);
});

test('the release job runs the preflight before packaging', () => {
  const wf = read('.github/workflows/release.yml');
  assert.ok(idx(wf, 'scripts/setup/preflight.ps1') < idx(wf, 'scripts/unreal/package.ps1'));
});

test('CI does not send build.failed when the runner failed its preflight', () => {
  const wf = read('.github/workflows/factory-ci.yml');
  assert.match(wf, /needs\.unreal\.outputs\.infra|outputs\.infra/);
  assert.ok(/infra/.test(wf.slice(idx(wf, 'report-failure'))), 'report-failure must consult the infra output');
});

test('preflight.ps1 is read-only: it never starts, stops or deletes anything but its own probe file', () => {
  const ps = read('scripts/setup/preflight.ps1').split('\n').filter((l) => !l.trim().startsWith('#')).join('\n');
  for (const bad of [/Start-Process/i, /Stop-Process/i, /\bkill\b/i, /git\s+(clean|reset|checkout|gc)\b/i, /ensure-mcp\.ps1\s+(?!-Probe)/i, /UnrealEditor(-Cmd)?\.exe['"]?\s*(-|\|)/]) {
    assert.doesNotMatch(ps, bad);
  }
  assert.match(ps, /exit 2/);
  assert.match(ps, /REASON:/);
});

test('the infra CLI exits 2 and writes infra.json for a failed preflight, and 0 with no file when healthy', () => {
  const dir = mkdtempSync(join(tmpdir(), 'infra-cli-'));
  const bad = join(dir, 'bad.txt');
  writeFileSync(bad, 'CHECK workspace ok\nCHECK git fail fatal: not a git repository\n{"ok":false}\nREASON: git\n');
  const good = join(dir, 'good.txt');
  writeFileSync(good, 'CHECK git ok\n{"ok":true}\nREASON: healthy\n');
  const cli = new URL('../factory/cli.mjs', import.meta.url).pathname;
  const r1 = spawnSync('node', [cli, 'infra', '--text', bad, '--out', join(dir, 'o1'), '--runner', 'editor-5'], { encoding: 'utf8' });
  assert.equal(r1.status, 2);
  const info = JSON.parse(readFileSync(join(dir, 'o1', 'infra.json'), 'utf8'));
  assert.equal(info.class, 'workspace_corrupt');
  assert.equal(info.check, 'git');
  const r2 = spawnSync('node', [cli, 'infra', '--text', good, '--out', join(dir, 'o2')], { encoding: 'utf8' });
  assert.equal(r2.status, 0);
  assert.throws(() => readFileSync(join(dir, 'o2', 'infra.json')));
});
