// Tests for the game-side capture hook's harness side: the reference track (factory/capture/harborline-course.json)
// against the capture contract, its frame budget, the switches in scripts/unreal/capture.ps1, and the map path the
// C++ tests and the track both name. No engine run is needed.

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { validateCapture } from '../factory/lib/verify.mjs';
import { VERIFY_ENABLED } from '../factory/lib/config.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const read = (rel) => readFileSync(join(ROOT, rel), 'utf8');
const track = JSON.parse(read('factory/capture/harborline-course.json'));
const MAP = '/Game/Maps/L_Harborline_Course';

// The last frame the hook runs to: the later of the last shot and the last clip's end.
const lastFrame = Math.max(
  ...track.shots.map((s) => (Number.isInteger(s.at_frame) ? s.at_frame : 0)),
  ...track.clips.map((c) => c.to_frame),
);

test('the reference track passes the capture contract', () => {
  assert.deepEqual(validateCapture(track), []);
});

test('the reference track asks for the reference map, fixed 60 fps and 1280x720', () => {
  assert.equal(track.map, MAP);
  assert.equal(track.fixed_fps, 60);
  assert.equal(track.resolution, '1280x720');
});

test('the reference track runs 540 to 660 frames', () => {
  const frames = lastFrame + 1;
  assert.ok(frames >= 540 && frames <= 660, `track runs ${frames} frames`);
});

test('the reference track has at least four shots, each with a frame trigger and a criterion', () => {
  assert.ok(track.shots.length >= 4, `has ${track.shots.length} shots`);
  for (const s of track.shots) {
    assert.ok(Number.isInteger(s.at_frame), `${s.name} fires at a frame`);
    assert.ok(s.at_frame <= lastFrame, `${s.name} is inside the run`);
    assert.ok(s.criterion && s.criterion.length > 0, `${s.name} has a criterion`);
  }
});

test('the reference track has one 120-frame drift clip', () => {
  assert.equal(track.clips.length, 1);
  const clip = track.clips[0];
  assert.equal(clip.name, 'drift-clip');
  assert.equal(clip.to_frame - clip.from_frame, 120);
});

test('every scripted input falls inside the run', () => {
  for (const i of track.inputs) {
    assert.ok(i.frame >= 0 && i.frame <= lastFrame, `input at frame ${i.frame} is inside the run`);
  }
});

test('the reference track is marked tuned after #86 played it', () => {
  assert.equal(track.tuned, true);
});

test('the map file exists in the checkout when the content is present', (t) => {
  if (!existsSync(join(ROOT, 'Content/Maps'))) {
    t.skip('no Content/Maps folder in this checkout (maps come from Lore; git holds only the story CSVs)');
    return;
  }
  assert.ok(existsSync(join(ROOT, 'Content/Maps/L_Harborline_Course.umap')));
});

test('the C++ capture test names the same map path as the track', () => {
  assert.ok(read('Source/SkidPatrolCore/Private/Tests/SkidCaptureTests.cpp').includes(`TEXT("${MAP}")`));
});

test('capture.ps1 has $HookBuilt on after the #86 calibration, with no leftover refusal', () => {
  const ps = read('scripts/unreal/capture.ps1');
  assert.match(ps, /^\$HookBuilt = \$true$/m);
  assert.ok(!ps.includes('not yet calibrated and switched on'));
  assert.ok(!/not built yet/i.test(ps), 'no "not built yet" wording');
});

test('capture.ps1 has the three modes and the five-minute timeout', () => {
  const ps = read('scripts/unreal/capture.ps1');
  assert.match(ps, /\[switch\]\$Preflight/);
  assert.match(ps, /\[string\]\$Capture/);
  assert.match(ps, /\[switch\]\$Determinism/);
  assert.match(ps, /\$TimeoutMs = 300000/);
  assert.match(ps, /-SkidCaptureProbe=/);
  assert.match(ps, /-SkidCapture=/);
});

test('capture.ps1 preflight checks run in order: project, engine, binaries, map, then the probe', () => {
  const ps = read('scripts/unreal/capture.ps1');
  const at = (needle) => {
    const i = ps.indexOf(needle);
    assert.ok(i >= 0, `capture.ps1 has "${needle}"`);
    return i;
  };
  const order = [
    at("no .uproject in the repository yet"),
    at("no Unreal Engine install found"),
    at("UnrealEditor.exe not found"),
    at("the game modules are not built"),
    at("the reference map $MapFile is missing"),
    at("function Invoke-Probe"),
  ];
  assert.deepEqual([...order].sort((a, b) => a - b), order);
  assert.ok(ps.indexOf('Invoke-Probe $setup') > ps.indexOf('function Get-Setup'));
});

test('capture.ps1 -Determinism takes -Request, -Runs (default 2) and -Out, and writes run-<i> folders', () => {
  const ps = read('scripts/unreal/capture.ps1');
  assert.match(ps, /\[string\]\$Request/);
  assert.match(ps, /\[int\]\$Runs = 2/);
  assert.match(ps, /\[string\]\$Out/);
  assert.ok(ps.includes("'out/verify/determinism'"), 'default out folder is out/verify/determinism');
  assert.ok(ps.includes('"run-$i"'), 'runs go into run-<i> folders');
  assert.ok(ps.includes('-Runs must be at least 2'), 'refuses fewer than two runs');
  assert.ok(!/run-a|run-b/.test(ps), 'no fixed run-a / run-b pair');
});

test('capture.ps1 -Determinism runs the hook whatever $HookBuilt says', () => {
  const ps = read('scripts/unreal/capture.ps1');
  const start = ps.indexOf('function Invoke-Determinism');
  assert.ok(start >= 0, 'Invoke-Determinism is defined');
  const close = /\r?\n\}\r?\n/.exec(ps.slice(start));
  assert.ok(close, 'Invoke-Determinism has a closing brace');
  const body = ps.slice(start, start + close.index);
  assert.ok(!/HookBuilt|\$refusal/.test(body), 'the determinism path does not check $HookBuilt');
  assert.ok(body.includes('Invoke-Probe $setup $OutDir'), 'the determinism path runs the probe');
  assert.ok(body.includes('Compare-Runs $dirs'), 'the runs are compared pairwise');
  assert.ok(ps.includes('capture-compare --a $Dirs[$i] --b $Dirs[$j]'), 'every pair goes through capture-compare');
  assert.ok(body.includes('capture-calibrate') && body.includes('$Runs -ge 10'), 'calibrate runs at 10 or more runs');
});

test('capture.ps1 does not call the Unreal MCP server', () => {
  assert.ok(!/ModelContextProtocol|ensure-mcp|Get-McpPort/.test(read('scripts/unreal/capture.ps1')));
});

test('the factory gate stays off until the hook is calibrated', () => {
  assert.equal(VERIFY_ENABLED, false);
});

test('the fire-drone shot lands while the fire input is held', () => {
  const shot = track.shots.find((s) => s.name === 'fire-drone');
  const press = track.inputs.find((i) => i.action === 'fire.press');
  const release = track.inputs.find((i) => i.action === 'fire.release');
  assert.ok(shot && press && release);
  assert.ok(shot.at_frame > press.frame && shot.at_frame < release.frame,
    `shot at ${shot.at_frame} is outside fire ${press.frame}..${release.frame}`);
});

test('capture.ps1 -Preflight and -Capture no longer exit through a refusal', () => {
  const ps = read('scripts/unreal/capture.ps1');
  assert.ok(!/\$refusal/.test(ps), 'no leftover $refusal variable');
  assert.ok(!/if \(-not \$HookBuilt\)/.test(ps), 'no HookBuilt gate left');
});

test('the verify gate stays off while the hook is on', () => {
  assert.equal(VERIFY_ENABLED, false);
});
