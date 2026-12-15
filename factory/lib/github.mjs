// Tiny GitHub REST client (Node 22 fetch, no dependencies) and the effect executor.

import { execFileSync } from 'node:child_process';
import { recordNits } from './nits.mjs';
import { AMEND_ROLES } from './config.mjs';
import { amendCandidate } from './contract.mjs';

// Local fallbacks so the CLI works on the workstation: gh's login and the origin remote.
function sh(cmd, args) { try { return execFileSync(cmd, args, { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim(); } catch { return ''; } }
export function repoFromRemote(url) {
  const m = /github\.com[:/]([^/]+\/[^/]+?)(?:\.git)?\/?$/.exec(url || '');
  return m ? m[1] : '';
}
const localToken = () => (process.env.CI ? '' : sh('gh', ['auth', 'token']));
const localRepo = () => repoFromRemote(sh('git', ['remote', 'get-url', 'origin']));

export function client({ token = process.env.GH_TOKEN || process.env.GITHUB_TOKEN || localToken(), repo = process.env.GITHUB_REPOSITORY || localRepo(), api = process.env.GITHUB_API_URL || 'https://api.github.com' } = {}) {
  if (!token) throw new Error('GH_TOKEN is not set');
  if (!repo) throw new Error('GITHUB_REPOSITORY is not set');
  async function req(method, path, body) {
    const url = path.startsWith('http') ? path : `${api}${path.replace('{repo}', repo)}`;
    const res = await fetch(url, {
      method,
      headers: { authorization: `Bearer ${token}`, accept: 'application/vnd.github+json', 'x-github-api-version': '2022-11-28', 'user-agent': 'skid-factory' },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    if (res.status === 204) return null;
    const text = await res.text();
    const data = text ? JSON.parse(text) : null;
    if (!res.ok) throw new Error(`${method} ${path} -> ${res.status}: ${data?.message ?? text}`);
    return data;
  }
  async function paged(path) {
    const out = [];
    for (let page = 1; page < 50; page++) {
      const sep = path.includes('?') ? '&' : '?';
      const batch = await req('GET', `${path}${sep}per_page=100&page=${page}`);
      out.push(...batch);
      if (batch.length < 100) break;
    }
    return out;
  }
  /** Raw upload to a release's upload_url (binary body), for release assets. */
  async function upload(uploadUrl, name, bytes, contentType) {
    const url = `${String(uploadUrl).replace(/\{[^}]*\}$/, '')}?name=${encodeURIComponent(name)}`;
    const res = await fetch(url, {
      method: 'POST',
      headers: { authorization: `Bearer ${token}`, accept: 'application/vnd.github+json', 'x-github-api-version': '2022-11-28', 'content-type': contentType, 'user-agent': 'skid-factory' },
      body: bytes,
    });
    const text = await res.text();
    const data = text ? JSON.parse(text) : null;
    if (!res.ok) throw new Error(`upload ${name} -> ${res.status}: ${data?.message ?? text}`);
    return data;
  }
  return { repo, req, paged, upload };
}

/** Chronological texts of an issue or PR thread: body, then comments, then review bodies. */
export async function threadTexts(gh, number) {
  const issue = await gh.req('GET', `/repos/{repo}/issues/${number}`);
  const comments = await gh.paged(`/repos/{repo}/issues/${number}/comments`);
  let items = comments.map((c) => ({ at: c.created_at, body: c.body }));
  if (issue.pull_request) {
    const reviews = await gh.paged(`/repos/{repo}/pulls/${number}/reviews`);
    items = items.concat(reviews.map((r) => ({ at: r.submitted_at, body: r.body })));
  }
  items.sort((a, b) => String(a.at).localeCompare(String(b.at)));
  return [issue.body ?? '', ...items.map((i) => i.body ?? '')];
}

/**
 * An issue as the agent should see it: title, labels, body and comments, fetched by the factory so the
 * agent need not run commands to read its own subject. With `related`, the other recent issues too
 * (for duplicate checks).
 */
export async function issueContext(gh, number, { related = false } = {}) {
  const issue = await gh.req('GET', `/repos/{repo}/issues/${number}`);
  const comments = await gh.paged(`/repos/{repo}/issues/${number}/comments`);
  const ctx = {
    number,
    title: issue.title,
    author: issue.user?.login,
    association: issue.author_association,
    labels: (issue.labels ?? []).map((l) => (typeof l === 'string' ? l : l.name)),
    body: issue.body ?? '',
    // The scorecard ledger is bookkeeping for retros, not part of the conversation agents should read.
    comments: comments.filter((c) => !String(c.body ?? '').includes('<!-- skid-factory:scorecard ')).map((c) => ({ id: c.id, author: c.user?.login, authorType: c.user?.type, association: c.author_association, body: c.body ?? '', createdAt: c.created_at })),
  };
  if (related) {
    const recent = await gh.req('GET', '/repos/{repo}/issues?state=all&per_page=100&sort=created&direction=desc');
    ctx.related = recent.filter((i) => i.number !== number && !i.pull_request).map((i) => ({ number: i.number, title: i.title, state: i.state }));
  }
  return ctx;
}

/**
 * Whether a login may amend an issue: a live lookup of its repository permission, against AMEND_ROLES. Any
 * failure is no (fail closed). The legacy `permission` field (admin, write) counts too.
 */
export async function canAmendLive(gh, login) {
  try {
    const p = await gh.req('GET', `/repos/{repo}/collaborators/${encodeURIComponent(login)}/permission`);
    return AMEND_ROLES.includes(p?.role_name) || ['admin', 'write'].includes(p?.permission);
  } catch {
    return false;
  }
}

/** Permission for each distinct author of a `/amend` that passes the bot and membership pre-filter. */
export async function resolveAmendPermissions(gh, comments) {
  const out = new Map();
  for (const c of comments ?? []) {
    if (!amendCandidate(c) || out.has(c.author)) continue;
    out.set(c.author, await canAmendLive(gh, c.author));
  }
  return out;
}

/** The issue a pull request implements: a closing keyword in its body, else a factory/issue-<n> branch. */
export function linkedIssueNumber(body, headRef) {
  const m = String(body ?? '').match(/\b(?:close[sd]?|fix(?:e[sd])?|resolve[sd]?)\s+#(\d+)\b/i);
  if (m) return Number(m[1]);
  const b = String(headRef ?? '').match(/^factory\/issue-(\d+)$/);
  return b ? Number(b[1]) : undefined;
}

export async function prFiles(gh, number) {
  return (await gh.paged(`/repos/{repo}/pulls/${number}/files`)).map((f) => f.filename);
}

/** Execute planned effects in order. Returns a log of what happened. */
export async function execute(gh, effects, { dryRun = false } = {}) {
  const log = [];
  for (const e of effects) {
    if (dryRun) { log.push({ ...e, dryRun: true }); continue; }
    switch (e.op) {
      case 'comment':
        await gh.req('POST', `/repos/{repo}/issues/${e.issue}/comments`, { body: e.body }); break;
      case 'updateComment':
        await gh.req('PATCH', `/repos/{repo}/issues/comments/${e.id}`, { body: e.body }); break;
      case 'addLabels':
        if (e.labels.length) await gh.req('POST', `/repos/{repo}/issues/${e.issue}/labels`, { labels: e.labels }); break;
      case 'removeLabel':
        try { await gh.req('DELETE', `/repos/{repo}/issues/${e.issue}/labels/${encodeURIComponent(e.label)}`); } catch (err) { if (!/404/.test(err.message)) throw err; }
        break;
      case 'close':
        await gh.req('PATCH', `/repos/{repo}/issues/${e.issue}`, { state: 'closed', state_reason: e.reason }); break;
      case 'createIssue':
        e.result = await gh.req('POST', `/repos/{repo}/issues`, { title: e.title, body: e.body, labels: e.labels }); break;
      case 'createPr': {
        try {
          e.result = await gh.req('POST', `/repos/{repo}/pulls`, { head: e.head, base: e.base, title: e.title, body: e.body });
        } catch (err) {
          // A second run (new tests for the same PR) pushes to the branch of a PR that is already open.
          if (!/422/.test(err.message) || !/already exists/i.test(err.message)) throw err;
          const owner = gh.repo.split('/')[0];
          const [open] = await gh.req('GET', `/repos/{repo}/pulls?state=open&head=${encodeURIComponent(`${owner}:${e.head}`)}&base=${encodeURIComponent(e.base)}`);
          if (!open) throw err;
          e.result = open;
          await gh.req('POST', `/repos/{repo}/issues/${open.number}/comments`, { body: e.body });
          if (e.issue) await gh.req('POST', `/repos/{repo}/issues/${e.issue}/comments`, { body: `Pull request #${open.number} updated.` });
          break;
        }
        if (e.issue) await gh.req('POST', `/repos/{repo}/issues/${e.issue}/comments`, { body: `Pull request #${e.result.number} opened.` });
        break;
      }
      case 'recordNits':
        e.result = await recordNits(gh, e.items); break;
      case 'review':
        try {
          await gh.req('POST', `/repos/{repo}/pulls/${e.pr}/reviews`, { commit_id: e.commitId, event: e.event, body: e.body, comments: e.comments });
        } catch (err) {
          // Inline comments on lines outside the diff are rejected; fall back to one review with them folded in.
          if (!/422/.test(err.message)) throw err;
          const folded = e.comments.map((c) => `- \`${c.path}:${c.line}\` ${c.body}`).join('\n');
          const body = folded ? `${e.body}\n\n${folded}` : e.body;
          try {
            await gh.req('POST', `/repos/{repo}/pulls/${e.pr}/reviews`, { commit_id: e.commitId, event: e.event, body });
          } catch (err2) {
            // GitHub refuses REQUEST_CHANGES on a pull request the same account opened (factory PRs are opened by
            // the App). The status check carries the verdict, so post the review as a plain comment.
            if (!/422/.test(err2.message) || e.event === 'COMMENT') throw err2;
            await gh.req('POST', `/repos/{repo}/pulls/${e.pr}/reviews`, { commit_id: e.commitId, event: 'COMMENT', body: `**Changes requested.**\n\n${body}` });
          }
        }
        break;
      case 'dismissReviews': {
        // A passing re-review must clear this agent's earlier "changes requested", which a plain COMMENT never does.
        const reviews = await gh.paged(`/repos/{repo}/pulls/${e.pr}/reviews`);
        for (const rv of reviews) {
          if (rv.state !== 'CHANGES_REQUESTED' || rv.user?.login !== e.by || !(rv.body ?? '').includes(`agent=${e.agent}`)) continue;
          try { await gh.req('PUT', `/repos/{repo}/pulls/${e.pr}/reviews/${rv.id}/dismissals`, { message: e.message }); }
          catch (err) { if (!/422/.test(err.message)) throw err; }   // already dismissed or not dismissable: the status still carries the verdict
        }
        break;
      }
      case 'requestReviewers':
        try { await gh.req('POST', `/repos/{repo}/pulls/${e.pr}/requested_reviewers`, { reviewers: e.reviewers }); }
        catch (err) { if (!/422/.test(err.message)) throw err; } // e.g. already reviewed or not a collaborator: the mention still notifies
        break;
      case 'status':
        await gh.req('POST', `/repos/{repo}/statuses/${e.sha}`, { state: e.state, context: e.context, description: e.description.slice(0, 140), target_url: e.targetUrl }); break;
      case 'draftRelease':
        e.result = await gh.req('POST', `/repos/{repo}/releases`, { tag_name: e.tag, name: e.name, body: e.body, draft: true }); break;
      case 'dispatch':
        await gh.req('POST', `/repos/{repo}/dispatches`, { event_type: e.type, client_payload: e.payload }); break;
      default:
        throw new Error(`unknown effect ${e.op}`);
    }
    log.push(e);
  }
  return log;
}
