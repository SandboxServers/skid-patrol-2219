// Actions reader: queue time and publish outcome, read from GitHub Actions run and job records.
//
// Read-only (GET only), so it runs under the factory's read token. Every lookup is cached per run, and the
// whole reader stops asking GitHub after ACTIONS_CALL_CAP calls, so a report over a long history has a fixed
// API budget. A run that could not be read is counted and left alone; it never guesses.
//
// Assumption: matrix job names contain the agent name (for example "agent-windows (cpp-implementer)").
// The apply job is the one named "apply...". Both are checked by name, not by position.

export const ACTIONS_CALL_CAP = 300;

/** Seconds from a run's creation to a job's start: the time it waited for a runner. Null if either is unknown. */
export function queuedSeconds(createdAt, startedAt) {
  const a = Date.parse(createdAt);
  const b = Date.parse(startedAt);
  if (!Number.isFinite(a) || !Number.isFinite(b) || b < a) return null;
  return Math.round((b - a) / 1000);
}

/** The job that ran an agent (or the apply job, for agent 'apply'). Null when no job matches. */
export function jobFor(jobs, agent) {
  const want = String(agent ?? '').toLowerCase();
  if (!want) return null;
  const match = want === 'apply'
    ? (j) => /^apply\b/i.test(String(j.name ?? ''))
    : (j) => String(j.name ?? '').toLowerCase().includes(want);
  return (jobs ?? []).find(match) ?? null;
}

/**
 * A reader over the Actions API. `gh` is the github.mjs client (req(method, path)). Each run's record and job
 * list is fetched at most once; `stats()` says how many calls were made, whether the cap was hit, and how
 * many lookups failed.
 */
export function createActionsReader({ gh, cap = ACTIONS_CALL_CAP } = {}) {
  const runs = new Map();
  const jobs = new Map();
  let calls = 0;
  let errors = 0;
  let capped = false;

  async function get(path, cache, key) {
    if (cache.has(key)) return cache.get(key);
    if (calls >= cap) {
      capped = true;
      return null;
    }
    calls++;
    let value = null;
    try {
      value = await gh.req('GET', path);
    } catch {
      errors++;
    }
    cache.set(key, value);
    return value;
  }

  return {
    /** The run record (created_at, run_started_at, ...), or null. */
    run: (runId) => get(`/repos/{repo}/actions/runs/${runId}`, runs, String(runId)),
    /** The run's job list, or null. */
    jobs: async (runId) => (await get(`/repos/{repo}/actions/runs/${runId}/jobs?per_page=100`, jobs, String(runId)))?.jobs ?? null,
    stats: () => ({ calls, errors, capped, cap }),
  };
}

/**
 * Fill in what the ledger does not yet know, from Actions: queued_s (run created to job started) and publish
 * (the apply job's conclusion: 'ok' on success, { failed: [] } on failure). A field already set is never
 * overwritten, and a run without a run_id is left as it is. Returns the runs plus what was filled.
 */
export async function backfillRuns(runs, reader) {
  const filled = { queued: 0, publish: 0, unreadable: 0 };
  const out = [];
  for (const r of runs) {
    if (r.run_id == null || (r.queued_s != null && r.publish != null)) {
      out.push(r);
      continue;
    }
    const jobs = await reader.jobs(r.run_id);
    if (!jobs) {
      filled.unreadable++;
      out.push(r);
      continue;
    }
    const next = { ...r };
    if (next.queued_s == null) {
      const job = jobFor(jobs, r.agent);
      const run = job?.started_at ? await reader.run(r.run_id) : null;
      const q = run ? queuedSeconds(run.created_at, job.started_at) : null;
      if (q != null) {
        next.queued_s = q;
        filled.queued++;
      }
    }
    if (next.publish == null) {
      const apply = jobFor(jobs, 'apply');
      if (apply?.conclusion === 'success') {
        next.publish = 'ok';
        filled.publish++;
      } else if (apply?.conclusion === 'failure') {
        next.publish = { failed: [] };
        filled.publish++;
      }
    }
    out.push(next);
  }
  return { runs: out, filled, ...reader.stats() };
}
