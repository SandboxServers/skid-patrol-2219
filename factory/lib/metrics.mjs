// Lifecycle metrics: what the factory did from issue to merge, added up over many ledgers.
//
// Pure. No network, no filesystem, no clock. The caller fetches ledgers (scorecard-gh.mjs), Actions data
// (actions.mjs) and the load CSV text, and passes them in. Every figure is { n, d, pct }: the numerator, the
// denominator, and the percentage (null when d is 0). A figure with no data says so; it is never a silent 0.
//
// Definitions (assumptions are stated where they matter; the issue's open questions are listed in the PR):
// - a fix round is a run by review-fixer or build-doctor, or any run triggered by review.changes
// - a review is a run by code-reviewer or originality-reviewer; it is blocked when a fix round follows it
//   before the next review by the same agent (run telemetry carries no review verdict)
// - first-pass (strict): a merged PR with no fix round and no human commit; (loose): no fix round
// - an intervention is a human commit, human comment or factory:halted removal on a merged PR; approvals and
//   merges are gates, reported on their own
// - a run is wasted when its result was dropped or it did not end in a result
// - an incident is a dropped run, a failed publish, or a run that did not end in a result; it recovers
//   without inference when a later run of the same workflow run and agent (higher attempt) makes no model
//   call and ends in a result

const FIXERS = new Set(['review-fixer', 'build-doctor']);
const REVIEWERS = new Set(['code-reviewer', 'originality-reviewer']);
const FIX_EVENT = /(^|\.)review\.changes$/;
/** Load aliases, checked in order; the first column found wins. Names are normalised to lower_snake_case. */
export const LOAD_ALIASES = {
  time: ['time', 'timestamp', 'datetime', 'date_time', 'ts', 'at'],
  ram: ['free_ram_gb', 'ram_free_gb', 'free_ram_mb', 'ram_free_mb', 'free_ram', 'ram_free'],
  active: ['active_jobs', 'jobs_active', 'running_jobs', 'active', 'jobs'],
  cpu: ['cpu_pct', 'cpu_percent', 'cpu_util', 'cpu_usage_pct', 'cpu'],
  gpu: ['gpu_pct', 'gpu_percent', 'gpu_util', 'gpu_usage_pct', 'gpu'],
};
const REQUIRED_LOAD = ['time', 'ram', 'active'];

const r2 = (n) => Math.round(n * 100) / 100;
const sum = (xs) => xs.reduce((a, b) => a + b, 0);
const byAt = (a, b) => (Date.parse(a.at) || 0) - (Date.parse(b.at) || 0);

/** A ratio figure. pct is null when there is nothing to divide by. */
export const ratio = (n, d) => ({ n, d, pct: d ? Math.round((1000 * n) / d) / 10 : null });

/** Nearest-rank percentile of a list; null for an empty list. */
export function percentile(xs, p) {
  if (!xs.length) return null;
  const s = [...xs].sort((a, b) => a - b);
  return s[Math.max(0, Math.ceil((p / 100) * s.length) - 1)];
}

const median = (xs) => {
  if (!xs.length) return null;
  const s = [...xs].sort((a, b) => a - b);
  const m = Math.floor(s.length / 2);
  return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2;
};

export const isFixRun = (r) => FIXERS.has(r.agent) || FIX_EVENT.test(r.event ?? '');

/** The lifecycle stage a run belongs to. */
export function stageOf(r) {
  if (isFixRun(r)) return r.agent === 'build-doctor' ? 'build' : 'fix';
  switch (r.agent) {
    case 'triage': return 'triage';
    case 'spec-writer': return 'spec';
    case 'architect': return 'plan';
    case 'cpp-implementer':
    case 'content-builder': return 'implement';
    case 'test-engineer': return 'test';
    case 'code-reviewer':
    case 'originality-reviewer': return 'review';
    case 'perf-sentinel': return 'perf';
    default: return 'other';
  }
}

/** Blocking findings on one run, when the ledger recorded them (a number, or { blocking }). Null when unknown. */
export function blockingFindings(r) {
  if (typeof r.findings === 'number') return r.findings;
  return Number.isFinite(r.findings?.blocking) ? r.findings.blocking : null;
}

/** Each review in one item's runs, with whether a fix round followed it before the next review by that agent. */
export function reviewVerdicts(runs) {
  const rs = [...runs].sort(byAt);
  const out = [];
  rs.forEach((r, i) => {
    if (!REVIEWERS.has(r.agent)) return;
    let blocked = false;
    for (let j = i + 1; j < rs.length; j++) {
      if (rs[j].agent === r.agent) break;
      if (isFixRun(rs[j])) {
        blocked = true;
        break;
      }
    }
    out.push({ agent: r.agent, at: r.at, blocked, findings: blockingFindings(r) });
  });
  return out;
}

/** Figures over merged PRs: first-pass acceptance and human interventions. */
function prFigures(items) {
  const merged = items.filter((i) => i.kind === 'pr' && i.facts?.merged_at);
  const fixes = (i) => i.ledger.runs.filter(isFixRun).length;
  const humanCommits = (i) => (i.facts.commits ?? []).filter((c) => !c.bot).length;
  const interventions = (i) => humanCommits(i) + (i.facts.human_comments ?? 0) + (i.facts.halted_cleared ?? 0);
  const withCommits = merged.filter((i) => Array.isArray(i.facts.commits));
  const n = merged.length;
  const totalInterventions = sum(merged.map(interventions));
  return {
    merged: n,
    first_pass: {
      strict: ratio(merged.filter((i) => fixes(i) === 0 && humanCommits(i) === 0).length, n),
      loose: ratio(merged.filter((i) => fixes(i) === 0).length, n),
    },
    interventions: { n: totalInterventions, d: n, pct: null, mean: n ? r2(totalInterventions / n) : null },
    commits_known: ratio(withCommits.length, n),
    gates: {
      approvals: items.filter((i) => i.facts?.approved_at).length,
      merges: n,
    },
  };
}

/** Review figures over every run in every ledger. */
function reviewFigures(items) {
  const verdicts = items.flatMap((i) => reviewVerdicts(i.ledger.runs));
  const known = verdicts.filter((v) => v.findings != null);
  const findings = sum(known.map((v) => v.findings));
  return {
    blocked: ratio(verdicts.filter((v) => v.blocked).length, verdicts.length),
    findings_per_review: { n: findings, d: known.length, pct: null, mean: known.length ? r2(findings / known.length) : null },
    repeated_finding: { n: null, d: null, pct: null, note: 'needs #50 (finding identity)' },
  };
}

/** Queue and execution time by lane and stage. Queue time exists only where the Actions backfill ran. */
export function queueByStage(items) {
  const groups = new Map();
  for (const it of items) {
    for (const r of it.ledger.runs) {
      const lane = r.lane ?? 'unknown';
      const stage = stageOf(r);
      const key = `${lane}|${stage}`;
      const g = groups.get(key) ?? { lane, stage, runs: 0, queued: [], exec: [] };
      g.runs++;
      if (Number.isFinite(r.queued_s)) g.queued.push(r.queued_s);
      if (Number.isFinite(r.wall_s)) g.exec.push(r.wall_s);
      groups.set(key, g);
    }
  }
  return [...groups.values()]
    .sort((a, b) => `${a.lane}|${a.stage}`.localeCompare(`${b.lane}|${b.stage}`))
    .map((g) => ({
      lane: g.lane, stage: g.stage, runs: g.runs,
      queue: { n: g.queued.length, median: median(g.queued), p90: percentile(g.queued, 90) },
      exec: { n: g.exec.length, median: median(g.exec), p90: percentile(g.exec, 90) },
    }));
}

/** Spend, wasted spend (in cents, so the sums are exact), and model versus deterministic time. */
function spendFigures(runs) {
  const cents = (c) => Math.round(c * 100);
  const spend = sum(runs.map((r) => cents(r.cost)));
  const wasted = sum(runs.filter((r) => r.disposition === 'dropped' || r.outcome !== 'result').map((r) => cents(r.cost)));
  const wall = sum(runs.map((r) => r.wall_s ?? 0));
  const modelS = sum(runs.filter((r) => r.calls > 0).map((r) => r.wall_s ?? 0));
  return {
    usd: spend / 100,
    wasted_usd: ratio(wasted / 100, spend / 100),
    model_time: ratio(Math.round(modelS), Math.round(wall)),
    deterministic_s: Math.round(wall - modelS),
  };
}

/** Dropped results, publication failures, and incidents recovered without a model call. */
function recoveryFigures(items) {
  const runs = items.flatMap((i) => i.ledger.runs.map((r) => ({ ...r, _ledger: i.ledger })));
  const withDisposition = runs.filter((r) => r.disposition != null);
  const dropped = withDisposition.filter((r) => r.disposition === 'dropped');
  const reasons = {};
  for (const r of dropped) {
    const k = r.disposition_reason ?? 'unspecified';
    reasons[k] = (reasons[k] ?? 0) + 1;
  }
  const withPublish = runs.filter((r) => r.publish != null);
  const isFailed = (r) => typeof r.publish === 'object' && r.publish !== null;
  const failed = withPublish.filter(isFailed);

  const incident = (r) => r.disposition === 'dropped' || isFailed(r) || (r.outcome != null && r.outcome !== 'result');
  const incidents = runs.filter(incident);
  const recovered = incidents.filter((r) => {
    if (r.run_id == null || r.attempt == null) return false;
    return r._ledger.runs.some((s) => s.run_id === r.run_id && s.agent === r.agent
      && s.attempt > r.attempt && s.calls === 0 && s.outcome === 'result');
  });
  return {
    dropped: { by_reason: reasons, rate: ratio(dropped.length, withDisposition.length) },
    publish_failed: ratio(failed.length, withPublish.length),
    recovery: ratio(recovered.length, incidents.length),
  };
}

/** Reopened defects: closed issues that were reopened after closing, counted against the closed issues. */
function reopenedFigures(items) {
  const closed = items.filter((i) => i.kind === 'issue' && i.facts?.closed_at);
  const reopened = closed.filter((i) => (i.facts.reopened ?? 0) > 0);
  return { ...ratio(reopened.length, closed.length), numbers: reopened.map((i) => i.number) };
}

/**
 * Parse a load CSV (free RAM, CPU, GPU and active jobs over time). Header names are matched through LOAD_ALIASES,
 * case-insensitively. Required: a time column, active jobs and free RAM. RAM in GB unless the column name ends in
 * _mb; a bare name is read as GB. Rows that do not parse are counted in `malformed` and skipped.
 * Returns { ok: false, error } for a missing text, an empty file, or missing required columns.
 */
export function parseLoad(text) {
  if (text == null) return { ok: false, error: 'missing: no load file' };
  const lines = String(text).split(/\r?\n/).filter((l) => l.trim() !== '');
  if (!lines.length) return { ok: false, error: 'empty: load file has no header' };
  const headers = lines[0].split(',').map((h) => h.trim().replace(/^"|"$/g, '').toLowerCase().replace(/[\s-]+/g, '_'));
  const col = {};
  const found = {};
  for (const [field, names] of Object.entries(LOAD_ALIASES)) {
    const name = names.find((n) => headers.includes(n));
    if (name) {
      col[field] = headers.indexOf(name);
      found[field] = name;
    }
  }
  const missing = REQUIRED_LOAD.filter((f) => col[f] == null);
  if (missing.length) return { ok: false, error: `missing columns: ${missing.join(', ')}` };
  const ramScale = found.ram.endsWith('_mb') ? 1 / 1024 : 1;

  const rows = [];
  let malformed = 0;
  for (const line of lines.slice(1)) {
    const cells = line.split(',').map((c) => c.trim().replace(/^"|"$/g, ''));
    const t = Date.parse(cells[col.time]);
    const num = (field) => {
      const c = cells[col[field]];
      if (c === undefined || c === '') return undefined;
      const v = Number(c);
      return Number.isFinite(v) ? v : NaN;
    };
    const active = num('active');
    const ram = num('ram');
    const cpu = col.cpu == null ? undefined : num('cpu');
    const gpu = col.gpu == null ? undefined : num('gpu');
    const bad = cells.length !== headers.length || !Number.isFinite(t)
      || !Number.isFinite(active) || !Number.isFinite(ram) || Number.isNaN(cpu) || Number.isNaN(gpu);
    if (bad || active == null || ram == null) {
      malformed++;
      continue;
    }
    rows.push({ t, active, ram_gb: ram * ramScale, cpu, gpu });
  }
  if (!rows.length) return { ok: false, error: `empty: no valid rows (${malformed} malformed)` };
  return { ok: true, rows, malformed, columns: found, lines: lines.length - 1 };
}

const meanOf = (xs) => (xs.length ? sum(xs) / xs.length : null);

/**
 * Hourly load summary from a parsed load file. Levels count the hours whose busiest sample had 0, 1, 2 or 3+
 * active jobs. `editor_slots` is descriptive only: how many editor sessions of editorRamGb the 5th-percentile
 * free RAM could hold. It is not a recommendation.
 */
export function loadSummary(parsed, { editorRamGb = null } = {}) {
  if (!parsed?.ok) return null;
  const byHour = new Map();
  for (const r of parsed.rows) {
    const h = new Date(r.t).toISOString().slice(0, 13);
    byHour.set(h, [...(byHour.get(h) ?? []), r]);
  }
  const levels = { 0: 0, 1: 0, 2: 0, '3+': 0 };
  for (const rs of byHour.values()) {
    const max = Math.max(...rs.map((r) => r.active));
    levels[max >= 3 ? '3+' : String(max)]++;
  }
  const rows = parsed.rows;
  const ram = rows.map((r) => r.ram_gb);
  const cpu = rows.map((r) => r.cpu).filter((v) => v !== undefined);
  const gpu = rows.map((r) => r.gpu).filter((v) => v !== undefined);
  const ramP5 = percentile(ram, 5);
  return {
    samples: rows.length,
    malformed: parsed.malformed,
    hours: byHour.size,
    levels,
    active_mean: r2(meanOf(rows.map((r) => r.active))),
    ram_free_p5_gb: r2(ramP5),
    ram_free_min_gb: r2(Math.min(...ram)),
    cpu: cpu.length ? { mean: r2(meanOf(cpu)), p95: r2(percentile(cpu, 95)) } : null,
    gpu: gpu.length ? { mean: r2(meanOf(gpu)), p95: r2(percentile(gpu, 95)) } : null,
    editor_slots: editorRamGb ? Math.floor(ramP5 / editorRamGb) : null,
    editor_ram_gb: editorRamGb,
  };
}

/** All figures, over items [{ number, kind, ledger, facts }]. `load` is the parseLoad() result, or null. */
export function lifecycle(items, { load = null, editorRamGb = null } = {}) {
  const all = items.flatMap((i) => i.ledger.runs);
  const pr = prFigures(items);
  const rev = reviewFigures(items);
  const rec = recoveryFigures(items);
  const spend = spendFigures(all);
  return {
    items: items.length,
    runs: all.length,
    calls: sum(all.map((r) => r.calls ?? 0)),
    usd: spend.usd,
    merged: pr.merged,
    first_pass: pr.first_pass,
    reviews: { blocked: rev.blocked, findings_per_review: rev.findings_per_review },
    repeated_finding: rev.repeated_finding,
    interventions: pr.interventions,
    commits_known: pr.commits_known,
    gates: pr.gates,
    queue: { coverage: ratio(all.filter((r) => Number.isFinite(r.queued_s)).length, all.length), by_stage: queueByStage(items) },
    time: { model: spend.model_time, deterministic_s: spend.deterministic_s },
    spend: { usd: spend.usd, wasted: spend.wasted_usd },
    dropped: rec.dropped,
    publish_failed: rec.publish_failed,
    recovery: rec.recovery,
    reopened: reopenedFigures(items),
    load: loadSummary(load, { editorRamGb }),
    load_error: load && !load.ok ? load.error : (load == null ? 'no load file given' : null),
  };
}

const fmt = (r) => {
  if (!r) return '–';
  if (r.note) return `– (${r.note})`;
  if (!r.d) return `– (0/0)`;
  return `${r.n}/${r.d} (${r.pct}%)`;
};
const usd = (n) => `$${Number(n ?? 0).toFixed(2)}`;
const cellOr = (v, unit = '') => (v == null ? '–' : `${v}${unit}`);

/** The report as markdown: a workflow summary or an artifact. Every rate shows its numerator and denominator. */
export function renderMetrics(m) {
  const L = ['# Factory lifecycle metrics', '',
    `${m.items} item(s), ${m.runs} run(s), ${m.calls} model call(s), est. ${usd(m.usd)}, ${m.merged} merged PR(s). Each rate is shown as numerator/denominator.`, ''];

  L.push('## Delivery', '', '| Figure | Value |', '|---|---|',
    `| First-pass acceptance, strict (no fix round, no human commit) | ${fmt(m.first_pass.strict)} |`,
    `| First-pass acceptance, loose (no fix round) | ${fmt(m.first_pass.loose)} |`,
    `| Reviews blocked (a fix round followed) | ${fmt(m.reviews.blocked)} |`,
    `| Blocking findings per review | ${m.reviews.findings_per_review.d ? `${m.reviews.findings_per_review.n} over ${m.reviews.findings_per_review.d} review(s), mean ${m.reviews.findings_per_review.mean}` : '– (0/0)'} |`,
    `| Repeated-finding rate | ${fmt(m.repeated_finding)} |`,
    `| Human interventions per merged PR | ${m.interventions.d ? `${m.interventions.n}/${m.interventions.d} merged PR(s), mean ${m.interventions.mean}` : '– (0/0)'} |`,
    `| Merged PRs with commit data | ${fmt(m.commits_known)} |`,
    `| Gates (not interventions): approvals / merges | ${m.gates.approvals} / ${m.gates.merges} |`,
    `| Reopened defects | ${fmt(m.reopened)}${m.reopened.numbers.length ? ` (${m.reopened.numbers.map((n) => `#${n}`).join(', ')})` : ''} |`,
    '');

  L.push('## Cost and time', '', '| Figure | Value |', '|---|---|',
    `| Spend, est. | ${usd(m.spend.usd)} |`,
    `| Wasted spend (dropped or not ended in a result) | ${usd(m.spend.wasted.n)} of ${usd(m.spend.wasted.d)} (${m.spend.wasted.pct ?? '–'}%${m.spend.wasted.d ? '' : ', 0/0'}) |`,
    `| Model time (runs with model calls) | ${m.time.model.n} s of ${m.time.model.d} s (${m.time.model.pct ?? '–'}%) |`,
    `| Deterministic time (runs without model calls) | ${m.time.deterministic_s} s |`,
    '');

  if (m.queue.by_stage.length) {
    L.push('## Queue and execution by lane and stage', '',
      `Queue time covers ${fmt(m.queue.coverage)} of runs (from the Actions backfill).`, '',
      '| Lane | Stage | Runs | Queue median (s) | Queue p90 (s) | Exec median (s) | Exec p90 (s) |', '|---|---|--:|--:|--:|--:|--:|');
    for (const g of m.queue.by_stage) {
      L.push(`| ${g.lane} | ${g.stage} | ${g.runs} | ${cellOr(g.queue.median)} | ${cellOr(g.queue.p90)} | ${cellOr(g.exec.median)} | ${cellOr(g.exec.p90)} |`);
    }
    L.push('');
  }

  L.push('## Recovery and publication', '', '| Figure | Value |', '|---|---|',
    `| Dropped results (by disposition) | ${fmt(m.dropped.rate)}${Object.keys(m.dropped.by_reason).length ? ` ${Object.entries(m.dropped.by_reason).map(([k, v]) => `${k}: ${v}`).join(', ')}` : ''} |`,
    `| Publication failures | ${fmt(m.publish_failed)} |`,
    `| Incidents recovered without inference | ${fmt(m.recovery)} |`,
    '');

  L.push('## Runner load', '');
  if (m.load) {
    const l = m.load;
    L.push('| Figure | Value |', '|---|---|',
      `| Samples / hours | ${l.samples} / ${l.hours} (${l.malformed} malformed row(s) skipped) |`,
      `| Hours by busiest active jobs: 0 / 1 / 2 / 3+ | ${l.levels[0]} / ${l.levels[1]} / ${l.levels[2]} / ${l.levels['3+']} |`,
      `| Active jobs, mean | ${cellOr(l.active_mean)} |`,
      `| Free RAM (GB), 5th percentile / minimum | ${cellOr(l.ram_free_p5_gb)} / ${cellOr(l.ram_free_min_gb)} |`,
      `| CPU %, mean / p95 | ${l.cpu ? `${l.cpu.mean} / ${l.cpu.p95}` : '–'} |`,
      `| GPU %, mean / p95 | ${l.gpu ? `${l.gpu.mean} / ${l.gpu.p95}` : '–'} |`);
    if (l.editor_ram_gb) L.push(`| Editor slots of ${l.editor_ram_gb} GB that the 5th-percentile free RAM would hold (descriptive) | ${cellOr(l.editor_slots)} |`);
    L.push('');
  } else {
    L.push(`No load data: ${m.load_error}.`, '');
  }
  return L.join('\n');
}
