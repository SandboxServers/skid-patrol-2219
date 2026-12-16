import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, writeFileSync, copyFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawn, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { once } from 'node:events';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');
const script = fileURLToPath(new URL('../scripts/unreal/package.ps1', import.meta.url));

const havePwsh = spawnSync('pwsh', ['-NoProfile', '-Command', '$PSVersionTable.PSVersion.Major']).status === 0;
const skip = havePwsh ? false : 'pwsh is not on PATH';

function packageRun(args) {
  const r = spawnSync('pwsh', ['-NoProfile', '-File', script, '-Platform', 'Win64', ...args], { encoding: 'utf8' });
  return { status: r.status, out: `${r.stdout}${r.stderr}` };
}

const LOG_OK = [
  'LogCook: Display: Cooked /Game/Maps/L_E1M01',
  'LogCook: Display: Cooked /Game/Missions/E1M01/DA_E1M01_CourierRoute',
].join('\n');
const LOG_NO_ROUTE = 'LogCook: Display: Cooked /Game/Maps/L_E1M01\n';
const LOG_NO_MAP = 'LogCook: Display: Cooked /Game/Missions/E1M01/DA_E1M01_CourierRoute\n';
const LOG_LOOKALIKE = [
  'LogCook: Display: Cooked /Game/Maps/L_E1M010',
  'LogCook: Display: Cooked /Game/Missions/E1M01/DA_E1M01_CourierRoute',
].join('\n');
const LOG_ERROR_LINE = [
  'LogCook: Error: Failed to load /Game/Maps/L_E1M01',
  'LogCook: Display: Cooked /Game/Missions/E1M01/DA_E1M01_CourierRoute',
].join('\n');

test('package.ps1 declares -Map and -CheckLog, and the editor guard', { skip }, () => {
  const src = read('scripts/unreal/package.ps1');
  assert.match(src, /\[string\]\$Map/);
  assert.match(src, /\[string\]\$CheckLog/);
  assert.match(src, /Get-OpenEditorProcesses/);
  assert.match(src, /::error::Close the Unreal Editor/);
});

test('-Map must be a /Game package path (exit 2 before UAT)', { skip }, () => {
  for (const bad of ['L_E1M01', '/Game/Maps/../Secret', '/Game/Maps/L_E1M01.L_E1M01']) {
    const r = packageRun(['-Map', bad]);
    assert.equal(r.status, 2, `-Map ${bad}: ${r.out}`);
    assert.match(r.out, /-Map must be a \/Game package path/);
    assert.doesNotMatch(r.out, />> /, 'UAT must not start');
  }
});

test('-Map names a map that is not built: exit 2 before UAT', { skip }, () => {
  const r = packageRun(['-Map', '/Game/Maps/L_DoesNotExist']);
  assert.equal(r.status, 2, r.out);
  assert.match(r.out, /is not built/);
  assert.doesNotMatch(r.out, />> /);
});

test('post-cook check passes when the log names the map and its route', { skip }, () => {
  const dir = mkdtempSync(join(tmpdir(), 'pkg-cook-'));
  try {
    const log = join(dir, 'ok.log');
    writeFileSync(log, LOG_OK);
    const r = packageRun(['-CheckLog', log]);
    assert.equal(r.status, 0, r.out);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('post-cook check exits non-zero on a fixture log missing L_E1M01 or the route', { skip }, () => {
  const dir = mkdtempSync(join(tmpdir(), 'pkg-cook-'));
  try {
    const cases = [
      ['no-route.log', LOG_NO_ROUTE, 'DA_E1M01_CourierRoute'],
      ['no-map.log', LOG_NO_MAP, '/Game/Maps/L_E1M01'],
      ['lookalike.log', LOG_LOOKALIKE, '/Game/Maps/L_E1M01'],
      ['error-line.log', LOG_ERROR_LINE, '/Game/Maps/L_E1M01'],
    ];
    for (const [name, text, missing] of cases) {
      const log = join(dir, name);
      writeFileSync(log, text);
      const r = packageRun(['-CheckLog', log]);
      assert.equal(r.status, 1, `${name}: ${r.out}`);
      assert.match(r.out, new RegExp(`does not name: .*${missing.replace(/[/.]/g, '\\$&')}`), `${name}: ${r.out}`);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('post-cook check fails when the log does not exist', { skip }, () => {
  const r = packageRun(['-CheckLog', join(tmpdir(), 'skid-no-such-cook-log.log')]);
  assert.equal(r.status, 2, r.out);
});

test('with the editor running, package.ps1 prints one ::error:: line and exits before UAT', { skip }, async () => {
  // A stand-in process named like the editor binary (a copy of node, which runs on its own). Nothing real is touched.
  const dir = mkdtempSync(join(tmpdir(), 'pkg-editor-'));
  const fake = join(dir, 'UnrealEditor-Cmd.exe');
  copyFileSync(process.execPath, fake);
  const child = spawn(fake, ['-e', 'setTimeout(() => {}, 60000)'], { stdio: 'ignore' });
  try {
    await new Promise((resolve) => setTimeout(resolve, 2000));
    const r = packageRun([]);
    assert.equal(r.status, 2, r.out);
    const errorLines = r.out.split(/\r?\n/).filter((l) => l.includes('::error::'));
    assert.equal(errorLines.length, 1, r.out);
    assert.match(errorLines[0], /^::error::Close the Unreal Editor/);
    assert.doesNotMatch(r.out, />> /, 'UAT must not start');
  } finally {
    // Wait for the stand-in to exit before deleting it: Windows keeps a running exe locked.
    const exited = once(child, 'exit');
    child.kill();
    await exited;
    rmSync(dir, { recursive: true, force: true });
  }
});
