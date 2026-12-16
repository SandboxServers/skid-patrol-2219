// Skid Patrol 2219
// Module-boundary checks for the intercept run (issue #100). These read source text only; the engine builds and
// runs the automation tests.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync, statSync } from 'node:fs';

const root = new URL('../', import.meta.url);
const read = (p) => readFileSync(new URL(p, root), 'utf8');

// Every file under a Source directory, as a root-relative path with forward slashes.
function sourceFiles(dir) {
  const out = [];
  const walk = (rel) => {
    for (const name of readdirSync(new URL(rel, root))) {
      const child = `${rel}${name}`;
      if (statSync(new URL(child, root)).isDirectory()) {
        walk(`${child}/`);
      } else if (/\.(h|cpp|cs)$/.test(name)) {
        out.push(child);
      }
    }
  };
  walk(`${dir}/`);
  return out;
}

const missionsFiles = sourceFiles('Source/SkidPatrolMissions');
const gameFiles = sourceFiles('Source/SkidPatrol');
const gameHeaders = gameFiles.filter((f) => f.endsWith('.h'));
const gameHeaderBasenames = new Set(gameHeaders.map((f) => f.split('/').pop()));

// The run, courier and marker sources, looked up by basename wherever they live under the game module.
const runFileNames = ['SkidInterceptRun', 'SkidCourier', 'SkidGateMarker'];
const runFiles = gameFiles.filter((f) => runFileNames.some((n) => f.endsWith(`/${n}.h`) || f.endsWith(`/${n}.cpp`)));

test('the run, courier and marker sources all exist', () => {
  for (const n of runFileNames) {
    for (const ext of ['h', 'cpp']) {
      assert.ok(runFiles.some((f) => f.endsWith(`/${n}.${ext}`)), `${n}.${ext} is in Source/SkidPatrol`);
    }
  }
});

test('SkidPatrolMissions sources do not include SkidPatrol game headers', () => {
  const offenders = [];
  for (const file of missionsFiles) {
    for (const m of read(file).matchAll(/#include\s+"([^"]+)"/g)) {
      const base = m[1].split('/').pop();
      if (gameHeaderBasenames.has(base)) {
        offenders.push(`${file} includes ${m[1]}`);
      }
    }
  }
  assert.deepEqual(offenders, []);
});

test('SkidPatrolMissions.Build.cs has no SkidPatrol dependency', () => {
  const build = read('Source/SkidPatrolMissions/SkidPatrolMissions.Build.cs');
  const deps = [...build.matchAll(/"([A-Za-z0-9_]+)"/g)].map((m) => m[1]);
  assert.ok(!deps.includes('SkidPatrol'), 'SkidPatrolMissions must not depend on SkidPatrol');
  assert.ok(deps.includes('SkidPatrolCore'), 'the Missions module keeps its core dependency');
});

test('SkidPatrolMissions header basenames do not clash with game headers', () => {
  const clashes = missionsFiles
    .filter((f) => f.endsWith('.h'))
    .map((f) => f.split('/').pop())
    .filter((b) => gameHeaderBasenames.has(b));
  assert.deepEqual(clashes, []);
});

test('the run, courier and marker sources make no story or dialogue references', () => {
  const banned = [/SkidPatrolStory/, /Story\//, /UDataTable/, /Dialogue/];
  const offenders = [];
  for (const file of runFiles) {
    const text = read(file);
    for (const re of banned) {
      if (re.test(text)) {
        offenders.push(`${file} matches ${re}`);
      }
    }
  }
  assert.deepEqual(offenders, []);
});

test('the run, courier and marker sources use no timers (timer-free per-step logic)', () => {
  // FTimerManager has no public active-timer count in UE 5.8, so the active-timer criterion is enforced by this scan:
  // the run advances on the fixed step and the real-time clock, never on a timer.
  const banned = [/FTimerHandle/, /SetTimer/, /FTimerManager/, /GetTimerManager/];
  const offenders = [];
  for (const file of runFiles) {
    const text = read(file);
    for (const re of banned) {
      if (re.test(text)) {
        offenders.push(`${file} matches ${re}`);
      }
    }
  }
  assert.deepEqual(offenders, []);
});
