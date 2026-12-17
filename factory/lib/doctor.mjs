// `factory/cli.mjs doctor --issue N` (#203): one read-only report on an issue's factory state.
// It makes no model call and no GitHub write, and always exits 0. A read that fails is listed under `unreadable`
// and the rest of the report still prints. The fact reader runs through a proxy that refuses every write, so a write
// cannot slip in by accident.

import { factoryBotLogin, LABELS } from './config.mjs';
import { issueContext, readThreads } from './github.mjs';
import { blockersOf } from './decompose.mjs';
import { isLegacyManifest, manifestProblem } from './manifest-schema.mjs';
import { RECOVERY } from './infra.mjs';
import { SCORECARD_TAG, parseLedger } from './scorecard.mjs';
import { latestPinRecord, resolveContract } from './contract.mjs';
import { lastUsefulProgress } from './reconcile.mjs';

export const DOCTOR_USAGE = 'usage: factory/cli.mjs doctor --issue <number>';

const oneLine = (e) => String(e?.message ?? e).replace(/\s+/g, ' ').slice(0, 200);
const isNotFound = (e) => /-> 404\b/.test(String(e?.message ?? ''));
const time = (iso) => (iso ? Date.parse(iso) : NaN);

/** A duration in whole units, for "how long since". */
export function ageText(ms) {
  if (!Number.isFinite(ms) || ms < 0) return 'just now';
  const min = Math.floor(ms / 60000);
  if (min < 90) return `${min} min`;
  const h = Math.floor(min / 60);
  if (h < 48) return `${h} h`;
  return `${Math.floor(h / 24)} d`;
}

const short = (sha) => (sha ? String(sha).slice(0, 12) : 'none');

/**
 * The report as ordered { field, value } pairs, from facts that were already read. Pure: no GitHub, no clock beyond
 * `now`. A null fact means it could not be read; the report says so rather than guessing.
 */
export function doctorReport(f, { now = Date.now() } = {}) {
  const out = [];
  const add = (field, value) => out.push({ field, value: String(value) });
  const unreadable = f.unreadable ?? [];

  add('issue', f.issue
    ? `#${f.issue.number} ${f.issue.title} (labels: ${f.issue.labels.join(', ') || 'none'})`
    : 'unreadable');

  // Approval: the label a human adds, the time it was added, and whether the pinned hashes still match the text.
  // Without the issue, approval and pin are unknown, not absent: the report must not say "not approved" for a read that failed.
  const labelled = Boolean(f.issue?.labels.includes(LABELS.specApproved));
  const unknown = 'unknown (the issue could not be read)';
  add('approval', !f.issue ? unknown : labelled ? `approved (label ${LABELS.specApproved})` : `not approved (no ${LABELS.specApproved} label)`);
  add('approved at', !f.issue ? unknown : f.approval?.approvedAt ?? (labelled ? 'unknown' : 'n/a'));
  const pin = f.pin;
  add('pin', !f.issue ? unknown : pin
    ? `comment ${pin.id} at ${pin.at ?? 'unknown'}: brief ${pin.pin.brief.id} ${short(pin.pin.brief.sha256)}, plan ${pin.pin.plan ? `${pin.pin.plan.id} ${short(pin.pin.plan.sha256)}` : 'none'}, amendments ${pin.pin.amendments.length}`
    : 'none (the factory has not pinned a contract)');
  add('pinned hashes', f.resolve === undefined || f.resolve === null
    ? 'not checked (the issue could not be read)'
    : !pin ? 'no pin to check'
      : f.resolve.ok ? 'match (the text on the issue is what was approved)'
        : `mismatch: ${f.resolve.reason}`);

  // Branch and manifest: which branch the work sits on and whether its lore-manifest.json is the current shape.
  add('branch', f.branch);
  add('manifest', f.manifest.state);
  add('pull request', f.pr ? `#${f.pr.number} (head ${short(f.pr.headSha)})` : 'none open');

  // The newest scorecard run: where it ran and how it ended.
  const r = f.run;
  add('last run', r ? `${r.agent ?? 'unknown agent'} at ${r.at ?? 'unknown time'}` : (f.runsRead === false ? 'unknown (the scorecard could not be read)' : 'none recorded on the scorecard'));
  add('runner', r?.runner ?? 'n/a');
  add('slot', r?.slot ?? 'n/a');
  add('outcome', r?.outcome ?? 'n/a');
  add('failed_step', r?.failed_step ?? 'n/a');
  const cls = r?.infra?.class ?? null;
  add('class', cls ?? 'n/a');
  add('recovery', r?.infra?.recovery ?? 'n/a');
  const rec = cls ? RECOVERY[cls] : null;
  add('scope', rec ? rec.scope : 'n/a (no infrastructure failure on the last run)');
  add('human action', rec ? rec.human : 'n/a');

  // Progress: the newest of a commit on head, a resolved review thread, a closed blocker or passing CI on head.
  const p = f.progress;
  add('last useful progress', p ? `${p.at} (${p.kind}, ${ageText(now - time(p.at))} ago)` : 'none recorded');

  add('unreadable', unreadable.length ? unreadable.join('; ') : 'none');
  return out;
}

/** The report as text: a header line, then one `field: value` line per field. */
export function renderDoctor(number, fields) {
  return [`factory doctor: issue #${number} (read-only; no model call; no GitHub writes)`, ...fields.map((x) => `${x.field}: ${x.value}`)].join('\n') + '\n';
}

/**
 * A GitHub client that only reads. GET requests and GraphQL queries pass through; a write, an upload or a GraphQL
 * mutation throws before it leaves the process.
 */
export function readOnly(gh) {
  // Every method is async, so a refusal is always a rejection, the same shape as a failed read.
  const refuse = (what) => { throw new Error(`doctor is read-only; refused ${what}`); };
  return {
    repo: gh.repo,
    async req(method, path) {
      if (String(method).toUpperCase() !== 'GET') refuse(`${method} ${path}`);
      return gh.req('GET', path);
    },
    async paged(path) { return gh.paged(path); },
    async gql(query, vars) {
      if (/\bmutation\b/i.test(String(query))) refuse('a GraphQL mutation');
      return gh.gql(query, vars);
    },
    async upload() { refuse('an upload'); },
  };
}

/** Reads every fact the report needs. Each read stands alone: one that fails is listed and the others still happen. */
export async function readDoctorFacts(gh, { issue, env = process.env, now = Date.now() } = {}) {
  const g = readOnly(gh);
  const bot = factoryBotLogin(env);
  const unreadable = [];
  const read = async (what, fn, fallback = null) => {
    try { return await fn(); } catch (e) { unreadable.push(`${what}: ${oneLine(e)}`); return fallback; }
  };

  const ctx = await read('issue', () => issueContext(g, issue));
  const issueFact = ctx ? { number: issue, title: ctx.title, labels: ctx.labels ?? [] } : null;

  const events = await read('issue events', () => g.paged(`/repos/{repo}/issues/${issue}/events`), []);
  const approvals = events.filter((e) => e.event === 'labeled' && e.label?.name === LABELS.specApproved);
  const approvedAt = approvals.at(-1)?.created_at ?? null;

  const pin = ctx ? latestPinRecord(ctx, { bot }) : null;
  let resolve = null;
  if (ctx) {
    try { resolve = resolveContract(ctx, { bot }); } catch (e) { unreadable.push(`pinned hashes: ${oneLine(e)}`); }
  }

  // The open PR for the issue's branch, if any. Its head branch names the manifest to read.
  const [owner] = g.repo.split('/');
  const defaultBranch = `factory/issue-${issue}`;
  const prs = await read('pull request', () => g.req('GET', `/repos/{repo}/pulls?state=open&head=${encodeURIComponent(`${owner}:${defaultBranch}`)}&per_page=5`), []);
  const prRaw = Array.isArray(prs) ? prs[0] ?? null : null;
  const pr = prRaw ? { number: prRaw.number, headSha: prRaw.head?.sha ?? null, branch: prRaw.head?.ref ?? defaultBranch } : null;
  const branch = pr?.branch ?? defaultBranch;

  // The manifest on the branch. A 404 means there is none; any other failure is an unreadable fact.
  let manifestText = null;
  let manifestRead = true;
  try {
    const f = await g.req('GET', `/repos/{repo}/contents/lore-manifest.json?ref=${encodeURIComponent(branch)}`);
    if (f?.encoding === 'base64' && typeof f.content === 'string') manifestText = Buffer.from(f.content, 'base64').toString('utf8');
  } catch (e) {
    if (isNotFound(e)) manifestText = null;
    else { manifestRead = false; unreadable.push(`lore-manifest.json: ${oneLine(e)}`); }
  }
  let manifest;
  if (!manifestRead) manifest = { state: 'unreadable' };
  else if (manifestText === null) manifest = { state: 'absent' };
  else {
    let parsed = null;
    try { parsed = JSON.parse(manifestText); } catch { /* manifestProblem names it */ }
    const problem = manifestProblem(manifestText);
    manifest = { state: parsed && isLegacyManifest(parsed) ? 'legacy (no lore_revision; the resume check merges it)' : problem ? `invalid: ${problem}` : 'current' };
  }

  // The scorecard: the newest run across the cards on the issue and on its PR (only the bot's own cards count).
  const isCard = (c) => c.user?.login === bot && String(c.body ?? '').includes(`<!-- ${SCORECARD_TAG} `);
  const issueComments = await read('scorecard comments', () => g.paged(`/repos/{repo}/issues/${issue}/comments`), null);
  const runsRead = issueComments !== null;
  if (!runsRead) unreadable.push('scorecard: the issue comments could not be read');
  const prComments = pr ? await read('pull request comments', () => g.paged(`/repos/{repo}/issues/${pr.number}/comments`), []) : [];
  const runs = [...(issueComments ?? []), ...prComments].filter(isCard).flatMap((c) => parseLedger(c.body).runs);
  const dated = runs.filter((x) => Number.isFinite(time(x.at)));
  const run = dated.length ? dated.reduce((a, b) => (time(b.at) > time(a.at) ? b : a)) : null;

  // Progress, read the way reconcile reads it: the head commit, resolved threads, closed blockers and CI on head.
  let commitAt = null;
  let resolvedAt = [];
  let ciRuns = [];
  if (pr?.headSha) {
    const commit = await read('head commit', () => g.req('GET', `/repos/{repo}/commits/${pr.headSha}`));
    commitAt = commit?.commit?.committer?.date ?? null;
    const threads = await read('review threads', () => readThreads(g, pr.number, bot), []);
    resolvedAt = threads.filter((t) => t.resolved).map((t) => t.comments.at(-1)?.at).filter(Boolean);
    const list = await read('CI runs on head', () => g.req('GET', `/repos/{repo}/actions/runs?head_sha=${pr.headSha}&per_page=50`), null);
    ciRuns = (list?.workflow_runs ?? []).map((r) => ({ name: r.name, headSha: r.head_sha, status: r.status, conclusion: r.conclusion, updatedAt: r.updated_at }));
  }
  const blockers = await blockersOf(g, issue);
  if (blockers.error) unreadable.push(`blockers: ${blockers.error}`);
  const progress = lastUsefulProgress(
    { progress: { commitAt, resolvedAt }, blockers: { closed: blockers.closed ?? [] }, headSha: pr?.headSha ?? null },
    ciRuns,
  );

  return {
    issue: issueFact,
    runsRead: runsRead,
    approval: { approvedAt },
    pin,
    resolve,
    branch,
    manifest,
    pr,
    run,
    progress,
    unreadable,
  };
}

/**
 * Runs the report and returns its text. Never throws: a missing token, a bad --issue or a failing read all come
 * back as text, and the caller exits 0. `gh` is a client or a function that returns one (it is called inside the
 * guard, so a missing GH_TOKEN is reported rather than thrown).
 */
export async function runDoctor({ issue, gh, env = process.env, now = Date.now() } = {}) {
  // A bare `--issue` parses as `true`, and Number(true) is 1, so only a string counts as a number.
  const n = typeof issue === 'string' && /^\d+$/.test(issue) ? Number(issue) : NaN;
  if (!Number.isInteger(n) || n < 1) return `${DOCTOR_USAGE}\n`;
  try {
    const client = typeof gh === 'function' ? gh : () => gh;
    const facts = await readDoctorFacts(client(), { issue: n, env, now });
    return renderDoctor(n, doctorReport(facts, { now }));
  } catch (e) {
    return renderDoctor(n, doctorReport({ issue: null, manifest: { state: 'unreadable' }, unreadable: [`doctor: ${oneLine(e)}`], approval: {}, pin: null, resolve: null, branch: `factory/issue-${n}`, pr: null, run: null, progress: null }, { now }));
  }
}
