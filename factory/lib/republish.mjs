// Pure checks for `republish --run N`. Each returns null when the republish may go on, or { outcome, reason }
// when it must stop. The CLI turns a refusal into a Refused error before anything reaches GitHub.
import { isPreserved, normalizeOutcome } from './outcome.mjs';

/** Written into the run's start comment once a republish has published, so a second republish of the same run is refused. */
export const republishedMarker = (runId) => `<!-- skid-factory:republished run=${Number(runId)} -->`;

/** True when the start comment body already records a republish of this run. */
export function alreadyRepublished(body, runId) {
  return String(body ?? '').includes(republishedMarker(runId));
}

/**
 * The run.json kept with the preserved artifact. It is required: it is the only record that the publish failed
 * (an agent job's own run.json would show the agent's outcome, and that artifact expires before a human acts).
 */
export function runRefusal(run, runId) {
  if (!run) return { outcome: 'validation_failed', reason: 'the run kept no run.json' };
  const outcome = String(normalizeOutcome(run.outcome));
  if (!isPreserved(outcome)) return { outcome, reason: 'only a run whose publish failed can be republished' };
  if (String(run.run_id) !== String(runId)) return { outcome: 'validation_failed', reason: `the artifact is for run ${run.run_id}, not ${runId}` };
  return null;
}

/** Pushing a branch that changes .github/workflows/** needs the workflows permission, which the App may lack. */
export const WORKFLOW_PATH = /^\.github\/workflows\//;

export function workflowRefusal(changedPaths, { allowed = false } = {}) {
  const touched = changedPaths.filter((p) => WORKFLOW_PATH.test(p));
  if (touched.length === 0 || allowed) return null;
  return {
    outcome: 'permission_denied',
    reason: `the branch changes ${touched.slice(0, 5).join(', ')}; pushing workflow files needs the workflows permission. `
      + 'Grant it to the App, then set the repository variable FACTORY_CAN_WRITE_WORKFLOWS to true and run republish again.',
  };
}

/** The workflow switch is read from the environment only; the republish job passes it from a repository variable. */
export const workflowsAllowed = (env) => String(env.FACTORY_CAN_WRITE_WORKFLOWS ?? '').toLowerCase() === 'true';

/**
 * The telemetry record a republish writes. It costs nothing and makes no model call: the publish is the only work,
 * and the original run's record (publication_failed) is left as it was.
 */
export function republishedTelemetry({ agent, hop, event, subject, head, runId, runAttempt, runIdNow, now = new Date() }) {
  return {
    agent, hop, event,
    subject: { type: subject.type, number: subject.number, head_sha: head },
    run_id: Number(runIdNow ?? 0), run_attempt: Number(runAttempt ?? 1), started_at: now.toISOString(),
    wall_ms: 0, model_calls: 0, num_turns: 0, cost_usd: 0, usage: {}, outcome: 'completed', republished_from: Number(runId),
  };
}
