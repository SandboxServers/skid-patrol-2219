// Line review, read side: gathers the evidence from GitHub (read-only) and runs the fixed-threshold detection. The
// caller passes the client; nothing here writes. Shared by `cli.mjs line-review` and the line-reviewer run.

import { collect } from './scorecard-gh.mjs';
import { findNitsIssue, readNits } from './nits.mjs';
import { buildEvidence, citableKeys } from './line-evidence.mjs';
import { detect, renderReport, coolingClasses, THRESHOLDS } from './line-review.mjs';

/**
 * Detect this week's candidates. `now` is epoch milliseconds; `date` is the YYYY-MM-DD the report is named for.
 * Classes named by a line-review pull request inside the cooldown are removed from the candidates (and listed).
 * Returns the detection, the deterministic report, the keys a proposal may cite, and the file the run writes.
 */
export async function lineReviewDetect(gh, { now, date, limit = 300 }) {
  const items = await collect(gh, { limit });
  const issue = await findNitsIssue(gh);
  const nitItems = issue ? readNits(issue.body).items : [];
  const evidence = buildEvidence(items, nitItems);
  const detection = detect({ ...evidence, now });
  const pulls = await gh.req('GET', '/repos/{repo}/pulls?state=all&sort=updated&direction=desc&per_page=100');
  const blocked = coolingClasses(pulls, now);
  const cooling = detection.candidates.filter((c) => blocked.has(c.class_key)).map((c) => c.class_key);
  const result = { ...detection, candidates: detection.candidates.filter((c) => !blocked.has(c.class_key)), cooling };
  const report = renderReport(result, {
    date,
    extra: cooling.length ? `Not proposed (a line-review pull request for these classes is inside the ${THRESHOLDS.cooldownDays}-day cooldown): ${cooling.map((k) => `\`${k}\``).join(', ')}.` : '',
  });
  const citable = [...citableKeys(evidence)];
  const file = {
    date, enough: result.enough, sample: result.sample, candidates: result.candidates, watching: result.watching,
    cooling, citable, report_markdown: report, model_calls: 0,
  };
  return { result, report, citable, file };
}
