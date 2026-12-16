// Tests for the capture's Node side: the PNG codec, compareShots, the manifest check, compareRuns and calibrate.
// Fixtures are synthetic and generated here, so no engine run is needed.

import { test, after } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtempSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { decodePng, encodePng, isPng, pngSize } from '../factory/lib/png.mjs';
import { TOLERANCE, calibrate, checkCaptureManifest, compareRuns, compareShots } from '../factory/lib/capture.mjs';
import { validateCapture } from '../factory/lib/verify.mjs';
import { VERIFY_ENABLED } from '../factory/lib/config.mjs';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const W = 1280;
const H = 720;
const dirs = [];
after(() => { for (const d of dirs) rmSync(d, { recursive: true, force: true }); });

// Deterministic 16 px blocks with colours in 0..127, so offsets of up to 128 never clip.
const hash = (n) => {
  let x = n >>> 0;
  x = Math.imul(x ^ (x >>> 16), 0x45d9f3b);
  x = Math.imul(x ^ (x >>> 16), 0x45d9f3b);
  return (x ^ (x >>> 16)) >>> 0;
};
function scene(width, height, { shift = 0, offset = 0, seed = 1 } = {}) {
  const rgba = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const bx = Math.floor((x + shift) / 16);
      const by = Math.floor(y / 16);
      const h = hash(bx * 7919 + by * 104729 + seed * 31);
      const o = (y * width + x) * 4;
      rgba[o] = (h & 0x7f) + offset;
      rgba[o + 1] = ((h >>> 8) & 0x7f) + offset;
      rgba[o + 2] = ((h >>> 16) & 0x7f) + offset;
      rgba[o + 3] = 255;
    }
  }
  return rgba;
}

// A GIF89a with one 1-pixel frame, 100 ms delay and the trailer: the smallest shape gifInfo accepts.
function minimalGif(width, height) {
  return Buffer.from([
    ...Buffer.from('GIF89a'),
    width & 0xff, width >> 8, height & 0xff, height >> 8, 0x00, 0x00, 0x00,
    0x21, 0xf9, 4, 0, 10, 0, 0, 0,
    0x2c, 0, 0, 0, 0, width & 0xff, width >> 8, height & 0xff, height >> 8, 0,
    2, 1, 0x00, 0,
    0x3b,
  ]);
}

const BASE = scene(W, H);
const PNG = encodePng(W, H, BASE);
const PNG_719 = encodePng(W, 719, scene(W, 719));
const GIF = minimalGif(640, 360);
const sha = (b) => createHash('sha256').update(b).digest('hex');

const REQ = {
  map: '/Game/Maps/L_Harborline_Course',
  seed: 7,
  fixed_fps: 60,
  resolution: '1280x720',
  inputs: [],
  shots: [
    { name: 'start', at_frame: 30, criterion: 'The skid sits on the dock at spawn.' },
    { name: 'end', at_frame: 300, criterion: 'The intercept result shows.' },
  ],
  clips: [{ name: 'clip-a', from_frame: 0, to_frame: 120, criterion: 'The skid turns toward the target.' }],
};

function setup({ start = PNG, end = PNG, clip = GIF } = {}) {
  const dir = mkdtempSync(join(tmpdir(), 'capture-test-'));
  dirs.push(dir);
  const put = (name, bytes) => {
    writeFileSync(join(dir, name), bytes);
    return { file: name, sha256: sha(bytes), bytes: bytes.length };
  };
  const manifest = {
    schema: 1,
    map: REQ.map,
    seed: REQ.seed,
    fixed_fps: 60,
    resolution: '1280x720',
    files: [
      { ...put('start.png', start), shot: 'start', criterion: REQ.shots[0].criterion, frame: 30, width: W, height: H },
      { ...put('end.png', end), shot: 'end', criterion: REQ.shots[1].criterion, frame: 300, width: W, height: H },
      { ...put('clip-a.gif', clip), clip: 'clip-a', criterion: REQ.clips[0].criterion },
    ],
    sim_state: [{ shot: 'start', hash: 'aa' }, { shot: 'end', hash: 'bb' }],
    suppressed: [],
    missing: [],
    hitch: false,
  };
  return { dir, manifest };
}

const writeManifest = (dir, manifest) => writeFileSync(join(dir, 'manifest.json'), JSON.stringify(manifest));

// ---- compareShots -------------------------------------------------------

test('compareShots: identical shots match with zero difference', () => {
  const r = compareShots({ name: 's', width: W, height: H, rgba: BASE }, { name: 's', width: W, height: H, rgba: BASE });
  assert.equal(r.match, true);
  assert.equal(r.meanDiff, 0);
  assert.equal(r.fracOver, 0);
  assert.equal(r.reason, null);
});

test('compareShots: one pixel changed by 255 stays inside the tolerance', () => {
  const near = Buffer.from(BASE);
  const o = (5 * W + 5) * 4;
  near[o] = near[o] === 0 ? 255 : 0;
  const r = compareShots({ name: 'one-px', png: PNG }, { name: 'one-px', png: encodePng(W, H, near) });
  assert.equal(r.match, true, r.reason ?? '');
  assert.ok(r.meanDiff > 0 && r.meanDiff < TOLERANCE.mean);
  assert.equal(r.fracOver, 1 / (W * H));
});

test('compareShots: an image shifted by 4 px fails and names the shot and the measured difference', () => {
  const shifted = scene(W, H, { shift: 4 });
  const r = compareShots({ name: 'start', width: W, height: H, rgba: BASE }, { name: 'start', width: W, height: H, rgba: shifted });
  assert.equal(r.match, false);
  assert.equal(r.name, 'start');
  assert.ok(r.meanDiff > TOLERANCE.mean, `meanDiff ${r.meanDiff}`);
  assert.ok(r.fracOver > TOLERANCE.frac, `fracOver ${r.fracOver}`);
  assert.match(r.reason, /mean difference/);
});

test('compareShots: different sizes fail with no measurement and a reason', () => {
  const small = scene(W, 719);
  const r = compareShots({ name: 's', width: W, height: H, rgba: BASE }, { name: 's', width: W, height: 719, rgba: small });
  assert.equal(r.match, false);
  assert.equal(r.meanDiff, null);
  assert.equal(r.fracOver, null);
  assert.match(r.reason, /size 1280x720 vs 1280x719/);
});

test('compareShots: a PNG that cannot be decoded fails with a reason', () => {
  const r = compareShots({ name: 'bad', png: Buffer.from('not a png') }, { name: 'bad', png: PNG });
  assert.equal(r.match, false);
  assert.match(r.reason, /cannot decode/);
});

test('TOLERANCE is calibrated (#86) and was not widened past the provisional floor', () => {
  assert.equal(TOLERANCE.calibrated, true);
  assert.ok(TOLERANCE.mean <= 2 / 255 && TOLERANCE.frac <= 0.005);
});

// ---- PNG codec ----------------------------------------------------------

test('png: RGBA and RGB round-trip under every row filter', () => {
  const w = 7;
  const h = 5;
  const px = scene(w, h, { seed: 3 });
  for (const f of [0, 1, 2, 3, 4]) {
    const dec = decodePng(encodePng(w, h, px, { colour: 6, filterFor: () => f }));
    assert.equal(dec.width, w);
    assert.equal(dec.height, h);
    assert.ok(dec.rgba.equals(px), `RGBA filter ${f}`);
  }
  const rgb = Buffer.from(px);
  for (let i = 3; i < rgb.length; i += 4) rgb[i] = 255;
  for (const f of [0, 1, 2, 3, 4]) {
    const dec = decodePng(encodePng(w, h, px, { colour: 2, filterFor: () => f }));
    assert.ok(dec.rgba.equals(rgb), `RGB filter ${f}`);
  }
});

test('png: rows that cycle through all five filters decode exactly', () => {
  const px = scene(9, 10, { seed: 5 });
  const dec = decodePng(encodePng(9, 10, px));
  assert.ok(dec.rgba.equals(px));
});

test('png: the header reads without inflating, and non-PNG bytes are refused', () => {
  assert.deepEqual(pngSize(PNG), { width: W, height: H });
  assert.equal(isPng(PNG), true);
  assert.equal(pngSize(GIF), null);
  assert.equal(isPng(GIF), false);
  assert.throws(() => decodePng(GIF), /bad signature/);
});

// ---- checkCaptureManifest -----------------------------------------------

test('checkCaptureManifest: accepts a manifest that matches its request', () => {
  const { dir, manifest } = setup();
  assert.deepEqual(checkCaptureManifest(manifest, REQ, dir), []);
});

test('checkCaptureManifest: rejects file names that are not bare', () => {
  for (const file of ['sub/start.png', '../start.png']) {
    const { dir, manifest } = setup();
    manifest.files[0].file = file;
    const errs = checkCaptureManifest(manifest, REQ, dir);
    assert.ok(errs.some((e) => e.includes('bare file name')), `${file}: ${errs.join(' | ')}`);
  }
});

test('checkCaptureManifest: rejects a file whose hash does not match its bytes', () => {
  const { dir, manifest } = setup();
  manifest.files[0].sha256 = '0'.repeat(64);
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('start.png hash does not match')), errs.join(' | '));
});

test('checkCaptureManifest: rejects a listed file that is not in the folder', () => {
  const { dir, manifest } = setup();
  manifest.files.push({ file: 'ghost.png', sha256: '0'.repeat(64), shot: 'end', criterion: 'x' });
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('ghost.png is listed but not in the capture folder')), errs.join(' | '));
});

test('checkCaptureManifest: rejects a shot that is not 1280x720', () => {
  const { dir, manifest } = setup({ end: PNG_719 });
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('end.png is 1280x719; shots must be 1280x720')), errs.join(' | '));
});

test('checkCaptureManifest: rejects a PNG that is not really a PNG', () => {
  const { dir, manifest } = setup({ start: GIF });
  manifest.files[0].sha256 = sha(GIF);
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('start.png is not a PNG')), errs.join(' | '));
});

test('checkCaptureManifest: rejects a request shot that is neither in files nor in missing', () => {
  const { dir, manifest } = setup();
  manifest.files = manifest.files.filter((f) => f.shot !== 'end');
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('shot "end" is neither in files[] nor missing[]')), errs.join(' | '));
});

test('checkCaptureManifest: a request shot listed in missing[] with a reason is accepted', () => {
  const { dir, manifest } = setup();
  manifest.files = manifest.files.filter((f) => f.shot !== 'end');
  manifest.missing = [{ name: 'end', reason: 'event never fired' }];
  assert.deepEqual(checkCaptureManifest(manifest, REQ, dir), []);
});

test('checkCaptureManifest: a missing entry without a reason is rejected', () => {
  const { dir, manifest } = setup();
  manifest.files = manifest.files.filter((f) => f.shot !== 'end');
  manifest.missing = [{ name: 'end', reason: '  ' }];
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('missing "end" needs a reason')), errs.join(' | '));
});

test('checkCaptureManifest: a clip that is not 640 px wide is rejected', () => {
  const { dir, manifest } = setup({ clip: minimalGif(320, 180) });
  manifest.files[2].sha256 = sha(minimalGif(320, 180));
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('clip-a.gif is 320 px wide; clips must be 640')), errs.join(' | '));
});

test('checkCaptureManifest: a manifest for another map or seed is rejected', () => {
  const { dir, manifest } = setup();
  manifest.map = '/Game/Maps/Other';
  manifest.seed = 8;
  const errs = checkCaptureManifest(manifest, REQ, dir);
  assert.ok(errs.some((e) => e.includes('map is')), errs.join(' | '));
  assert.ok(errs.some((e) => e.includes('seed is')), errs.join(' | '));
});

test('checkCaptureManifest: an invalid request is reported as a request problem', () => {
  const { dir, manifest } = setup();
  const bad = { ...REQ, fixed_fps: 30 };
  assert.ok(validateCapture(bad).length > 0);
  const errs = checkCaptureManifest(manifest, bad, dir);
  assert.ok(errs.length && errs.every((e) => e.startsWith('request: ')), errs.join(' | '));
});

// ---- compareRuns and calibrate ------------------------------------------

test('compareRuns: two runs with identical sim state and pixels agree', () => {
  const a = setup();
  const b = setup();
  writeManifest(a.dir, a.manifest);
  writeManifest(b.dir, b.manifest);
  const r = compareRuns(a.dir, b.dir);
  assert.equal(r.sim.same, true);
  assert.deepEqual(r.pixels.map((p) => p.match), [true, true]);
});

test('compareRuns: a sim-state hash that differs fails the sim check', () => {
  const a = setup();
  const b = setup();
  b.manifest.sim_state[1].hash = 'cc';
  writeManifest(a.dir, a.manifest);
  writeManifest(b.dir, b.manifest);
  const r = compareRuns(a.dir, b.dir);
  assert.equal(r.sim.same, false);
  assert.deepEqual(r.sim.differing, ['end']);
});

test('calibrate: the maxima come from the largest pair over three runs', () => {
  const runs = [0, 3, 6].map((offset) => {
    const { dir, manifest } = setup({ start: encodePng(W, H, scene(W, H, { offset })), end: encodePng(W, H, scene(W, H, { offset })) });
    writeManifest(dir, manifest);
    return dir;
  });
  const c = calibrate(runs);
  assert.equal(c.runs, 3);
  assert.equal(c.pairs.length, 3);
  assert.equal(c.simMismatch, 0);
  assert.equal(c.incomparable, 0);
  assert.ok(Math.abs(c.maxMean - 6 / 255) < 1e-12, `maxMean ${c.maxMean}`);
  assert.equal(c.maxFrac, 0);
  assert.equal(c.calibrated, false);
  assert.ok(Math.abs(c.withMargin.mean - 6 / 255 * 1.5) < 1e-12);
});

test('calibrate: needs at least two runs', () => {
  assert.throws(() => calibrate([join(ROOT, 'tests')]), /at least two/);
});

// ---- the gate stays closed ----------------------------------------------

test('the verify gate stays off while the capture driver is switched on', () => {
  assert.equal(VERIFY_ENABLED, false);
  const ps1 = readFileSync(join(ROOT, 'scripts', 'unreal', 'capture.ps1'), 'utf8');
  assert.match(ps1, /^\$HookBuilt = \$true$/m);
});

// ---- CLI subcommands ----------------------------------------------------

const cli = (...args) => spawnSync(process.execPath, [join(ROOT, 'factory', 'cli.mjs'), ...args], { encoding: 'utf8' });
function cliRun(opts) {
  const { dir, manifest } = setup(opts);
  writeManifest(dir, manifest);
  writeFileSync(join(dir, 'capture.json'), JSON.stringify(REQ));
  return dir;
}

test('cli capture-manifest-check: exit 0 for a good folder, exit 1 naming the problem for a bad hash', () => {
  const good = cliRun();
  const ok = cli('capture-manifest-check', '--request', join(good, 'capture.json'), '--dir', good);
  assert.equal(ok.status, 0, ok.stderr);
  const { dir, manifest } = setup();
  manifest.files[0].sha256 = '0'.repeat(64);
  writeManifest(dir, manifest);
  writeFileSync(join(dir, 'capture.json'), JSON.stringify(REQ));
  const bad = cli('capture-manifest-check', '--request', join(dir, 'capture.json'), '--dir', dir);
  assert.equal(bad.status, 1);
  assert.match(bad.stderr, /start\.png/);
});

test('cli capture-compare: identical runs exit 0; a shifted shot exits 1 and names it', () => {
  const a = cliRun();
  const b = cliRun();
  assert.equal(cli('capture-compare', '--a', a, '--b', b).status, 0);
  const c = cliRun({ start: encodePng(W, H, scene(W, H, { shift: 4 })) });
  const r = cli('capture-compare', '--a', a, '--b', c);
  assert.equal(r.status, 1);
  assert.match(r.stdout, /start: DIFFERS/);
});

test('cli capture-compare and capture-calibrate: usage errors exit 64', () => {
  assert.equal(cli('capture-compare').status, 64);
  assert.equal(cli('capture-calibrate', '--dirs', 'only-one').status, 64);
});

test('cli capture-calibrate: prints a measurement that is not marked calibrated', () => {
  const r = cli('capture-calibrate', '--dirs', [cliRun(), cliRun()].join(','));
  assert.equal(r.status, 0, r.stderr);
  const out = JSON.parse(r.stdout);
  assert.equal(out.runs, 2);
  assert.equal(out.maxMean, 0);
  assert.equal(out.calibrated, false);
});

test('calibrated TOLERANCE still rejects a real difference and accepts identical frames', () => {
  assert.equal(TOLERANCE.calibrated, true);
  const same = compareShots({ name: 'x', width: W, height: H, rgba: BASE }, { name: 'x', width: W, height: H, rgba: scene(W, H) });
  assert.equal(same.match, true);
  assert.equal(same.meanDiff, 0);
  const off = compareShots({ name: 'x', width: W, height: H, rgba: BASE }, { name: 'x', width: W, height: H, rgba: scene(W, H, { offset: 20 }) });
  assert.equal(off.match, false);
});
