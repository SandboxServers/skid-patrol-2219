// Frame classification for scripts/unreal/perf.ps1. A CSV capture starts with shader, PSO and streaming
// work that is not play, so this splits the rows into load, warm-up and gameplay frames. Only gameplay
// frames feed the report's max, hitch count and p95 gate. The thresholds come from factory/perf-budget.json
// (passed in, not hard-coded here). Pure functions: tests/perf-frames.test.mjs covers them.
//
// Rules (frame times in ms, rows in capture order):
// - load:    FrameTime >= load_frame_ms, anywhere in the capture.
// - warm-up: the leading run of frames that are over warmup_median_factor x the median of the whole capture.
//            warmup_min_seconds bounds how far the run may extend: a warm-up frame must start within that
//            much frame time of the start or of the last load frame. Load frames do not end the run.
//            A clean capture has no warm-up frames.
// - gameplay: every other frame. A gameplay hitch is one at or above hitch_ms.
// If fewer than min_gameplay_frames gameplay frames remain, the capture is "failed": an all-load run is never a pass.
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const round2 = (x) => Math.round(x * 100) / 100;

function numOrNull(x) {
  if (x === null || x === undefined || x === '') return null;
  const n = Number(x);
  return Number.isFinite(n) ? n : null;
}

/** Median of plain numbers, or null when there are none. */
export function median(values) {
  if (!values.length) return null;
  const v = [...values].sort((a, b) => a - b);
  const mid = v.length >> 1;
  return v.length % 2 ? v[mid] : (v[mid - 1] + v[mid]) / 2;
}

/** avg, p95 and max of plain numbers. The p95 rule is the one the gate has always used. */
export function summarize(values) {
  if (!values.length) return null;
  const v = [...values].sort((a, b) => a - b);
  const n = v.length;
  const sum = v.reduce((s, x) => s + x, 0);
  return { avg: round2(sum / n), p95: round2(v[Math.min(n - 1, Math.ceil(n * 0.95) - 1)]), max: round2(v[n - 1]) };
}

const REQUIRED = ['load_frame_ms', 'warmup_min_seconds', 'warmup_median_factor', 'hitch_ms', 'min_gameplay_frames'];

/**
 * @param {Array<object>} rawRows  CSV rows with FrameTime, GameThreadTime, RenderThreadTime, GPUTime.
 * @param {object} t               the thresholds from factory/perf-budget.json.
 * @returns {object} the report fields for the capture (status is 'ok' or 'failed').
 */
export function classifyFrames(rawRows, t) {
  for (const k of REQUIRED) {
    if (!Number.isFinite(Number(t?.[k]))) throw new Error(`perf thresholds: ${k} is missing or not a number`);
  }
  const rows = rawRows
    .map((r) => ({ ft: numOrNull(r.FrameTime), game: numOrNull(r.GameThreadTime), render: numOrNull(r.RenderThreadTime), gpu: numOrNull(r.GPUTime) }))
    .filter((r) => r.ft !== null);
  const n = rows.length;
  const med = median(rows.map((r) => r.ft));
  const kind = new Array(n).fill('gameplay');
  const warmupWindowMs = Number(t.warmup_min_seconds) * 1000;
  const warmupAboveMs = Number(t.warmup_median_factor) * (med ?? 0);
  let inRun = true;
  let sinceReset = 0; // frame time since the last load frame, or since the capture started
  for (let i = 0; i < n; i++) {
    const ft = rows[i].ft;
    if (ft >= Number(t.load_frame_ms)) { kind[i] = 'load'; sinceReset = 0; continue; }
    if (inRun && ft > warmupAboveMs && sinceReset < warmupWindowMs) { kind[i] = 'warmup'; sinceReset += ft; continue; }
    inRun = false;
  }

  let framesLoad = 0;
  let framesWarmup = 0;
  let excludedMs = 0;
  let excludedMaxMs = 0;
  const gameplay = [];
  for (let i = 0; i < n; i++) {
    if (kind[i] === 'gameplay') { gameplay.push(rows[i]); continue; }
    if (kind[i] === 'load') framesLoad++; else framesWarmup++;
    excludedMs += rows[i].ft;
    excludedMaxMs = Math.max(excludedMaxMs, rows[i].ft);
  }

  const gpFrames = gameplay.map((r) => r.ft);
  const frame = summarize(gpFrames);
  const column = (key) => summarize(gameplay.map((r) => r[key]).filter((v) => v !== null));
  const excluded = framesLoad + framesWarmup;
  const enough = gameplay.length >= Number(t.min_gameplay_frames);
  const report = {
    status: enough ? 'ok' : 'failed',
    frames_total: n,
    frames_load: framesLoad,
    frames_warmup: framesWarmup,
    load_ms: round2(excludedMs),
    load_max_ms: round2(excludedMaxMs),
    frame_all_max_ms: n ? round2(rows.reduce((m, r) => Math.max(m, r.ft), 0)) : null,
    hitch_ms: Number(t.hitch_ms),
    min_gameplay_frames: Number(t.min_gameplay_frames),
    gameplay: {
      frames: gameplay.length,
      avg: frame?.avg ?? null,
      p95: frame?.p95 ?? null,
      max: frame?.max ?? null,
      hitches: gpFrames.filter((v) => v >= Number(t.hitch_ms)).length,
    },
    frame,
    game: column('game'),
    render: column('render'),
    gpu: column('gpu'),
  };
  if (!enough) {
    report.reason = n === 0
      ? 'the CSV has no frame rows'
      : `only ${gameplay.length} gameplay frames after excluding ${excluded} load/warm-up frames; at least ${t.min_gameplay_frames} are needed`;
  }
  return report;
}

// CLI: node scripts/unreal/perf-frames.mjs <input.json>  (prints the classification as JSON)
// input.json is { "thresholds": {...budget fields...}, "rows": [ { FrameTime, GameThreadTime, RenderThreadTime, GPUTime } ] }
if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const input = JSON.parse(readFileSync(process.argv[2], 'utf8').replace(/^﻿/, ''));
  process.stdout.write(JSON.stringify(classifyFrames(input.rows ?? [], input.thresholds ?? {})));
}
