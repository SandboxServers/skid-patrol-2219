// Line review (#73), the GitHub side: read a window of run telemetry and the open nits, shape them as the evidence
// line-review.mjs expects, and render the weekly report. Reads only, except publishReport, which the CLI calls
// with the App token from its own publish job. The thresholds and the file guard live in line-review.mjs.

import { collect } from './scorecard-gh.mjs';
import { stageOf, isFixRun } from './metrics.mjs';
import { readNits, findNitsIssue } from './nits.mjs';
import { isCompleted, normalizeOutcome } from './outcome.mjs';
import { LABELS } from './config.mjs';
import { THRESHOLDS, detect, coolingClasses, reportMarker } from './line-review.mjs';

export const REPORT_TITLE = (week) => `Line review: week of ${week}`;

/** The week a run at `now` reports on: its UTC date. */
export const weekOf = (now) => new Date(now).toISOString().slice(0, 10);

/**
 * Shape the scorecard items and the nits issue as the evidence line-review.mjs reads. A run's fix round is its
 * place among the fix runs of its PR. A nit's refs carry the item's first-seen time: nit refs keep no own time.
 */
export function evidenceOf(items, nits = []) {
  const prs = items.filter((i) => i.kind === 'pr').map((i) => {
    const sorted = [...(i.ledger?.runs ?? [])].sort((a, b) => String(a.started ?? a.at ?? '').localeCompare(String(b.started ?? b.at ?? '')));
    let fix = 0;
    const runs = sorted.map((r) => {
      const fixRun = isFixRun(r);
      if (fixRun) fix += 1;
      const completed = isCompleted(r.outcome);
      return {
        key: r.key, agent: r.agent, hop: r.hop ?? null, at: r.at, cost: Number(r.cost) || 0, stage: stageOf(r),
        completed, fixRound: fixRun ? fix : 0, ...(completed ? {} : { cause: normalizeOutcome(r.outcome) }),
      };
    });
    const halted = Boolean(i.facts?.halted);
    return { number: i.number, runs, halted, ...(halted && runs.length ? { haltedAt: runs[runs.length - 1].agent } : {}) };
  });
  const nitEvidence = nits.map((n) => ({
    key: n.key, rule: n.rule, path: n.path,
    refs: (n.refs ?? []).filter((r) => Number.isInteger(r.pr)).map((r) => ({ pr: r.pr, key: `nit:${n.key}:${r.pr}`, at: n.first })),
  }));
  return { prs, nits: nitEvidence };
}

/** The line review's facts at `now`: the window's evidence, the nits, and the PRs that carry a cooldown marker. */
export async function lineReviewFacts(gh, { now = Date.now(), limit = 200 } = {}) {
  const items = await collect(gh, { limit });
  const issue = await findNitsIssue(gh);
  const nits = issue ? readNits(issue.body).items.filter((i) => !i.checked) : [];
  const pulls = await gh.req('GET', '/repos/{repo}/pulls?state=all&sort=created&direction=desc&per_page=100');
  const evidence = evidenceOf(items, nits);
  const week = weekOf(now);
  const detected = detect({ prs: evidence.prs, nits: evidence.nits, now, days: THRESHOLDS.windowDays });
  return {
    week, now, pulls, nitsNumber: issue?.number ?? null, ...evidence,
    keys: new Set([...detected.candidates, ...detected.watching].flatMap((c) => c.citations ?? [])),
    detected,
    cooling: [...coolingClasses(pulls, now)],
  };
}

/** The report's markdown: what was measured, what the thresholds found, and what the reviewer was (not) asked to do. */
export function renderReport({ week, detected, cooling = [], decision }) {
  const lines = [
    reportMarker(week),
    `# Line review: week of ${week}`,
    '',
    `Window: the last ${detected.sample.days} days. Pull requests with runs: ${detected.sample.prs}. Runs: ${detected.sample.runs}.`,
    '',
  ];
  if (!detected.enough) {
    lines.push(`Not enough telemetry this week: a review needs ${THRESHOLDS.minPrs} pull requests and ${THRESHOLDS.minRuns} runs.`);
  } else if (!detected.candidates.length) {
    lines.push('No pattern passed the thresholds this week. Nothing for the reviewer to do.');
  } else {
    lines.push('## Candidates', '', ...detected.candidates.map((c) => `- \`${c.class_key}\` (${c.signal}): ${c.prs?.length ?? 0} PR(s), evidence ${(c.citations ?? []).slice(0, 5).join(', ')}`), '');
  }
  if (detected.watching.length) lines.push('## Watching', '', ...detected.watching.map((c) => `- \`${c.class_key}\` (${c.signal}): ${c.prs.length} PR(s), below the threshold`), '');
  if (cooling.length) lines.push(`In cooldown (an open or recent review PR covers them): ${cooling.map((c) => `\`${c}\``).join(', ')}.`, '');
  lines.push(`Reviewer: ${decision.wake?.length ? 'woken for this week' : `not woken (${decision.ignore ?? 'nothing to do'})`}.`, '');
  lines.push('Route and model changes are reported here only. A person decides them.');
  return lines.join('\n');
}

/**
 * Publish the report: one open report issue per week, found by its hidden marker and updated in place. A new week's
 * report closes the previous open one with a link. Returns the report's issue number.
 */
export async function publishReport(gh, { week, body }) {
  const open = await gh.paged(`/repos/{repo}/issues?state=open&labels=${encodeURIComponent(LABELS.lineReview)}&sort=created&direction=asc`);
  const reports = open.filter((i) => !i.pull_request);
  const same = reports.find((i) => (i.body ?? '').includes(reportMarker(week)));
  if (same) {
    await gh.req('PATCH', `/repos/{repo}/issues/${same.number}`, { body });
    return same.number;
  }
  const made = await gh.req('POST', '/repos/{repo}/issues', { title: REPORT_TITLE(week), body, labels: [LABELS.lineReview] });
  for (const old of reports) {
    await gh.req('POST', `/repos/{repo}/issues/${old.number}/comments`, { body: `Superseded by #${made.number} (week of ${week}).` });
    await gh.req('PATCH', `/repos/{repo}/issues/${old.number}`, { state: 'closed' });
  }
  return made.number;
}

/** The number of this week's report, or null when none is open. The reviewer's PR links to it. */
export async function reportNumber(gh, week) {
  const open = await gh.paged(`/repos/{repo}/issues?state=open&labels=${encodeURIComponent(LABELS.lineReview)}&sort=created&direction=asc`);
  return open.find((i) => !i.pull_request && (i.body ?? '').includes(reportMarker(week)))?.number ?? null;
}


