// The GitHub side of scorecards: read what GitHub knows, keep the one sticky comment up to date.

import { factoryBotLogin, LABELS } from './config.mjs';
import { parseLedger, addRun, runEntry, render, aggregate, SCORECARD_TAG } from './scorecard.mjs';

const isBot = (login, bot) => login === bot || /\[bot\]$/.test(login ?? '');

/** The factory's scorecard comment on an issue or PR thread, if any. Only the bot's own comment counts. */
async function findCard(gh, number, bot) {
  const comments = await gh.paged(`/repos/{repo}/issues/${number}/comments`);
  return comments.find((c) => c.user?.login === bot && (c.body ?? '').includes(`<!-- ${SCORECARD_TAG} `)) ?? null;
}

/** Facts GitHub already holds about an issue or PR. */
export async function fetchFacts(gh, subject, bot = factoryBotLogin()) {
  const n = subject.number;
  if (subject.type === 'pr') {
    const pr = await gh.req('GET', `/repos/{repo}/pulls/${n}`);
    const commits = await gh.paged(`/repos/{repo}/pulls/${n}/commits`);
    const reviews = await gh.paged(`/repos/{repo}/pulls/${n}/reviews`);
    return {
      kind: 'pr', created_at: pr.created_at, merged_at: pr.merged_at, closed_at: pr.closed_at,
      commits: commits.map((c) => ({ author: c.author?.login ?? c.commit?.author?.name, bot: isBot(c.author?.login, bot) })),
      reviews: reviews.filter((r) => r.user?.login === bot).length,
      files: pr.changed_files, additions: pr.additions, deletions: pr.deletions, body: pr.body, head: pr.head?.ref,
    };
  }
  const issue = await gh.req('GET', `/repos/{repo}/issues/${n}`);
  let approved_at = null;
  try {
    const events = await gh.paged(`/repos/{repo}/issues/${n}/events`);
    approved_at = events.find((e) => e.event === 'labeled' && e.label?.name === LABELS.specApproved)?.created_at ?? null;
  } catch { /* events are a nicety */ }
  return { kind: 'issue', created_at: issue.created_at, closed_at: issue.closed_at, approved_at };
}

/** While work is open the comment is only the ledger: an HTML comment, nothing to read. */
const quiet = (ledger) => `<!-- ${SCORECARD_TAG} ${JSON.stringify(ledger)} -->`;

/** Fold one run into the subject's ledger. Invisible until the subject closes. Best effort: never fails a job. */
export async function recordRun(gh, subject, telemetry) {
  const card = await findCard(gh, subject.number, factoryBotLogin());
  const body = quiet(addRun(parseLedger(card?.body), runEntry(telemetry)));
  if (card) await gh.req('PATCH', `/repos/{repo}/issues/comments/${card.id}`, { body });
  else await gh.req('POST', `/repos/{repo}/issues/${subject.number}/comments`, { body });
}

/** Publish the final roll-up when an issue closes or a PR merges or closes. No ledger, no card. */
export async function finalizeCard(gh, subject) {
  const bot = factoryBotLogin();
  const card = await findCard(gh, subject.number, bot);
  if (!card) return null;
  const body = render({ ledger: parseLedger(card.body), facts: await fetchFacts(gh, subject, bot), subject });
  await gh.req('PATCH', `/repos/{repo}/issues/comments/${card.id}`, { body });
  return body;
}

/** Every ledger in the repo (or the newest `limit` issues and PRs), for a retro. */
export async function collect(gh, { limit = 100 } = {}) {
  const bot = factoryBotLogin();
  const list = await gh.req('GET', `/repos/{repo}/issues?state=all&sort=created&direction=desc&per_page=${Math.min(limit, 100)}`);
  const items = [];
  for (const i of list) {
    const card = await findCard(gh, i.number, bot);
    if (!card) continue;
    const subject = { type: i.pull_request ? 'pr' : 'issue', number: i.number };
    items.push({ number: i.number, kind: subject.type, ledger: parseLedger(card.body), facts: await fetchFacts(gh, subject, bot) });
  }
  return items;
}

export { aggregate };
