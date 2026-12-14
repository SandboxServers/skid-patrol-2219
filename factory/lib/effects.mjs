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

/**
 * The branch an agent's run may push, or null. Implementers push the factory/ branch they made;
 * test-engineer and build-doctor push to the pull request's head only when it is a factory/ branch.
 * Humans' branches are never pushed by the factory; their commits stay in the run's artifact.
 */
export function pushTarget(agent, out, subject = {}) {
  let branch = null;
  if (['cpp-implementer', 'content-builder', 'story-writer'].includes(agent) && out.status === 'ready') branch = out.branch;
  else if (agent === 'test-engineer' && out.committed) branch = subject.headRef;
  else if (agent === 'build-doctor' && out.fixed) branch = subject.headRef;
  return branch && isFactoryBranch(branch) ? branch : null;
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
 * @param {{ hop: number, subject: object, runUrl?: string, defaultBranch?: string }} ctx
 */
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
    case 'test-engineer':
      fx.push({ op: 'comment', issue: n, body: say(`## Tests${out.committed && !pushTarget(agent, out, subject) ? ' (committed in the run artifact; this branch is not a factory branch, so apply them by hand)' : ''}\n\n${out.summary_markdown}${out.tests_added.length ? `\n\n${out.tests_added.map((t) => `- \`${t}\``).join('\n')}` : ''}`) });
      break;
    case 'code-reviewer': {
      const blocking = out.comments.some((c) => c.blocking);
      const pass = out.verdict === 'pass' && !blocking;
      fx.push({
        op: 'review', pr: n, commitId: subject.headSha,
        event: pass ? 'COMMENT' : 'REQUEST_CHANGES',
        body: say(out.summary_markdown),
        comments: out.comments.map((c) => ({ path: c.path, line: c.line, side: 'RIGHT', body: `${c.blocking ? '**Blocking:** ' : ''}${c.body}` })),
      });
      fx.push({ op: 'status', sha: subject.headSha, context: STATUS.codeReview, state: pass ? 'success' : 'failure', description: pass ? 'No blocking comments' : 'Blocking review comments open', targetUrl: ctx.runUrl });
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
      break;
    }
    case 'perf-sentinel': {
      // No number: either nothing to measure yet (within_budget true) or the capture could not run,
      // which is an infrastructure error, not a perf regression.
      const measured = out.frame_ms != null;
      const desc = measured ? `${out.frame_ms.toFixed(2)} ms / ${out.budget_ms} ms budget` : out.within_budget ? 'Nothing to measure yet' : 'Not measured: capture did not run';
      const state = measured ? (out.within_budget ? 'success' : 'failure') : (out.within_budget ? 'success' : 'error');
      if (subject.type === 'pr') fx.push({ op: 'comment', issue: n, body: say(`## Performance\n\n${out.report_markdown}`) });
      fx.push({ op: 'status', sha: subject.headSha, context: STATUS.perf, state, description: desc, targetUrl: ctx.runUrl });
      break;
    }
    case 'build-doctor':
      fx.push({ op: 'comment', issue: n, body: say(`## Build doctor: ${!out.fixed ? 'needs a human' : pushTarget(agent, out, subject) ? 'fix pushed' : 'fix in the run artifact (not a factory branch; apply by hand)'}\n\n${out.diagnosis_markdown}`) });
      if (!out.fixed) fx.push({ op: 'addLabels', issue: n, labels: [LABELS.blocker] });
      break;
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
