// Reads the factory's state into the snapshot reconcile.mjs documents. Read-only: every call is a GET, so the
// scan job's token (read on contents, issues, pull requests and actions) is enough. The decisions are in
// reconcile.mjs; this file only shapes what GitHub says.

import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { linkedIssueNumber, prFiles } from './github.mjs';
import { factoryBotLogin, autofixOn, LABELS } from './config.mjs';
import { parseMarkers } from './hop.mjs';
import { findSpec } from './contract.mjs';
import { isFactoryBranch } from './effects.mjs';

const DAY = 24 * 60 * 60 * 1000;
/** Apply artifacts are kept 14 days; failed apply runs older than this are not worth a report. */
const APPLY_LOOKBACK_MS = 14 * DAY;
const MEMBER = new Set(['OWNER', 'MEMBER', 'COLLABORATOR']);
const FACTORY_WORKFLOW_PATH = '.github/workflows/factory.yml';

const time = (iso) => (iso ? Date.parse(iso) : NaN);
const labelsOf = (x) => (x.labels ?? []).map((l) => (typeof l === 'string' ? l : l.name));
const isBot = (u) => Boolean(u) && (u.type === 'Bot' || /\[bot\]$/.test(u.login ?? ''));
const memberOf = (login, association, env) => login === factoryBotLogin(env) || MEMBER.has(association);
const toComment = (c) => ({ id: c.id, body: c.body ?? '', createdAt: c.created_at, author: c.user?.login, authorType: c.user?.type, association: c.author_association });
const toRun = (r) => ({
  id: r.id, name: r.name, path: r.path, status: r.status, conclusion: r.conclusion ?? null,
  headSha: r.head_sha, createdAt: r.created_at, updatedAt: r.updated_at, url: r.html_url,
});

/** Issues: open, not pull requests. Each carries every comment (for the started and orphan checks) and its approval. */
async function readIssues(gh, env, trackingIssue) {
  const open = (await gh.paged('/repos/{repo}/issues?state=open')).filter((i) => !i.pull_request && i.number !== trackingIssue);
  const out = [];
  for (const i of open) {
    const labels = labelsOf(i);
    const raw = await gh.paged(`/repos/{repo}/issues/${i.number}/comments`);
    const comments = raw.map(toComment);
    const item = {
      number: i.number, state: i.state, labels, bot: isBot(i.user), member: memberOf(i.user?.login, i.author_association, env),
      fork: false, texts: [i.body ?? '', ...comments.map((c) => c.body)], comments,
      approvedAt: null, approvedBot: false, hasBrief: false, hasPlan: false,
    };
    if (labels.includes(LABELS.specApproved)) {
      const events = await gh.paged(`/repos/{repo}/issues/${i.number}/events`);
      const ev = events.findLast((e) => e.event === 'labeled' && e.label?.name === LABELS.specApproved);
      item.approvedAt = ev?.created_at ?? null;
      item.approvedBot = Boolean(ev) && (isBot(ev.actor) || ev.actor?.login === factoryBotLogin(env));
      const spec = findSpec({ comments: raw.map((c) => ({ id: c.id, author: c.user?.login, authorType: c.user?.type, association: c.author_association, body: c.body ?? '' })) }, { bot: factoryBotLogin(env) });
      item.hasBrief = Boolean(spec.brief);
      item.hasPlan = Boolean(spec.plan);
    }
    out.push(item);
  }
  return out;
}

/** Pull requests: all open ones, and the 30 most recently updated closed ones (enough for the closed-work checks). */
async function readPrs(gh, env) {
  const open = await gh.paged('/repos/{repo}/pulls?state=open');
  const closed = await gh.req('GET', '/repos/{repo}/pulls?state=closed&sort=updated&direction=desc&per_page=30');
  const out = [];
  for (const p of [...open, ...closed]) {
    const isOpen = p.state === 'open';
    const comments = (await gh.paged(`/repos/{repo}/issues/${p.number}/comments`)).map(toComment);
    const fork = !p.head?.repo || p.head.repo.full_name !== p.base?.repo?.full_name;
    const item = {
      number: p.number, state: p.state, draft: Boolean(p.draft), fork,
      bot: isBot(p.user), member: memberOf(p.user?.login, p.author_association, env),
      labels: labelsOf(p), linked: linkedIssueNumber(p.body, p.head?.ref) ?? null,
      agent: parseMarkers(p.body ?? '')[0]?.agent ?? null,
      autofix: autofixOn({ labels: labelsOf(p), author: p.user?.login }, env),
      factoryBranch: isFactoryBranch(p.head?.ref ?? ''),
      headRef: p.head?.ref, headSha: p.head?.sha,
      // updated_at is at or after the head commit's push, so grace measured from it is never too short.
      headAt: p.updated_at ?? null, closedAt: p.closed_at ?? null,
      texts: [p.body ?? '', ...comments.map((c) => c.body)], comments,
      reviews: [], files: [], statuses: [],
    };
    if (isOpen) {
      item.reviews = (await gh.paged(`/repos/{repo}/pulls/${p.number}/reviews`)).map((r) => ({ state: r.state, commitId: r.commit_id, submittedAt: r.submitted_at ?? null }));
      if (!item.draft) {
        item.files = await prFiles(gh, p.number);
        const combined = await gh.req('GET', `/repos/{repo}/commits/${p.head.sha}/status?per_page=100`);
        item.statuses = (combined.statuses ?? []).map((s) => ({ context: s.context, state: s.state }));
      }
    }
    out.push(item);
  }
  return out;
}

/**
 * Workflow runs: the 100 most recent, plus any run a started comment links to that is older (check 2 needs its
 * conclusion). A run that no longer exists is left out; the check then skips that comment.
 */
async function readRuns(gh, items) {
  const runs = ((await gh.req('GET', '/repos/{repo}/actions/runs?per_page=100')).workflow_runs ?? []).map(toRun);
  const wanted = new Set();
  for (const x of items) {
    for (const c of x.comments ?? []) {
      if (!/^⏳ \*\*/m.test(c.body)) continue;
      for (const m of c.body.matchAll(/\/actions\/runs\/(\d+)/g)) wanted.add(Number(m[1]));
    }
  }
  for (const id of wanted) {
    if (runs.some((r) => r.id === id)) continue;
    try { runs.push(toRun(await gh.req('GET', `/repos/{repo}/actions/runs/${id}`))); } catch (e) {
      if (!/404/.test(e.message)) throw e;
    }
  }
  return runs;
}

/**
 * Failed factory runs whose apply job failed, with each apply artifact (`factory-<agent>`) still in retention.
 * Only runs from the last 14 days are looked at.
 */
async function readApplyFailures(gh, runs, now) {
  const out = [];
  for (const r of runs) {
    if (r.path !== FACTORY_WORKFLOW_PATH || r.conclusion !== 'failure' || !(time(r.createdAt) >= now - APPLY_LOOKBACK_MS)) continue;
    const jobs = (await gh.req('GET', `/repos/{repo}/actions/runs/${r.id}/jobs?per_page=100`)).jobs ?? [];
    if (!jobs.some((j) => j.name?.startsWith('apply') && j.conclusion === 'failure')) continue;
    const artifacts = (await gh.req('GET', `/repos/{repo}/actions/runs/${r.id}/artifacts?per_page=100`)).artifacts ?? [];
    for (const a of artifacts) {
      const m = /^factory-([\w-]+)$/.exec(a.name ?? '');
      if (!m || a.expired) continue;
      out.push({ runId: r.id, url: r.url, agent: m[1], artifactExpiresAt: a.expires_at ?? null });
    }
  }
  return out;
}

/**
 * The current milestone's issue files. An item is opened when an issue names its file slug (title or body), and
 * merged when that issue is closed. `Needs:` lines give its dependencies by ordinal.
 */
async function readMilestone(gh, root) {
  const mf = join(root, 'factory', 'milestone.json');
  if (!existsSync(mf)) return null;
  const id = JSON.parse(readFileSync(mf, 'utf8')).id;
  const dir = join(root, 'docs', 'milestones', String(id));
  if (!/^M\d+$/.test(String(id)) || !existsSync(dir)) return null;
  const files = readdirSync(dir).filter((f) => /^\d\d-.*\.md$/.test(f)).sort();
  const recent = (await gh.req('GET', '/repos/{repo}/issues?state=all&sort=created&direction=desc&per_page=100')).filter((i) => !i.pull_request);
  const items = files.map((file) => {
    const text = readFileSync(join(dir, file), 'utf8');
    const needs = /\*\*Needs:\*\*\s*issues?\s+([\d,\sand]+)/i.exec(text);
    const slug = file.replace(/\.md$/, '');
    const hit = recent.find((i) => `${i.title}\n${i.body ?? ''}`.includes(slug));
    return {
      file, ordinal: Number(file.slice(0, 2)), opened: Boolean(hit), merged: Boolean(hit && hit.state === 'closed'),
      needs: needs ? [...needs[1].matchAll(/\d+/g)].map((m) => Number(m[0])) : [],
    };
  });
  return { id: String(id), items };
}

/**
 * Build the snapshot. `gh` is a client from github.mjs (only its GET paths are used here). `env` supplies the bot
 * login and FACTORY_RECONCILE_ISSUE; `root` is the checkout the milestone files are read from.
 */
export async function readSnapshot(gh, { env = process.env, root = process.cwd(), now = Date.now() } = {}) {
  const tracking = Number(env.FACTORY_RECONCILE_ISSUE) > 0 ? Number(env.FACTORY_RECONCILE_ISSUE) : null;
  let trackingComment = null;
  if (tracking) {
    // Only the factory's own comment is the summary: a human's copy of the heading must not be edited.
    const mine = (await gh.paged(`/repos/{repo}/issues/${tracking}/comments`))
      .filter((c) => c.user?.login === factoryBotLogin(env) && String(c.body ?? '').includes('### Factory reconcile'));
    const last = mine.at(-1);
    trackingComment = last ? { id: last.id, body: last.body ?? '' } : null;
  }
  const issues = await readIssues(gh, env, tracking);
  const prs = await readPrs(gh, env);
  const runs = await readRuns(gh, [...issues, ...prs]);
  const applyFailures = await readApplyFailures(gh, runs, now);
  const milestone = await readMilestone(gh, root);
  return { trackingIssue: tracking, tracking: trackingComment, issues, prs, runs, applyFailures, milestone };
}
