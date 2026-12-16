// Line review evidence: turns the scorecard's ledgers (collect) and the nits state into the shape `detect` reads.
// Pure: the caller does the reads. The ledger keeps no fix-round, cause, halt or stage fields, so they are derived
// here, and each derivation is stated where it is made.

import { isCompleted, normalizeOutcome } from './outcome.mjs';

// The agents whose findings become nit items. A nit ref names the PR it came from, not a run, so the run is the
// last reviewer run of that PR before the ref was made.
export const REVIEWER_AGENTS = Object.freeze(['code-reviewer', 'originality-reviewer']);

// A review.changes event is a fix round: the review sent the implementer back to the same branch.
const FIX_EVENT = /\.changes$/;

/** The citation form for a pull request, as the line-reviewer agent copies it: `#<n>`. */
export const prKey = (n) => `#${n}`;

/**
 * Evidence for `detect`.
 *   items: [{ number, kind, ledger: { runs }, ... }] from scorecard-gh collect()
 *   nitItems: [{ key, rule, path, refs: [{ pr, line }] }] from nits.mjs readNits().items
 * Derivations (the ledger does not record them):
 *   stage     = the run's agent (a cost class per agent)
 *   fixRound  = the run's event is a review.changes fix
 *   completed = isCompleted(outcome)
 *   cause     = the normalized outcome of a run that did not complete
 *   halted    = the PR's last run did not complete; haltedAt = that run's agent
 */
export function buildEvidence(items, nitItems = []) {
  const prs = [];
  const reviewerRuns = new Map();   // pr number -> reviewer runs, in time order
  for (const item of items) {
    if (item.kind !== 'pr') continue;
    const runs = (item.ledger?.runs ?? []).map((r) => {
      const completed = isCompleted(r.outcome);
      return {
        key: r.key,
        agent: r.agent,
        hop: r.hop ?? null,
        at: r.at,
        cost: Number(r.cost) || 0,
        stage: r.agent,
        completed,
        fixRound: FIX_EVENT.test(String(r.event ?? '')),
        cause: completed ? undefined : normalizeOutcome(r.outcome),
      };
    }).sort((a, b) => Date.parse(a.at) - Date.parse(b.at));
    const last = runs[runs.length - 1];
    const halted = Boolean(last && !last.completed);
    prs.push({ number: item.number, runs, halted, haltedAt: halted ? last.agent : undefined });
    reviewerRuns.set(item.number, runs.filter((r) => REVIEWER_AGENTS.includes(r.agent)));
  }

  const nits = [];
  for (const n of nitItems) {
    const refs = [];
    for (const ref of n.refs ?? []) {
      const runs = reviewerRuns.get(ref.pr) ?? [];
      const run = runs[runs.length - 1];
      if (!run) continue;   // no reviewer run to cite: the ref cannot be evidence
      refs.push({ pr: ref.pr, key: run.key, at: run.at });
    }
    if (refs.length) nits.push({ key: n.key, rule: n.rule, path: n.path, refs });
  }
  return { prs, nits };
}

/** Every key a proposal may cite: run keys and `#<pr>` for the pull requests in the evidence. */
export function citableKeys(evidence) {
  const keys = new Set();
  for (const p of evidence.prs) {
    keys.add(prKey(p.number));
    for (const r of p.runs) keys.add(r.key);
  }
  return keys;
}
