// The factory's routing table: which GitHub event wakes which agent, on which lane.
// Workflows call `factory route`; nothing else decides who runs.

import { LABELS, KINDS, ORIGINALITY_PATHS, HARNESS_PATHS, PERF_PATHS, CI_WORKFLOW_NAME, factoryBotLogin, autofixOn } from './config.mjs';
import { isFactoryBranch, IMPLEMENTERS } from './effects.mjs';

/** Agent roster: lane and model per the design doc. */
export const ROSTER = {
  'triage':               { lane: 'hosted',  model: 'haiku', effort: 'low' },
  'spec-writer':          { lane: 'hosted',  model: 'sonnet', effort: 'high' },
  'architect':            { lane: 'hosted',  model: 'opus', effort: 'medium' },
  'review-fixer':         { lane: 'windows', model: 'sonnet', effort: 'medium' },
  'cpp-implementer':      { lane: 'windows', model: 'haiku', effort: 'high' },
  'content-builder':      { lane: 'windows', model: 'sonnet', effort: 'medium' },
  'story-writer':         { lane: 'hosted',  model: 'opus', effort: 'high' },
  'test-engineer':        { lane: 'windows', model: 'sonnet', effort: 'medium' },
  'code-reviewer':        { lane: 'hosted',  model: 'sonnet', effort: 'high' },
  'originality-reviewer': { lane: 'hosted',  model: 'sonnet', effort: 'medium' },
  'perf-sentinel':        { lane: 'windows', model: 'sonnet', effort: 'low' },
  'build-doctor':         { lane: 'windows', model: 'sonnet', effort: 'high' },
  'playtest-analyst':     { lane: 'hosted',  model: 'sonnet', effort: 'medium' },
  'release-captain':      { lane: 'windows', model: 'sonnet', effort: 'low' },
  'docs-keeper':          { lane: 'cloud',   model: 'sonnet', effort: 'medium' },
  // Works the bulk-fix nits issue. Hosted for docs and factory text; an area under Source/ is moved to the Windows lane (wake()).
  'nit-sweeper':          { lane: 'hosted',  model: 'haiku', effort: 'medium' },
};

/** A sweep runs one group per area, biggest first, up to this many; a backlog under NIT_SPLIT_AT is one group. */
export const NIT_GROUPS_MAX = 6;
export const NIT_SPLIT_AT = 10;

/**
 * The nit-sweeper's wakes, from the open items of the bulk-fix issue (`ctx.nits`, read by the CLI).
 * Items under Source/ need a compile, so their group takes the Windows lane; the rest stay hosted.
 */
export function routeNits(ctx = {}) {
  const nits = ctx.nits;
  if (!nits?.number) return { wake: [], ignore: 'there is no bulk-fix nits issue yet' };
  const open = nits.open ?? [];
  if (!open.length) return { wake: [], ignore: 'the nits checklist has no open items' };
  const byArea = new Map();
  for (const i of open) {
    if (!byArea.has(i.area)) byArea.set(i.area, []);
    byArea.get(i.area).push(i);
  }
  const groups = open.length < NIT_SPLIT_AT ? [['all', open]] : [...byArea.entries()];
  const picked = groups.sort((a, b) => b[1].length - a[1].length).slice(0, NIT_GROUPS_MAX);
  return {
    wake: picked.map(([area, items]) => wake('nit-sweeper',
      { type: 'nits', number: nits.number, area, items: items.map((i) => i.key) },
      { data: { items: items.map((i) => ({ key: i.key, path: i.path, line: i.line ?? null, rule: i.rule, text: i.text })) }, ...(items.some((i) => /^Source\//.test(i.path)) ? { lane: 'windows' } : {}) })),
    ...(groups.length > picked.length ? { notice: `${groups.length - picked.length} more area(s) wait for the next sweep` } : {}),
  };
}

/** Who sent the event: a human, the factory's own app, or some other bot (ignored). */
export function classifySender(sender, env = process.env) {
  if (!sender) return 'unknown';
  if (sender.login === factoryBotLogin(env)) return 'factory';
  if (sender.type === 'Bot' || /\[bot\]$/.test(sender.login ?? '')) return 'other-bot';
  return 'human';
}

const labelNames = (obj) => (obj?.labels ?? []).map((l) => (typeof l === 'string' ? l : l.name));
/** The issue's recognized kinds (kind:<k> labels with k in KINDS). */
export const kindsOf = (labels) => labels.filter((l) => l.startsWith('kind:')).map((l) => l.slice(5)).filter((k) => KINDS.includes(k));
/**
 * Windows-lane agents that need the one editor or the whole machine to themselves: content-builder drives the
 * editor over MCP, perf-sentinel measures frame time. They run on the `unreal` runner, one at a time. Everything
 * else on the Windows box only compiles and runs tests, so it takes any `unreal-build` runner.
 */
export const EDITOR_AGENTS = new Set(['content-builder']);
/** perf-sentinel measures frame time, so it takes only the first runner (label unreal), never a second editor slot. */
export const PERF_AGENTS = new Set(['perf-sentinel']);
export const RUNNER_LABELS = {
  editor: ['self-hosted', 'windows', 'unreal-editor'],
  perf: ['self-hosted', 'windows', 'unreal'],
  build: ['self-hosted', 'windows', 'unreal-build'],
};
export const runsOn = (agent) => RUNNER_LABELS[EDITOR_AGENTS.has(agent) ? 'editor' : PERF_AGENTS.has(agent) ? 'perf' : 'build'];

const wake = (agent, subject, extra = {}) => {
  const w = { agent, ...ROSTER[agent], subject, ...extra };
  return w.lane === 'windows' ? { ...w, runs_on: runsOn(agent) } : w;
};

/** Who implements an approved issue of each kind. */
const IMPLEMENTER_FOR = { story: 'story-writer', content: 'content-builder', systems: 'cpp-implementer', bug: 'cpp-implementer', chore: 'cpp-implementer' };

/**
 * A narrow model gets one attempt. When its work is blocked in review, the fix round runs on Sonnet:
 * a second Haiku pass at the same problem is the expensive path.
 */
export function escalation(agent) {
  return /haiku/.test(ROSTER[agent]?.model ?? '') ? { model: 'sonnet' } : {};
}

/**
 * A dispatch names a pull request by number, head ref and head SHA. repository_dispatch skips the
 * workflow's fork check, so this repeats it, and refuses a PR that is closed, halted or has moved on
 * since the event was sent: a stale event must not wake an agent on the Windows box.
 * @returns {string|null} why the dispatch is refused, or null
 */
export function livePrRefusal(p, info) {
  if (!info) return `pull request #${p.pr} could not be read`;
  if (info.fork !== false) return `pull request #${p.pr} is from a fork`;
  if (!info.open) return `pull request #${p.pr} is closed`;
  if (info.halted) return `pull request #${p.pr} is halted`;
  if (info.headRef !== p.head_ref) return `pull request #${p.pr} no longer has head ${p.head_ref}`;
  if (!p.head_sha || info.headSha !== p.head_sha) return `pull request #${p.pr} has moved past ${String(p.head_sha ?? '?').slice(0, 12)}; the event is stale`;
  return null;
}

/**
 * Route one event.
 * @param {string} event  GitHub event name (issues, pull_request, repository_dispatch, workflow_run, push)
 * @param {object} payload GitHub event payload
 * @param {{ files?: string[], env?: object, repo?: string, pr?: { agent: string|null, open: boolean, halted: boolean, headRef: string, headSha: string, fork: boolean }, spec?: { brief: object|null, plan: object|null } }} ctx
 *   extra facts the workflow fetched: `pr` is the pull request a dispatch names, `spec` the brief and
 *   plan found on an issue being approved (contract.mjs findSpec)
 * @returns {{ wake: object[], ignore?: string, gateViolation?: string }}
 */
export function route(event, payload, ctx = {}) {
  const env = ctx.env ?? process.env;
  const sender = classifySender(payload.sender, env);
  if (sender === 'other-bot') return { wake: [], ignore: `sender ${payload.sender.login} is not the factory app` };

  if (event === 'issues') {
    const issue = payload.issue;
    const labels = labelNames(issue);
    if (labels.includes(LABELS.halted)) return { wake: [], ignore: 'issue is halted; a human must remove factory:halted' };
    if (issue.pull_request) return { wake: [], ignore: 'pull request, not an issue' };
    const subject = { type: 'issue', number: issue.number };

    if (payload.action === 'opened') return { wake: [wake('triage', subject)] };
    if (payload.action !== 'labeled') return { wake: [], ignore: `issues.${payload.action} wakes no one` };

    const added = payload.label?.name;
    if (added === LABELS.needsSpec) return { wake: [wake('spec-writer', subject)] };
    if (added === LABELS.needsPlan) return { wake: [wake('architect', subject)] };
    if (added === LABELS.specApproved) {
      if (sender !== 'human') return { wake: [], gateViolation: `${LABELS.specApproved} added by ${payload.sender.login}; only a human may approve a spec` };
      // Approval starts paid, unattended work: refuse it, and say why on the issue, unless the issue is
      // unambiguous and its contract exists.
      const refuse = (why) => ({ wake: [], ignore: why, notice: `Not started: ${why}. Fix that, then remove and re-add \`${LABELS.specApproved}\`.` });
      const kinds = kindsOf(labels);
      if (kinds.length !== 1) return refuse(kinds.length ? `the issue has ${kinds.length} kinds (${kinds.map((k) => `kind:${k}`).join(', ')}); it needs exactly one` : `the issue has no kind label (one of ${KINDS.map((k) => `kind:${k}`).join(', ')})`);
      if (labels.includes(LABELS.blocker)) return refuse(`the issue has an open \`${LABELS.blocker}\``);
      if (!ctx.spec?.brief) return refuse('the issue has no design brief (a `## Design brief` comment by the factory or a project member)');
      if (kinds[0] === 'systems' && !ctx.spec.plan) return refuse('a systems issue needs a module plan (a `## Module plan` comment) before approval');
      return { wake: [wake(IMPLEMENTER_FOR[kinds[0]], subject)] };
    }
    return { wake: [], ignore: `label ${added} wakes no one` };
  }

  if (event === 'pull_request') {
    const pr = payload.pull_request;
    if (pr.head?.repo?.full_name !== payload.repository?.full_name) {
      return { wake: [], ignore: 'pull request from a fork; the factory runs only on branches from this repository' };
    }
    if (labelNames(pr).includes(LABELS.halted)) return { wake: [], ignore: 'pull request is halted' };
    if (pr.draft) return { wake: [], ignore: 'draft pull request' };
    const subject = { type: 'pr', number: pr.number, headRef: pr.head.ref, headSha: pr.head.sha, ...(autofixOn({ labels: labelNames(pr), author: pr.user?.login }, env) ? { autofix: true } : {}), ...(labelNames(pr).includes(LABELS.noAutofix) ? { noAutofix: true } : {}) };
    const out = [];
    // The factory's own tests and build-fix PRs (factory/pr-<n>-*) do not get tests written for them.
    const factoryFollowUp = /^factory\/pr-\d+-/.test(pr.head.ref);
    const files = ctx.files ?? [];
    // Harness-only changes are tested with npm test, which needs no Unreal: keep them off the Windows box.
    const harnessOnly = files.length > 0 && files.every((f) => HARNESS_PATHS.some((re) => re.test(f)));
    if ((payload.action === 'opened' || payload.action === 'ready_for_review') && !factoryFollowUp) out.push(wake('test-engineer', subject, harnessOnly ? { lane: 'hosted' } : {}));
    if (['opened', 'synchronize', 'reopened', 'ready_for_review'].includes(payload.action)) {
      out.push(wake('code-reviewer', subject));
      if (files.some((f) => ORIGINALITY_PATHS.some((re) => re.test(f)))) out.push(wake('originality-reviewer', subject));
    }
    return out.length ? { wake: out } : { wake: [], ignore: `pull_request.${payload.action} wakes no one` };
  }

  if (event === 'repository_dispatch') {
    const p = payload.client_payload ?? {};
    const subject = p.pr ? { type: 'pr', number: p.pr, headRef: p.head_ref, headSha: p.head_sha } : { type: 'none' };
    if (payload.action === 'build.failed') {
      if (!p.pr) return { wake: [], ignore: 'build.failed without a pull request (main is fixed by a human)' };
      const why = livePrRefusal(p, ctx.pr);
      if (why) return { wake: [], ignore: why };
      return { wake: [wake('build-doctor', { ...subject, ...(ctx.pr?.autofix ? { autofix: true } : {}), ...(ctx.pr?.noAutofix ? { noAutofix: true } : {}) }, { data: p })] };
    }
    if (payload.action === 'review.changes') {
      // A blocking review wakes the implementer that opened a factory/ PR, or, on any other branch, the
      // review-fixer, but only if the PR opted in with factory:autofix (checked on the live PR).
      const info = ctx.pr;
      const factoryBranch = isFactoryBranch(String(p.head_ref ?? ''));
      if (info?.noAutofix) return { wake: [], ignore: `pull request is labelled ${LABELS.noAutofix}; a human addresses its review` };
      if (!p.pr || (!factoryBranch && info?.autofix !== true)) return { wake: [], ignore: `review.changes is only acted on for factory/ branches or for pull requests by an authorized author (or labelled ${LABELS.autofix})` };
      // Several reviewers can block the same push; once a fix lands, the others' feedback is stale.
      const why = livePrRefusal(p, info);
      if (why) return { wake: [], ignore: why };
      if (!factoryBranch) {
        // Opted-in human PR: a fixer commits to its branch. Harness-only changes need no Unreal box.
        const files = ctx.files ?? [];
        const harnessOnly = files.length > 0 && files.every((f) => HARNESS_PATHS.some((re) => re.test(f)));
        return { wake: [wake('review-fixer', { ...subject, autofix: true }, { data: p, ...(harnessOnly ? { lane: 'hosted' } : {}) })] };
      }
      if (!IMPLEMENTERS.includes(info.agent)) return { wake: [], ignore: `pull request #${p.pr} was not opened by a factory implementer; a human addresses its review` };
      return { wake: [wake(info.agent, subject, { data: p, ...escalation(info.agent) })] };
    }
    if (payload.action === 'playtest.reported') return { wake: [wake('playtest-analyst', subject, { data: p })] };
    if (payload.action === 'session.summary') return { wake: [], ignore: 'session.summary is logged, not routed' };
    return { wake: [], ignore: `dispatch ${payload.action} wakes no one` };
  }

  if (event === 'workflow_run') {
    const run = payload.workflow_run;
    if (run.name !== CI_WORKFLOW_NAME || run.conclusion !== 'success') return { wake: [], ignore: 'not a successful CI run' };
    if (run.head_repository?.full_name !== payload.repository?.full_name) return { wake: [], ignore: 'CI run from a fork' };
    const pr = run.pull_requests?.[0];
    // A commit on main was measured as the PR that landed it; measuring it again only spends the Windows box.
    if (!pr) return { wake: [], ignore: 'CI on a commit with no pull request; its PR was already measured' };
    const subject = { type: 'pr', number: pr.number, headRef: run.head_branch, headSha: run.head_sha };
    // No runtime path changed: say so on the hosted lane, with no build and no capture. An unknown file list is measured.
    const files = ctx.files ?? [];
    const unaffected = files.length > 0 && !files.some((f) => PERF_PATHS.some((re) => re.test(f)));
    return { wake: [wake('perf-sentinel', subject, unaffected ? { lane: 'hosted', skipCapture: true } : {})] };
  }

  if (event === 'push') {
    const ref = payload.ref ?? '';
    if (ref.startsWith('refs/tags/v')) return { wake: [wake('release-captain', { type: 'tag', tag: ref.slice(10) })] };
    return { wake: [], ignore: 'push wakes no one' };
  }

  // The weekly sweep, or a person starting one by hand: the nit-sweeper works the bulk-fix checklist.
  if (event === 'schedule' || event === 'workflow_dispatch') return routeNits(ctx);

  return { wake: [], ignore: `event ${event} is not routed` };
}
