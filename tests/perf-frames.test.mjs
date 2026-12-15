import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { classifyFrames, median, summarize } from '../scripts/unreal/perf-frames.mjs';
import { perfStatus, perfReport } from '../factory/lib/effects.mjs';

const budget = JSON.parse(readFileSync(new URL('../factory/perf-budget.json', import.meta.url), 'utf8'));
const T = {
  load_frame_ms: budget.load_frame_ms,
  warmup_min_seconds: budget.warmup_min_seconds,
  warmup_median_factor: budget.warmup_median_factor,
  hitch_ms: budget.hitch_ms,
  min_gameplay_frames: budget.min_gameplay_frames,
};

const row = (ft, extra = {}) => ({ FrameTime: String(ft), GameThreadTime: String(ft / 2), RenderThreadTime: String(ft / 3), GPUTime: String(ft / 4), ...extra });
const steady = (n, ft = 2.9) => Array.from({ length: n }, () => row(ft));
// The old gate's p95 rule, applied to every frame: the no-spike result must match it.
const oldP95 = (values) => { const v = [...values].sort((a, b) => a - b); return v[Math.min(v.length - 1, Math.ceil(v.length * 0.95) - 1)]; };

test('perf-budget.json carries the frame-classification thresholds', () => {
  assert.equal(budget.load_frame_ms, 250);
  assert.equal(budget.warmup_min_seconds, 0.5);
  assert.equal(budget.warmup_median_factor, 3);
  assert.equal(budget.hitch_ms, 33.3);
  assert.equal(budget.min_gameplay_frames, 120);
  assert.equal(budget.budget_ms, 16.67, 'the gate budget is unchanged');
  assert.equal(budget.workstation_budget_ms, 8.0, 'the workstation budget is unchanged');
});

test('classifyFrames refuses to run without its thresholds', () => {
  assert.throws(() => classifyFrames(steady(200), { ...T, load_frame_ms: undefined }), /load_frame_ms/);
});

test('median and summarize keep the old p95 rule', () => {
  assert.equal(median([3, 1, 2]), 2);
  assert.equal(median([4, 1, 2, 3]), 2.5);
  assert.equal(median([]), null);
  const v = Array.from({ length: 37 }, (_, i) => 1 + ((i * 7) % 13) / 3);
  assert.equal(summarize(v).p95, Math.round(oldP95(v) * 100) / 100);
  assert.equal(summarize(v).max, Math.round(Math.max(...v) * 100) / 100);
});

test('a startup spike is load and warm-up; gameplay max stays near steady frames', () => {
  // 240 ms is under load_frame_ms (250), so it is warm-up; the 10 s frame is the only load frame.
  const rows = [row(10000), row(240), row(180), row(120), ...steady(600)];
  const r = classifyFrames(rows, T);
  assert.equal(r.status, 'ok');
  assert.equal(r.frames_total, 604);
  assert.equal(r.frames_load, 1);
  assert.equal(r.frames_warmup, 3);
  assert.equal(r.load_ms, 10540);
  assert.equal(r.load_max_ms, 10000);
  assert.equal(r.frame_all_max_ms, 10000);
  assert.equal(r.gameplay.frames, 600);
  assert.ok(r.gameplay.max < 10, `gameplay max ${r.gameplay.max} should be near the steady frames`);
  assert.equal(r.gameplay.max, 2.9);
  assert.equal(r.gameplay.hitches, 0);
});

test('a 120 ms frame mid-run is one gameplay hitch, not excluded', () => {
  const rows = [...steady(300), row(120), ...steady(300)];
  const r = classifyFrames(rows, T);
  assert.equal(r.frames_load, 0);
  assert.equal(r.frames_warmup, 0);
  assert.equal(r.gameplay.frames, 601);
  assert.equal(r.gameplay.hitches, 1);
  assert.equal(r.gameplay.max, 120);
});

test('a clean capture has zero excluded frames and the old stats on every frame', () => {
  const rows = Array.from({ length: 600 }, (_, i) => row(2.5 + ((i * 7) % 11) * 0.3));
  const r = classifyFrames(rows, T);
  const all = rows.map((x) => Number(x.FrameTime));
  assert.equal(r.frames_load, 0);
  assert.equal(r.frames_warmup, 0);
  assert.equal(r.load_ms, 0);
  assert.equal(r.gameplay.frames, 600);
  assert.equal(r.frame.p95, Math.round(oldP95(all) * 100) / 100);
  assert.equal(r.gameplay.p95, r.frame.p95);
  assert.equal(r.frame.max, Math.round(Math.max(...all) * 100) / 100);
});

test('the warm-up run is bounded by warmup_min_seconds', () => {
  // Median is 2.9, so the threshold is 8.7 ms. Slow frames of 20 ms count while the frame time since the start
  // is under 0.5 s: 25 frames (500 ms). The rest of the slow frames are gameplay.
  const slow = Array.from({ length: 40 }, () => row(20));
  const r = classifyFrames([...slow, ...steady(600)], T);
  assert.equal(r.frames_warmup, 25, 'the run is bounded to 0.5 s of frame time (25 x 20 ms)');
  assert.equal(r.gameplay.frames, 600 + 15);
});

test('an all-load capture fails and never passes', () => {
  const r = classifyFrames(Array.from({ length: 200 }, () => row(300)), T);
  assert.equal(r.status, 'failed');
  assert.equal(r.frames_load, 200);
  assert.match(r.reason, /only 0 gameplay frames/);
});

test('fewer than min_gameplay_frames gameplay frames fail; the minimum passes', () => {
  assert.equal(classifyFrames(steady(119), T).status, 'failed');
  assert.equal(classifyFrames(steady(120), T).status, 'ok');
  assert.match(classifyFrames(steady(119), T).reason, /at least 120/);
});

test('an empty capture fails with a reason', () => {
  const r = classifyFrames([], T);
  assert.equal(r.status, 'failed');
  assert.equal(r.frames_total, 0);
  assert.match(r.reason, /no frame rows/);
});

test('the p95 gate is over gameplay only; a gameplay p95 over the workstation budget is a failure', () => {
  const r = classifyFrames([row(10000), ...Array.from({ length: 200 }, () => row(10))], T);
  assert.equal(r.gameplay.p95, 10);
  const perf = { ...r, sha: 'abc123', map: '/Game/Maps/L_Harborline_Course', budget_ms: budget.workstation_budget_ms };
  assert.equal(perfStatus(perf, { headSha: 'abc123' }).state, 'failure');
  const report = perfReport(perf, { headSha: 'abc123' });
  assert.equal(report.within_budget, false);
  assert.equal(report.frame_ms, 10);
});

test('perfReport shows the gameplay max and the Excluded line when frames were excluded', () => {
  const r = classifyFrames([row(10000), row(300), ...steady(600)], T);
  const perf = { ...r, sha: 'abc123def456', map: '/Game/Maps/L_Harborline_Course', resolution: '2560x1440', frames: r.frames_total, budget_ms: 16.67, hitch_ms: budget.hitch_ms };
  const report = perfReport(perf, { headSha: 'abc123def456' });
  assert.match(report.report_markdown, /\| Frame \| [\d.]+ \| [\d.]+ \| 2\.9 \|/);
  assert.match(report.report_markdown, /Gameplay: 600 frames, 0 hitches \(≥ 33\.3 ms\), max 2\.9 ms\. Excluded: 2 load\/warm-up frames \(10300 ms, longest 10000 ms\)\./);
  assert.equal(report.within_budget, true);
});

test('perfReport omits the Excluded clause on a clean capture', () => {
  const r = classifyFrames(steady(300), T);
  const perf = { ...r, sha: 'abc123def456', budget_ms: 16.67 };
  const report = perfReport(perf, { headSha: 'abc123def456' });
  assert.match(report.report_markdown, /Gameplay: 300 frames, 0 hitches/);
  assert.doesNotMatch(report.report_markdown, /Excluded/);
});

test('an old-format latest.json still renders and gates', () => {
  const old = {
    status: 'ok', sha: 'abc123def456', map: '/Game/Maps/L_Harborline_Course', resolution: '2560x1440', frames: 3600,
    budget_ms: 16.67,
    frame: { avg: 12.1, p95: 14.2, max: 40.0 },
    game: { avg: 6.0, p95: 7.0, max: 20.0 },
    render: { avg: 5.0, p95: 6.0, max: 15.0 },
    gpu: { avg: 9.0, p95: 10.0, max: 18.0 },
  };
  const report = perfReport(old, { headSha: 'abc123def456' });
  assert.match(report.report_markdown, /\| Frame \| 12.1 \| 14.2 \| 40 \|/);
  assert.doesNotMatch(report.report_markdown, /Gameplay:/);
  assert.equal(report.within_budget, true);
  assert.equal(report.frame_ms, 14.2);
  assert.equal(perfStatus({ ...old, budget_ms: 8 }, { headSha: 'abc123def456' }).state, 'failure');
});
