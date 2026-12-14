// Turn an agent's validated structured output into GitHub effects.
// Pure: returns a list of effects; github.mjs executes them. Agents never hold write tokens.

import { LABELS, AGENT_LABEL_ALLOW, STATUS, MAX_HOPS } from './config.mjs';
import { marker } from './hop.mjs';

const signed = (text, hop, agent) => `${text.trim()}\n\n<sub>skid-factory · ${agent} · hop ${hop}/${MAX_HOPS}</sub>\n${marker(hop, agent)}`;

/** Agent-proposed labels, filtered to the allowlist. Gate labels can never pass. */
export function allowedLabels(labels) {
  return [...new Set(labels.map((l) => l.trim()).filter((l) => AGENT_LABEL_ALLOW.some((re) => re.test(l))))];
}

/** Branch names agents may push: factory/<something>, no traversal or odd refs. */
export function isFactoryBranch(name) {
  return /^factory\/[A-Za-z0-9._\/-]{1,100}$/.test(name) && !name.includes('..') && !name.endsWith('.lock') && !name.endsWith('/');
}

export const IMPLEMENTERS = ['cpp-implementer', 'content-builder', 'story-writer'];

/** A plausible git branch name from an event (a human's head ref): no traversal, no odd refs. */
const isBranchName = (name) => typeof name === 'string' && /^[A-Za-z0-9._\/-]{1,200}$/.test(name) && !name.includes('..') && !name.startsWith('-') && !name.endsWith('.lock') && !name.endsWith('/');

/**
 * What an agent's run may push, or null: `local` is the branch the agent committed on, `remote` the
 * branch the factory pushes it to. The factory only ever pushes factory/ branches.
 * - Implementers push the factory/ branch they made, or, fixing review comments, the PR's own head.
 * - test-engineer and build-doctor push to the PR's head when it is a factory/ branch. On a human's
 *   branch they push factory/pr-<n>-tests (or -fix) instead, and the factory opens a PR into it
 *   (`newPrInto`), so the human decides whether to take the commits.
 */
export function pushPlan(agent, out, subject = {}) {
  let local = null;
  let remote = null;
  if (IMPLEMENTERS.includes(agent) && out.status === 'ready') {
    local = remote = subject.type === 'pr' ? subject.headRef : out.branch;
  } else if ((agent === 'test-engineer' && out.committed) || (agent === 'build-doctor' && out.fixed)) {
    if (!isBranchName(subject.headRef) || !Number.isInteger(subject.number)) return null;
    local = subject.headRef;
    remote = isFactoryBranch(local) ? local : `factory/pr-${subject.number}-${agent === 'test-engineer' ? 'tests' : 'fix'}`;
  }
  if (!local || !remote || !isFactoryBranch(remote)) return null;
  return { local, remote, newPrInto: remote !== local ? local : null };
}

/** The branch an agent's run pushes to, or null. */
export const pushTarget = (agent, out, subject) => pushPlan(agent, out, subject)?.remote ?? null;

/**
 * A blocking review on a factory/ branch wakes the agent that wrote it to fix the comments.
 * Human branches are never touched; MAX_HOPS bounds the rounds.
 */
function reviewChanges(ctx, reviewer, comments) {
  const s = ctx.subject;
  if (s.type !== 'pr' || !isFactoryBranch(s.headRef ?? '')) return [];
  const cap = (t, n) => String(t ?? '').slice(0, n);
  return [{
    op: 'dispatch', type: 'review.changes',
    payload: {
      pr: s.number, head_ref: s.headRef, head_sha: s.headSha, hop: ctx.hop, reviewer,
      comments: comments.slice(0, 25).map((c) => ({ path: cap(c.path, 300), line: c.line ?? null, body: cap(c.body, 1500) })),
    },
  }];
}

/** perf.json, written by the factory (not the agent) before perf-sentinel runs, decides the status. */
export function perfStatus(out, perf) {
  const budget = perf?.budget_ms ?? out.budget_ms;
  if (perf?.status === 'ok' && perf.frame?.p95 != null) {
    const p95 = Number(perf.frame.p95);
    return { state: p95 <= budget ? 'success' : 'failure', description: `p95 ${p95.toFixed(2)} ms / ${budget} ms budget`, measured: true, regressed: p95 > budget };
  }
  if (perf?.status === 'no-project' || perf?.status === 'no-scene') {
    return { state: 'success', description: perf.status === 'no-project' ? 'Nothing to measure yet: no Unreal project' : 'Nothing to measure yet: no reference scene', measured: false, regressed: false };
  }
  if (perf) return { state: 'error', description: `Not measured: ${perf.reason ?? `capture ${perf.status ?? 'failed'}`}`, measured: false, regressed: false };
  // No factory capture (older run or dry run): a number from the agent can stand, its word alone cannot.
  if (out.frame_ms != null) return { state: out.within_budget ? 'success' : 'failure', description: `${out.frame_ms.toFixed(2)} ms / ${out.budget_ms} ms budget (agent-reported)`, measured: true, regressed: !out.within_budget };
  return { state: 'error', description: 'Not measured: no factory capture', measured: false, regressed: false };
}

/** Binary assets live in Lore, not git: a human submits them from the editor after review. */
export function loreAssetsNote(out, ctx = {}) {
  const assets = out.lore_assets ?? [];
  if (!assets.length) return '';
  const where = ctx.runUrl ? `the \`assets/\` folder of the [run artifact](${ctx.runUrl})` : 'the `assets/` folder of the run artifact';
  return `\n\n### Binary assets for Lore\n\nThese are not in this PR (git does not hold binaries). They are in ${where}. After review, copy them into your Lore workspace and submit them from the editor (Revision Control > Submit Content) before merging. The artifact's \`assets/manifest.txt\` lists every asset saved during the run; if it differs from this list, ask why before submitting.\n\n${assets.map((a) => `- \`${a}\``).join('\n')}`;
}

/**
 * @param {string} agent
 * @param {object} out  validated agent output
 * @param {{ hop: number, subject: object, data?: object, perf?: object, runUrl?: string, defaultBranch?: string }} ctx
 */
const LENS_NAMES = { contract: 'contract', 'entry-points': 'entry points', bugs: 'bug checklist', rules: 'repo rules' };

/**
 * The reviewer dedupes across its four passes; this is the safety net. Comments on the same line are
 * merged into one: distinct bodies joined, blocking if any was, lenses united.
 */
export function dedupeComments(comments = []) {
  const norm = (t) => String(t).toLowerCase().replace(/\s+/g, ' ').trim();
  const byLine = new Map();
  for (const c of comments) {
    const key = `${c.path}:${c.line}`;
    const had = byLine.get(key);
    if (!had) { byLine.set(key, { ...c, lenses: [...new Set(c.lenses ?? [])], bodies: [c.body] }); continue; }
    had.blocking ||= c.blocking;
    for (const l of c.lenses ?? []) if (!had.lenses.includes(l)) had.lenses.push(l);
    if (!had.bodies.some((b) => norm(b) === norm(c.body))) had.bodies.push(c.body);
  }
  return [...byLine.values()].map(({ bodies, ...c }) => ({ ...c, body: bodies.join('\n\n---\n\n') }));
}

/** The contract the reviewer held the change to, folded under the summary so humans can check it. */
function contractNote(contract) {
  if (!contract?.length) return '';
  return `\n\n<details><summary>Contract checked (${contract.length})</summary>\n\n${contract.map((c) => `- ${c.rule} <sub>(${c.source})</sub>`).join('\n')}\n\n</details>`;
}

export function planEffects(agent, out, ctx) {
  const { hop, subject } = ctx;
  const n = subject.number;
  const say = (text) => signed(text, hop, agent);
  const fx = [];

  switch (agent) {
    case 'triage': {
      if (out.duplicate_of) {
        fx.push({ op: 'comment', issue: n, body: say(`Duplicate of #${out.duplicate_of}.\n\n${out.summary}`) });
        fx.push({ op: 'addLabels', issue: n, labels: [LABELS.duplicate] });
        fx.push({ op: 'close', issue: n, reason: 'not_planned' });
        break;
      }
      fx.push({ op: 'comment', issue: n, body: say(`**Triage:** ${out.kind}\n\n${out.summary}`) });
      const labels = allowedLabels([`kind:${out.kind}`, ...out.labels]);
      if (out.needs_spec) labels.push(LABELS.needsSpec);
      fx.push({ op: 'addLabels', issue: n, labels });
      break;
    }
    case 'spec-writer': {
      const qs = out.open_questions.length ? `\n\n### Open questions\n${out.open_questions.map((q) => `- ${q}`).join('\n')}` : '';
      fx.push({ op: 'comment', issue: n, body: say(`## Design brief\n\n${out.brief_markdown}${qs}`) });
      fx.push({ op: 'removeLabel', issue: n, label: LABELS.needsSpec });
      fx.push({ op: 'addLabels', issue: n, labels: allowedLabels([`kind:${out.kind}`]) });
      if (out.kind === 'systems') fx.push({ op: 'addLabels', issue: n, labels: [LABELS.needsPlan] });
      else fx.push({ op: 'addLabels', issue: n, labels: [LABELS.specReady] });
      break;
    }
    case 'architect': {
      fx.push({ op: 'comment', issue: n, body: say(`## Module plan\n\n${out.module_plan_markdown}\n\n## Test plan\n\n${out.test_plan_markdown}`) });
      fx.push({ op: 'removeLabel', issue: n, label: LABELS.needsPlan });
      fx.push({ op: 'addLabels', issue: n, labels: [LABELS.specReady] });
      break;
    }
    case 'cpp-implementer':
    case 'content-builder':
    case 'story-writer': {
      // Woken by review.changes: the PR exists; report on it instead of opening another.
      if (subject.type === 'pr') {
        if (out.status === 'blocked') {
          fx.push({ op: 'comment', issue: n, body: say(`**Could not address the review:**\n\n${out.body_markdown}`) });
          fx.push({ op: 'addLabels', issue: n, labels: [LABELS.blocker] });
        } else {
          if (!pushPlan(agent, out, subject)) throw new Error(`branch "${subject.headRef}" is not a factory/ branch`);
          fx.push({ op: 'comment', issue: n, body: say(`## Review addressed${ctx.data?.reviewer ? ` (${ctx.data.reviewer})` : ''}\n\n${out.body_markdown}${loreAssetsNote(out, ctx)}`) });
        }
        break;
      }
      if (out.status === 'blocked') {
        fx.push({ op: 'comment', issue: n, body: say(`**Blocked:**\n\n${out.body_markdown}`) });
        fx.push({ op: 'addLabels', issue: n, labels: [LABELS.blocker] });
        break;
      }
      if (!isFactoryBranch(out.branch)) throw new Error(`branch "${out.branch}" is not a factory/ branch`);
      fx.push({ op: 'createPr', head: out.branch, base: ctx.defaultBranch ?? 'main', title: out.title, body: signed(`${out.body_markdown}${loreAssetsNote(out, ctx)}\n\nCloses #${n}`, hop, agent), issue: n });
      fx.push({ op: 'addLabels', issue: n, labels: [LABELS.inPr] });
      break;
    }
    case 'test-engineer': {
      const plan = pushPlan(agent, out, subject);
      const list = out.tests_added.length ? `\n\n${out.tests_added.map((t) => `- \`${t}\``).join('\n')}` : '';
      if (plan?.newPrInto) {
        fx.push({ op: 'createPr', head: plan.remote, base: plan.newPrInto, title: `Tests for #${n}`, body: signed(`Tests for #${n}, as a pull request into \`${plan.newPrInto}\` because the factory never pushes to a human's branch. Merge it into your branch to take them.\n\n${out.summary_markdown}${list}`, hop, agent), issue: n });
      } else {
        fx.push({ op: 'comment', issue: n, body: say(`## Tests\n\n${out.summary_markdown}${list}`) });
      }
      break;
    }
    case 'code-reviewer': {
      out = { ...out, comments: dedupeComments(out.comments) };
      const blocking = out.comments.some((c) => c.blocking);
      const pass = out.verdict === 'pass' && !blocking;
      fx.push({
        op: 'review', pr: n, commitId: subject.headSha,
        event: pass ? 'COMMENT' : 'REQUEST_CHANGES',
        body: say(`${out.summary_markdown}${contractNote(out.contract)}`),
        comments: out.comments.map((c) => ({ path: c.path, line: c.line, side: 'RIGHT', body: `${c.blocking ? '**Blocking:** ' : ''}${c.body}${c.lenses?.length ? `\n\n<sub>Found by: ${c.lenses.map((l) => LENS_NAMES[l] ?? l).join(', ')}</sub>` : ''}` })),
      });
      fx.push({ op: 'status', sha: subject.headSha, context: STATUS.codeReview, state: pass ? 'success' : 'failure', description: pass ? 'No blocking comments' : 'Blocking review comments open', targetUrl: ctx.runUrl });
      if (!pass) fx.push(...reviewChanges(ctx, agent, [{ path: '(summary)', body: out.summary_markdown }, ...out.comments.filter((c) => c.blocking)]));
      break;
    }
    case 'originality-reviewer': {
      const pass = out.verdict === 'pass' && out.findings.length === 0;
      fx.push({
        op: 'review', pr: n, commitId: subject.headSha,
        event: pass ? 'COMMENT' : 'REQUEST_CHANGES',
        body: say(`## Originality review: ${pass ? 'pass' : 'too close'}\n\n${out.summary_markdown}`),
        comments: out.findings.map((f) => ({ path: f.path, line: f.line, side: 'RIGHT', body: `**Too close to:** ${f.too_close_to}\n\n${f.why}\n\n**Try instead:** ${f.suggestion}` })),
      });
      fx.push({ op: 'status', sha: subject.headSha, context: STATUS.originality, state: pass ? 'success' : 'failure', description: pass ? 'Original' : 'A beat reads as a copy', targetUrl: ctx.runUrl });
      if (!pass) fx.push(...reviewChanges(ctx, agent, [{ path: '(summary)', body: out.summary_markdown }, ...out.findings.map((f) => ({ path: f.path, line: f.line, body: `Too close to: ${f.too_close_to}. ${f.why} Try instead: ${f.suggestion}` }))]));
      break;
    }
    case 'perf-sentinel': {
      // The factory's own capture (ctx.perf) decides the status; the agent explains the numbers.
      const st = perfStatus(out, ctx.perf);
      if (subject.type === 'pr') fx.push({ op: 'comment', issue: n, body: say(`## Performance\n\n${out.report_markdown}`) });
      fx.push({ op: 'status', sha: subject.headSha, context: STATUS.perf, state: st.state, description: st.description, targetUrl: ctx.runUrl });
      if (st.regressed) fx.push(...reviewChanges(ctx, agent, [{ path: '(perf)', body: `${st.description}\n\n${out.report_markdown}` }]));
      break;
    }
    case 'build-doctor': {
      const plan = pushPlan(agent, out, subject);
      if (plan?.newPrInto) {
        fx.push({ op: 'createPr', head: plan.remote, base: plan.newPrInto, title: `Build fix for #${n}`, body: signed(`A build fix for #${n}, as a pull request into \`${plan.newPrInto}\` because the factory never pushes to a human's branch.\n\n${out.diagnosis_markdown}`, hop, agent), issue: n });
      } else {
        fx.push({ op: 'comment', issue: n, body: say(`## Build doctor: ${out.fixed ? 'fix pushed' : 'needs a human'}\n\n${out.diagnosis_markdown}`) });
      }
      if (!out.fixed) fx.push({ op: 'addLabels', issue: n, labels: [LABELS.blocker] });
      break;
    }
    case 'playtest-analyst': {
      const build = ctx.data?.build ? `\n\nFound in build \`${ctx.data.build}\`${ctx.data.report_url ? ` ([report](${ctx.data.report_url}))` : ''}.` : '';
      for (const f of out.findings) {
        fx.push({ op: 'createIssue', title: f.title, body: signed(`${f.body_markdown}${build}`, hop, agent), labels: [LABELS.playtest, `kind:${f.kind}`, `severity:${f.severity}`] });
      }
      break;
    }
    case 'release-captain':
      fx.push({ op: 'draftRelease', tag: subject.tag, name: subject.tag, body: `${out.changelog_markdown}\n\n---\n\n### Store text (draft)\n\n${out.store_text_markdown}\n\n${marker(hop, agent)}` });
      break;
    default:
      throw new Error(`no effect plan for agent ${agent}`);
  }
  return fx;
}
