// Node side of the verify capture: pixel comparison of two shots, the manifest check that the factory runs
// after a capture, the run-to-run comparison, and the calibration report. Pure except for reading files
// from the capture folder the caller names. The game side (capture.ps1, the in-engine hook) is a separate track.

import { createHash } from 'node:crypto';
import { existsSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { decodePng, isPng, pngSize } from './png.mjs';
import { gifInfo } from './evidence.mjs';
import { EVIDENCE } from './config.mjs';
import { sameSimState, validateCapture } from './verify.mjs';

// Measurement record (#86, 2026-12-16). Runner: BATTLESTATION-unreal, NVIDIA GeForce RTX 4090, driver 621.47
// (nvidia-smi), Unreal Engine 5.9.0. `capture.ps1 -Determinism -Runs 10` on reference track
// factory/capture/harborline-course.json: runs 10, maxMean 0, maxFrac 0, simMismatch 0, incomparable 0. Every pair
// and every shot is therefore 0, so the worst pair and shot are not singled out. 1.5 x 0 is 0, which would reject
// any driver, engine or GPU change. DECISION FOR A HUMAN (#86 open question 1): the tolerance is the floor
// (mean 2/255, frac 0.5%) instead of 1.5 x the maxima. Nothing is widened past the floor. Re-measure after a
// driver, engine or GPU change.
export const TOLERANCE = Object.freeze({
  mean: 2 / 255,     // mean per-channel difference over RGB, as a fraction of 255 (alpha ignored)
  frac: 0.005,       // fraction of pixels whose largest channel difference is over `pixel`
  pixel: 8 / 255,    // per-pixel threshold for counting a pixel as changed
  calibrated: true,
});

export const CALIBRATION_MARGIN = 1.5;
export const SHOT_SIZE = Object.freeze({ width: 1280, height: 720 });
export const CLIP_WIDTH = 640;

const FILE_RE = /^[A-Za-z0-9][A-Za-z0-9._-]{0,80}$/;
const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

/** Decoded pixels from either { png } bytes or { width, height, rgba }. Throws on a bad PNG. */
function toPixels(x) {
  if (x.png) return decodePng(x.png);
  if (Number.isInteger(x.width) && Number.isInteger(x.height) && x.rgba) return x;
  throw new Error('shot needs png bytes or decoded width, height and rgba');
}

/**
 * Compare two shots pixel by pixel. Alpha is ignored. Returns the measured values even when they pass, so
 * a reviewer sees how close a pass was. A size mismatch fails with null measurements and a reason.
 * @returns {{ name: string, match: boolean, meanDiff: number|null, fracOver: number|null, reason: string|null }}
 */
export function compareShots(a, b, tol = TOLERANCE) {
  const name = String(a.name ?? b.name ?? '');
  let A;
  let B;
  try {
    A = toPixels(a);
    B = toPixels(b);
  } catch (e) {
    return { name, match: false, meanDiff: null, fracOver: null, reason: `cannot decode: ${e.message}` };
  }
  if (A.width !== B.width || A.height !== B.height) {
    return {
      name, match: false, meanDiff: null, fracOver: null,
      reason: `size ${A.width}x${A.height} vs ${B.width}x${B.height}`,
    };
  }
  const n = A.width * A.height;
  let sum = 0;
  let over = 0;
  for (let i = 0; i < n; i++) {
    const o = i * 4;
    const d0 = Math.abs(A.rgba[o] - B.rgba[o]);
    const d1 = Math.abs(A.rgba[o + 1] - B.rgba[o + 1]);
    const d2 = Math.abs(A.rgba[o + 2] - B.rgba[o + 2]);
    sum += d0 + d1 + d2;
    const worst = Math.max(d0, d1, d2);
    if (worst / 255 > tol.pixel) over++;
  }
  const meanDiff = sum / (n * 3 * 255);
  const fracOver = over / n;
  const reasons = [];
  if (meanDiff > tol.mean) reasons.push(`mean difference ${meanDiff.toFixed(5)} is over ${tol.mean.toFixed(5)}`);
  if (fracOver > tol.frac) reasons.push(`${(fracOver * 100).toFixed(3)}% of pixels changed is over ${(tol.frac * 100).toFixed(3)}%`);
  return { name, match: reasons.length === 0, meanDiff, fracOver, reason: reasons.length ? reasons.join('; ') : null };
}

/**
 * Post-hoc check of a capture's manifest against the request it was made from. Returns the list of problems;
 * an empty list means the capture is acceptable. `dir` is the folder that holds manifest.json and the files.
 */
export function checkCaptureManifest(manifest, request, dir) {
  const reqErrs = validateCapture(request);
  if (reqErrs.length) return reqErrs.map((e) => `request: ${e}`);
  if (!isObj(manifest)) return ['manifest is not a JSON object'];

  const errs = [];
  if (manifest.schema !== 1) errs.push('schema must be 1');
  if (manifest.map !== request.map) errs.push(`map is "${manifest.map}", the request asks for "${request.map}"`);
  if (manifest.seed !== request.seed) errs.push(`seed is ${manifest.seed}, the request asks for ${request.seed}`);
  if (!Array.isArray(manifest.files)) return [...errs, 'files must be a list'];
  if (manifest.missing !== undefined && !Array.isArray(manifest.missing)) errs.push('missing must be a list');
  if (manifest.suppressed !== undefined && !Array.isArray(manifest.suppressed)) errs.push('suppressed must be a list');

  const shotNames = new Set(request.shots.map((s) => s.name));
  const clipNames = new Set(request.clips.map((c) => c.name));
  const seenFiles = new Set();
  const filedShots = new Set();
  const filedClips = new Set();

  manifest.files.forEach((e, k) => {
    if (!isObj(e)) { errs.push(`files[${k}] is not an object`); return; }
    const file = e.file;
    if (typeof file !== 'string' || !FILE_RE.test(file)) {
      errs.push(`files[${k}].file "${file}" must be a bare file name`);
      return;
    }
    const hasShot = typeof e.shot === 'string';
    const hasClip = typeof e.clip === 'string';
    if (hasShot === hasClip) { errs.push(`${file} needs exactly one of shot or clip`); return; }
    if (seenFiles.has(file)) { errs.push(`${file} is listed twice`); return; }
    seenFiles.add(file);
    const path = join(dir, file);
    if (!existsSync(path)) { errs.push(`${file} is listed but not in the capture folder`); return; }
    const bytes = readFileSync(path);
    if (typeof e.sha256 !== 'string' || e.sha256 !== sha256(bytes)) errs.push(`${file} hash does not match its bytes`);
    if (e.bytes !== undefined && e.bytes !== bytes.length) errs.push(`${file} bytes field is ${e.bytes}, the file is ${bytes.length}`);

    if (hasShot) {
      if (!file.endsWith('.png')) errs.push(`${file} must be a .png`);
      if (!shotNames.has(e.shot)) errs.push(`${file} is for shot "${e.shot}", which the request does not ask for`);
      if (filedShots.has(e.shot)) errs.push(`shot "${e.shot}" has two files`);
      filedShots.add(e.shot);
      const size = isPng(bytes) ? pngSize(bytes) : null;
      if (!size) errs.push(`${file} is not a PNG`);
      else if (size.width !== SHOT_SIZE.width || size.height !== SHOT_SIZE.height) {
        errs.push(`${file} is ${size.width}x${size.height}; shots must be ${SHOT_SIZE.width}x${SHOT_SIZE.height}`);
      }
      if (bytes.length > EVIDENCE.pngBytes) errs.push(`${file} is over ${EVIDENCE.pngBytes} bytes`);
    } else {
      if (!file.endsWith('.gif')) errs.push(`${file} must be a .gif`);
      if (!clipNames.has(e.clip)) errs.push(`${file} is for clip "${e.clip}", which the request does not ask for`);
      if (filedClips.has(e.clip)) errs.push(`clip "${e.clip}" has two files`);
      filedClips.add(e.clip);
      const info = gifInfo(bytes);
      if (!info.ok) errs.push(`${file}: ${info.reason}`);
      else {
        if (info.width !== CLIP_WIDTH) errs.push(`${file} is ${info.width} px wide; clips must be ${CLIP_WIDTH}`);
        if (info.seconds > EVIDENCE.gifSeconds) errs.push(`${file} runs ${info.seconds.toFixed(2)} s; the limit is ${EVIDENCE.gifSeconds} s`);
        if (info.fps > EVIDENCE.gifFps) errs.push(`${file} plays at ${info.fps.toFixed(1)} fps; the limit is ${EVIDENCE.gifFps}`);
      }
      if (bytes.length > EVIDENCE.gifBytes) errs.push(`${file} is over ${EVIDENCE.gifBytes} bytes`);
    }
  });

  const missing = Array.isArray(manifest.missing) ? manifest.missing : [];
  const missingNames = new Set();
  missing.forEach((m, k) => {
    if (!isObj(m) || typeof m.name !== 'string') { errs.push(`missing[${k}] needs a name`); return; }
    if (!shotNames.has(m.name) && !clipNames.has(m.name)) errs.push(`missing[${k}] "${m.name}" is not in the request`);
    if (missingNames.has(m.name)) errs.push(`"${m.name}" is listed in missing[] twice`);
    missingNames.add(m.name);
    if (typeof m.reason !== 'string' || !m.reason.trim()) errs.push(`missing "${m.name}" needs a reason`);
  });

  const cover = (kind, names, filed) => {
    for (const name of names) {
      const inFiles = filed.has(name);
      const inMissing = missingNames.has(name);
      if (inFiles && inMissing) errs.push(`${kind} "${name}" is in both files[] and missing[]`);
      else if (!inFiles && !inMissing) errs.push(`${kind} "${name}" is neither in files[] nor missing[]`);
    }
  };
  cover('shot', shotNames, filedShots);
  cover('clip', clipNames, filedClips);
  return errs;
}

function readManifest(dir) {
  return JSON.parse(readFileSync(join(dir, 'manifest.json'), 'utf8'));
}

/** Shot name to file bytes for one capture folder (only shots; clips are not compared pixel by pixel). */
function shotBytes(dir, manifest) {
  const out = new Map();
  for (const e of Array.isArray(manifest.files) ? manifest.files : []) {
    if (!isObj(e) || typeof e.shot !== 'string' || typeof e.file !== 'string' || !FILE_RE.test(e.file)) continue;
    const path = join(dir, e.file);
    out.set(e.shot, existsSync(path) ? readFileSync(path) : null);
  }
  return out;
}

/**
 * Compare two runs of the same request: the sim-state hashes must match exactly, and every shot pair is
 * compared against the pixel tolerance.
 */
export function compareRuns(dirA, dirB, tol = TOLERANCE) {
  const ma = readManifest(dirA);
  const mb = readManifest(dirB);
  const sim = sameSimState(ma.sim_state ?? [], mb.sim_state ?? []);
  const pa = shotBytes(dirA, ma);
  const pb = shotBytes(dirB, mb);
  const names = [...new Set([...pa.keys(), ...pb.keys()])];
  const pixels = names.map((name) => {
    const a = pa.get(name);
    const b = pb.get(name);
    if (!a || !b) {
      return { name, match: false, meanDiff: null, fracOver: null, reason: !a ? 'shot missing in the first run' : 'shot missing in the second run' };
    }
    return compareShots({ name, png: a }, { name, png: b }, tol);
  });
  return { sim, pixels };
}

/**
 * Calibration report across several runs of one request on one machine. Every pair is compared. Pairs
 * whose shots cannot be compared (missing, different size) are counted as `incomparable` and are left out
 * of the maxima. The result is a measurement, not a tolerance: the human who sets TOLERANCE applies the
 * margin.
 */
export function calibrate(dirs, tol = TOLERANCE) {
  if (!Array.isArray(dirs) || dirs.length < 2) throw new Error('calibrate needs at least two capture folders');
  const pairs = [];
  let maxMean = 0;
  let maxFrac = 0;
  let worstMean = null;
  let worstFrac = null;
  let simMismatch = 0;
  let incomparable = 0;
  for (let i = 0; i < dirs.length; i++) {
    for (let j = i + 1; j < dirs.length; j++) {
      const r = compareRuns(dirs[i], dirs[j], tol);
      pairs.push({ a: dirs[i], b: dirs[j], sim: r.sim, pixels: r.pixels });
      if (!r.sim.same) simMismatch++;
      for (const p of r.pixels) {
        if (p.meanDiff === null || p.fracOver === null) { incomparable++; continue; }
        if (p.meanDiff > maxMean) { maxMean = p.meanDiff; worstMean = { shot: p.name, a: dirs[i], b: dirs[j] }; }
        if (p.fracOver > maxFrac) { maxFrac = p.fracOver; worstFrac = { shot: p.name, a: dirs[i], b: dirs[j] }; }
      }
    }
  }
  return {
    runs: dirs.length,
    pairs,
    maxMean,
    maxFrac,
    worstMean,
    worstFrac,
    margin: CALIBRATION_MARGIN,
    withMargin: { mean: maxMean * CALIBRATION_MARGIN, frac: maxFrac * CALIBRATION_MARGIN },
    simMismatch,
    incomparable,
    calibrated: false,
  };
}
