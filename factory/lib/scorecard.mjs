// Scorecards: what a piece of factory work cost and how it went, kept on the issue or PR itself.
//
// Every agent run already writes out/run.json. The apply job folds each one into a ledger carried by one
// sticky comment per issue or PR (a hidden JSON block, plus a table for humans), so the record outlives
// artifact retention and needs no new infrastructure. `report` adds the ledgers up for retros.
// Nothing here calls a model, and nothing here decides anything: it only measures.

export const SCORECARD_TAG = 'skid-factory:scorecard';
const LEDGER_RE = new RegExp(`<!-- ${SCORECARD_TAG} (\\{[\\s\\S]*?\\}) -->`);
const MAX_RUNS = 100;
/** GitHub rejects comments over 65,536 characters; stay well under with the table and prose. */
export const MAX_BODY = 60000;

/** The fields of one run worth keeping. */
export function runEntry(t) {
  const u = t.usage ?? {};
  return {
    key: `${t.run_id ?? `local-${t.started_at ?? ''}`}:${t.run_attempt ?? 1}:${t.agent}:${t.hop ?? 0}`,
    agent: t.agent, model: t.model, effort: t.effort, lane: t.lane ?? null, hop: t.hop ?? null, event: t.event ?? null,
    outcome: t.outcome, at: t.started_at, sha: t.subject?.head_sha ?? null,
    wall_s: Math.round((t.wall_ms ?? 0) / 100) / 10, calls: t.model_calls ?? 0, turns: t.num_turns ?? 0,
    cost: Number(t.cost_usd ?? 0), tin: u.input_tokens ?? 0, tout: u.output_tokens ?? 0,
    cread: u.cache_read_input_tokens ?? 0, cwrite: u.cache_creation_input_tokens ?? 0,
  };
}

/** The ledger travels inside an HTML comment, so nothing in it may close the comment or open a tag. */
export const ledgerMarker = (ledger) => `<!-- ${SCORECARD_TAG} ${JSON.stringify(ledger).replace(/</g, '\\u003c').replace(/>/g, '\\u003e')} -->`;

export function parseLedger(body) {
  const m = LEDGER_RE.exec(body ?? '');
  if (!m) return { v: 1, runs: [] };
  try { const l = JSON.parse(m[1]); return { v: 1, runs: Array.isArray(l.runs) ? l.runs : [] }; } catch { return { v: 1, runs: [] }; }
}

/** Combine ledgers (duplicate cards, a racing writer): each run once, oldest first. */
export function mergeLedgers(...ledgers) {
  const seen = new Map();
  for (const l of ledgers) for (const r of l.runs) if (!seen.has(r.key)) seen.set(r.key, r);
  return { v: 1, runs: [...seen.values()].sort((a, b) => String(a.at).localeCompare(String(b.at))).slice(-MAX_RUNS) };
}

/** Add a run, once: a re-delivered job must not count twice. */
export function addRun(ledger, entry) {
  const runs = ledger.runs.some((r) => r.key === entry.key) ? ledger.runs : [...ledger.runs, entry];
  return { v: 1, runs: runs.slice(-MAX_RUNS) };
}

const sum = (xs) => xs.reduce((a, b) => a + b, 0);
const r2 = (n) => Math.round(n * 100) / 100;

/** Totals, and the same per agent. Cache hit is the share of input tokens served from the cache. */
export function summarize(runs) {
  const roll = (rs) => {
    const input = sum(rs.map((r) => r.tin + r.cread + r.cwrite));
    return {
      runs: rs.length, calls: sum(rs.map((r) => r.calls)), cost: r2(sum(rs.map((r) => r.cost))), wall_s: Math.round(sum(rs.map((r) => r.wall_s))),
      turns: sum(rs.map((r) => r.turns)), tokens_out: sum(rs.map((r) => r.tout)), cache_hit: input ? Math.round((100 * sum(rs.map((r) => r.cread))) / input) : null,
      failed: rs.filter((r) => r.outcome !== 'result').length,
    };
  };
  const by = {};
  for (const r of runs) (by[`${r.agent} (${r.model}/${r.effort})`] ??= []).push(r);
  return { total: roll(runs), byAgent: Object.entries(by).map(([k, rs]) => ({ agent: k, ...roll(rs) })).sort((a, b) => b.cost - a.cost) };
}

const hours = (a, b) => (a && b ? Math.round(((Date.parse(b) - Date.parse(a)) / 36e5) * 10) / 10 : null);
const FIXERS = new Set(['review-fixer', 'build-doctor']);

/**
 * Process facts that GitHub already knows. `facts` is what the CLI fetched:
 * { kind, created_at, merged_at?, closed_at?, approved_at?, commits?: [{author, bot}], reviews?: n, files?, additions?, deletions? }.
 * Rework is what a human had to do or what the factory had to redo: human commits, fix runs.
 */
export function processFacts(facts, runs) {
  const out = {};
  const end = facts.merged_at ?? facts.closed_at ?? null;
  out.open_h = hours(facts.created_at, end ?? new Date().toISOString());
  out.state = facts.merged_at ? 'merged' : facts.closed_at ? 'closed' : 'open';
  if (facts.approved_at) out.approval_wait_h = hours(facts.created_at, facts.approved_at);
  if (facts.commits) {
    out.commits = facts.commits.length;
    out.human_commits = facts.commits.filter((c) => !c.bot).length;
  }
  if (facts.reviews != null) out.factory_reviews = facts.reviews;
  if (facts.files != null) out.diff = `${facts.files} files, +${facts.additions ?? 0}/-${facts.deletions ?? 0}`;
  out.fix_runs = runs.filter((r) => FIXERS.has(r.agent) || (/(^|\.)review\.changes$/.test(r.event ?? '') && !FIXERS.has(r.agent))).length;
  return out;
}

const usd = (n) => `$${n.toFixed(2)}`;
const cell = (v) => (v == null ? '–' : String(v));

export function render({ ledger, facts, subject }) {
  const s = summarize(ledger.runs);
  const p = processFacts(facts ?? {}, ledger.runs);
  const lines = [`## Scorecard`, ''];
  const t = s.total;
  lines.push(`**${t.runs} run(s), ${t.calls} model call(s), est. ${usd(t.cost)}, ${t.wall_s} s of agent time**${t.cache_hit != null ? `, cache hit ${t.cache_hit}%` : ''}${t.failed ? `, ${t.failed} run(s) stopped or failed` : ''}.`, '');
  if (s.byAgent.length) {
    lines.push('| Agent (model/effort) | Runs | Calls | Cost | Agent time | Turns | Cache hit | Failed |', '|---|--:|--:|--:|--:|--:|--:|--:|');
    for (const a of s.byAgent) lines.push(`| ${a.agent} | ${a.runs} | ${a.calls} | ${usd(a.cost)} | ${a.wall_s} s | ${a.turns} | ${a.cache_hit == null ? '–' : `${a.cache_hit}%`} | ${a.failed} |`);
    lines.push('');
  }
  const facts2 = [
    ['State', p.state], ['Open time (h)', p.open_h], ['Wait for approval (h)', p.approval_wait_h],
    ['Commits (human)', p.commits != null ? `${p.commits} (${p.human_commits})` : null], ['Factory reviews', p.factory_reviews], ['Fix runs', p.fix_runs || null], ['Diff', p.diff],
  ].filter(([, v]) => v != null);
  if (facts2.length) lines.push('| Process | |', '|---|---|', ...facts2.map(([k, v]) => `| ${k} | ${cell(v)} |`), '');
  lines.push('<sub>Costs are the CLI\'s estimates. Human commits and fix runs approximate rework. Written by the factory from run telemetry and GitHub; no model was called.</sub>');
  lines.push(ledgerMarker(ledger));
  return lines.join('\n');
}

/** Retro view over many ledgers: [{ number, kind, ledger, facts }]. */
export function aggregate(items) {
  const all = items.flatMap((i) => i.ledger.runs);
  const merged = items.filter((i) => i.kind === 'pr' && i.facts?.merged_at);
  const cost = (i) => sum(i.ledger.runs.map((r) => r.cost));
  const total = summarize(all);
  return {
    items: items.length, runs: all.length, total: total.total, byAgent: total.byAgent,
    merged: merged.length, cost_per_merged_pr: merged.length ? r2(sum(merged.map(cost)) / merged.length) : null,
    human_commits_per_merged_pr: merged.length ? r2(sum(merged.map((i) => (i.facts.commits ?? []).filter((c) => !c.bot).length)) / merged.length) : null,
    most_expensive: [...items].sort((a, b) => cost(b) - cost(a)).slice(0, 5).map((i) => ({ number: i.number, kind: i.kind, cost: r2(cost(i)) })),
  };
}

export function renderReport(agg) {
  const L = ['# Factory scorecard report', '', `${agg.items} item(s), ${agg.runs} run(s), ${agg.total.calls} model call(s), est. ${usd(agg.total.cost)}.`, ''];
  if (agg.merged) L.push(`Merged PRs: ${agg.merged}. Cost per merged PR: ${usd(agg.cost_per_merged_pr)}. Human commits per merged PR: ${agg.human_commits_per_merged_pr}.`, '');
  L.push('| Agent (model/effort) | Runs | Calls | Cost | Agent time | Cache hit | Failed |', '|---|--:|--:|--:|--:|--:|--:|');
  for (const a of agg.byAgent) L.push(`| ${a.agent} | ${a.runs} | ${a.calls} | ${usd(a.cost)} | ${a.wall_s} s | ${a.cache_hit == null ? '–' : `${a.cache_hit}%`} | ${a.failed} |`);
  if (agg.most_expensive.length) L.push('', 'Most expensive: ' + agg.most_expensive.map((m) => `#${m.number} ${usd(m.cost)}`).join(', '));
  return L.join('\n');
}
