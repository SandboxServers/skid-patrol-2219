// Line review: the weekly pure logic. Reads evidence (ledger runs per PR, nit items) and proposes
// factory changes with fixed rules. No network, no model: the caller supplies the evidence and does the I/O.
// Thresholds live here, in one place (issue #73 brief, amendment 7773156938).

export const THRESHOLDS = Object.freeze({
  windowDays: 7,
  repeatPrs: 3,            // repeated finding: the same nit class in 3+ distinct PRs within the window
  watchPrs: 2,             // watching: the same class in 2 PRs
  slowPrs: 3,              // slow to ship: 3+ PRs ...
  slowFixRounds: 3,        // ... each with 3+ fix rounds sharing a cause
  costlyShare: 0.25,       // costly stage: wasted spend >= 25% ...
  costlyRuns: 5,           // ... across >= 5 runs
  stalledChains: 2,        // stalled chain: 2+ chains stopped at the same step
  minPrs: 5,               // too little data: fewer than 5 PRs with a ledger
  minRuns: 20,             //   or fewer than 20 runs
  cooldownDays: 14,        // a merged or open line-review PR blocks its classes for 14 days
  maxProposals: 3,
  maxChangedLines: 200,
});

const DAY = 86400000;

// Forbidden for a line-review PR (brief): policy, hop and fix-round limits, label allowlist and gates, workflows, Story data, binaries.
const ALLOWED_FILES = [/^plugins\/skid-factory\/agents\/[^/]+\.md$/, /^factory\/tasks\/[^/]+\.md$/];

export function fileProblems(files) {
  return files.filter((f) => !ALLOWED_FILES.some((re) => re.test(f)));
}

export function inWindow(at, now, days = THRESHOLDS.windowDays) {
  const t = Date.parse(at);
  return Number.isFinite(t) && t <= now && t > now - days * DAY;
}

// Evidence shape (built by the CLI from the ledger and the nits issue):
//   prs:   [{ number, runs: [{ key, agent, hop, at, cost, stage, completed, fixRound }], halted?: bool, haltedAt?: agent }]
//   nits:  [{ key, rule, path, refs: [{ pr, key, at }] }]  (refs are reviewer run keys of the PR that raised the item)
export function detect({ prs, nits = [], now, days = THRESHOLDS.windowDays }) {
  const runs = prs.flatMap((p) => p.runs.filter((r) => inWindow(r.at, now, days)));
  const withLedger = prs.filter((p) => p.runs.some((r) => inWindow(r.at, now, days)));
  const enough = withLedger.length >= THRESHOLDS.minPrs && runs.length >= THRESHOLDS.minRuns;
  const out = { enough, sample: { prs: withLedger.length, runs: runs.length, days }, candidates: [], watching: [] };
  if (!enough) return out;

  // 1. Repeated finding: nits-keyed items only (itemKey), counted across distinct in-window PRs.
  for (const n of nits) {
    const refs = n.refs.filter((r) => inWindow(r.at, now, days));
    const pr = new Set(refs.map((r) => r.pr));
    const cls = `nit/${n.key}`;
    if (pr.size >= THRESHOLDS.repeatPrs) {
      out.candidates.push({ class_key: cls, signal: 'repeated', rule: n.rule, prs: [...pr], citations: refs.map((r) => r.key) });
    } else if (pr.size >= THRESHOLDS.watchPrs) {
      out.watching.push({ class_key: cls, signal: 'repeated', prs: [...pr] });
    }
  }

  // 2. Slow to ship: PRs with 3+ fix rounds, grouped by the common cause (most frequent non-completed outcome among fix runs).
  const slow = new Map();
  for (const p of prs) {
    const fix = p.runs.filter((r) => inWindow(r.at, now, days) && r.fixRound);
    if (fix.length < THRESHOLDS.slowFixRounds) continue;
    const causes = fix.filter((r) => !r.completed).map((r) => r.cause ?? 'unknown');
    const cause = mode(causes) ?? 'no-cause';
    if (!slow.has(cause)) slow.set(cause, []);
    slow.get(cause).push({ pr: p.number, key: fix[0].key });
  }
  for (const [cause, list] of slow) {
    if (list.length >= THRESHOLDS.slowPrs) {
      out.candidates.push({ class_key: `slow/${cause}`, signal: 'slow-to-ship', prs: list.map((x) => x.pr), citations: list.map((x) => x.key) });
    }
  }

  // 3. Costly stage: wasted spend (non-completed runs) per stage.
  const stages = new Map();
  for (const r of runs) {
    const s = stages.get(r.stage) ?? { runs: 0, total: 0, wasted: 0, keys: [] };
    s.runs += 1; s.total += r.cost ?? 0; if (!r.completed) { s.wasted += r.cost ?? 0; s.keys.push(r.key); }
    stages.set(r.stage, s);
  }
  for (const [stage, s] of stages) {
    const total = [...stages.values()].reduce((a, x) => a + x.total, 0);
    if (s.runs >= THRESHOLDS.costlyRuns && total > 0 && s.wasted / total >= THRESHOLDS.costlyShare) {
      out.candidates.push({ class_key: `cost/${stage}`, signal: 'costly-stage', prs: [], citations: s.keys.slice(0, 5) });
    }
  }

  // 4. Stalled chain: 2+ chains halted at the same step.
  const halted = new Map();
  for (const p of prs) if (p.halted && p.haltedAt) halted.set(p.haltedAt, [...(halted.get(p.haltedAt) ?? []), p.number]);
  for (const [step, list] of halted) {
    if (list.length >= THRESHOLDS.stalledChains) out.candidates.push({ class_key: `stall/${step}`, signal: 'stalled-chain', prs: list, citations: [] });
  }

  return out;
}

function mode(list) {
  const count = new Map();
  for (const x of list) count.set(x, (count.get(x) ?? 0) + 1);
  let best = null;
  for (const [k, v] of count) if (!best || v > best[1]) best = [k, v];
  return best ? best[0] : null;
}

// Keep citations that name a run key we actually have. Uncited or unknown citations are dropped.
export function checkCitations(proposal, knownKeys) {
  const cited = (proposal.evidence ?? []).filter((k) => knownKeys.has(k));
  return cited.length ? { ...proposal, evidence: cited } : null;
}

// Plan limits: at most 3 proposals and 200 changed lines per PR. Extras go in the report.
export function limitPlan(proposals, changedLines) {
  const kept = proposals.slice(0, THRESHOLDS.maxProposals);
  return { kept, extra: proposals.slice(THRESHOLDS.maxProposals), tooLarge: changedLines > THRESHOLDS.maxChangedLines };
}

// Cooldown: classes named in a merged or open line-review PR (hidden marker in its body) within 14 days.
export const PR_MARKER = /<!-- skid-factory:line-review (\{.*?\}) -->/;
export function coolingClasses(pulls, now) {
  const blocked = new Set();
  for (const p of pulls) {
    const at = Date.parse(p.merged_at ?? p.created_at ?? '');
    if (!Number.isFinite(at) || now - at > THRESHOLDS.cooldownDays * DAY) continue;
    const m = PR_MARKER.exec(p.body ?? '');
    if (!m) continue;
    try { for (const c of JSON.parse(m[1]).classes ?? []) blocked.add(c); } catch { /* malformed marker: ignore */ }
  }
  return blocked;
}

export function reportMarker(week) {
  return `<!-- skid-factory:line-review ${JSON.stringify({ week })} -->`;
}

export function prMarker(classes) {
  return `<!-- skid-factory:line-review ${JSON.stringify({ classes })} -->`;
}

/** The report issue's title for the window that ends on `date` (YYYY-MM-DD). One open report per window. */
export function reportTitle(date) {
  return `Line review: week ending ${date}`;
}

/** The pull request branch for a proposal set (one per date). */
export const lineBranch = (date) => `factory/line-review-${date}`;

/**
 * The deterministic report body: what the window counted, the candidates and the watch list. The model's notes (when it
 * ran) are appended by the caller. Pure, so the same evidence always renders the same text.
 */
export function renderReport(result, { date, extra = '' }) {
  const { enough, sample, candidates = [], watching = [] } = result;
  const lines = [
    `# ${reportTitle(date)}`,
    '',
    `Window: the last ${sample.days} days. Sample: ${sample.prs} pull request(s) with a ledger, ${sample.runs} run(s).`,
    '',
  ];
  if (!enough) {
    lines.push(`Too little data: a line review needs at least ${THRESHOLDS.minPrs} pull requests and ${THRESHOLDS.minRuns} runs. No proposals this week.`, '');
  } else {
    lines.push('## Candidates', '');
    if (!candidates.length) lines.push('None: no problem class crossed its threshold.', '');
    for (const c of candidates) {
      const prs = c.prs.length ? ` in ${c.prs.map((n) => `#${n}`).join(', ')}` : '';
      const cites = c.citations.length ? ` Evidence: ${c.citations.map((k) => `\`${k}\``).join(', ')}.` : '';
      lines.push(`- \`${c.class_key}\` (${c.signal})${prs}.${cites}`);
    }
    lines.push('');
    if (watching.length) {
      lines.push('## Watching', '');
      for (const w of watching) lines.push(`- \`${w.class_key}\` (${w.signal}) in ${w.prs.map((n) => `#${n}`).join(', ')}: below the threshold, not proposed.`);
      lines.push('');
    }
  }
  if (extra) lines.push(extra.trim(), '');
  lines.push(reportMarker(date));
  return lines.join('\n');
}
