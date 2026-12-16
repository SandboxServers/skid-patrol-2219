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

test('the reference track is marked untuned until #86 plays it', () => {
  assert.equal(track.tuned, false);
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

test('capture.ps1 keeps $HookBuilt false, with the refusal worded for #86', () => {
  const ps = read('scripts/unreal/capture.ps1');
  assert.match(ps, /^\$HookBuilt = \$false$/m);
  assert.ok(ps.includes('hook built, not yet calibrated and switched on (see #86)'));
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

test('capture.ps1 does not call the Unreal MCP server', () => {
  assert.ok(!/ModelContextProtocol|ensure-mcp|Get-McpPort/.test(read('scripts/unreal/capture.ps1')));
});

test('the factory gate stays off until the hook is calibrated', () => {
  assert.equal(VERIFY_ENABLED, false);
});
