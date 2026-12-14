// Ready for review: tell the humans when a factory pull request has nothing left for the factory to do.
//
// A factory PR is ready when, on its current head commit:
//   - factory/code-review is success,
//   - factory/perf is success (perf-sentinel only runs after Factory CI succeeds on that commit, so this
//     also means CI is green),
//   - factory/originality is success if the PR touches story or art-brief paths (absent otherwise is fine,
//     but a failure or pending one is not).
// The signal is a review request plus a comment that @mentions the reviewers, so GitHub notifies them
// (GitHub Mobile pushes both). A marker per head commit keeps it to one signal per commit.

import { STATUS, ORIGINALITY_PATHS } from './config.mjs';
import { isFactoryBranch } from './effects.mjs';

export const readyMarker = (sha) => `<!-- skid-factory:ready sha=${sha} -->`;

/** Reviewers to notify, from FACTORY_REVIEWERS ("alice, bob"): GitHub logins without the @. */
export function reviewersFrom(env = process.env) {
  return String(env.FACTORY_REVIEWERS ?? '').split(/[\s,]+/).map((s) => s.replace(/^@/, '')).filter((s) => /^[A-Za-z0-9-]+$/.test(s));
}

/**
 * Decide whether to announce. Pure: give it what GitHub said.
 * @param {{ number:number, state:string, draft?:boolean, head:{ ref:string, sha:string }, labels?:object[] }} pr
 * @param {{ context:string, state:string, description?:string, target_url?:string }[]} statuses latest per context
 * @param {string[]} files paths the PR changes
 * @param {string[]} comments bodies of the PR's comments
 * @param {string[]} reviewers logins to notify
 * @returns {{ ready: false, reason: string } | { ready: true, effects: object[] }}
 */
export function readyPlan({ pr, statuses, files, comments, reviewers }) {
  const no = (reason) => ({ ready: false, reason });
  if (!pr || pr.state !== 'open') return no('pull request is not open');
  if (pr.draft) return no('draft pull request');
  if (!isFactoryBranch(pr.head?.ref ?? '')) return no('not a factory branch; its human author already knows');
  if ((pr.labels ?? []).some((l) => (l.name ?? l) === 'factory:halted')) return no('halted');
  if (!reviewers.length) return no('FACTORY_REVIEWERS is not set');
  const sha = pr.head.sha;
  if (comments.some((b) => String(b).includes(readyMarker(sha)))) return no(`already announced for ${sha.slice(0, 12)}`);
  const by = new Map(statuses.map((s) => [s.context, s]));
  const need = [STATUS.codeReview, STATUS.perf];
  if (files.some((f) => ORIGINALITY_PATHS.some((re) => re.test(f)))) need.push(STATUS.originality);
  else if (by.has(STATUS.originality)) need.push(STATUS.originality);
  const waiting = need.filter((c) => by.get(c)?.state !== 'success');
  if (waiting.length) return no(`waiting on ${waiting.map((c) => `${c} (${by.get(c)?.state ?? 'not set'})`).join(', ')}`);

  const lines = need.map((c) => { const s = by.get(c); return `- **${c}**: ${s.description ?? 'success'}${s.target_url ? ` ([run](${s.target_url}))` : ''}`; });
  const body = [
    `${reviewers.map((r) => `@${r}`).join(' ')} **Ready for your review.** The factory has finished with this pull request at \`${sha.slice(0, 12)}\`:`,
    lines.join('\n'),
    'Factory CI passed on this commit. Review, then merge or request changes; the factory never merges.',
    readyMarker(sha),
  ].join('\n\n');
  return { ready: true, effects: [
    { op: 'requestReviewers', pr: pr.number, reviewers },
    { op: 'comment', issue: pr.number, body },
  ] };
}

/** Fetch what readyPlan needs and announce if ready. Never throws: a missed signal must not fail apply. */
export async function announceIfReady(gh, number, { env = process.env, execute } = {}) {
  try {
    const pr = await gh.req('GET', `/repos/{repo}/pulls/${number}`);
    const combined = await gh.req('GET', `/repos/{repo}/commits/${pr.head.sha}/status`);
    const files = (await gh.paged(`/repos/{repo}/pulls/${number}/files`)).map((f) => f.filename);
    const comments = (await gh.paged(`/repos/{repo}/issues/${number}/comments`)).map((c) => c.body ?? '');
    const plan = readyPlan({ pr, statuses: combined.statuses ?? [], files, comments, reviewers: reviewersFrom(env) });
    if (plan.ready) await execute(gh, plan.effects);
    return plan;
  } catch (e) {
    console.error(`ready check for #${number} failed: ${e.message}`);
    return { ready: false, reason: `error: ${e.message}` };
  }
}
