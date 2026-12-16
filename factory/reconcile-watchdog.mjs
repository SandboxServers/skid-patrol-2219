#!/usr/bin/env node
// The reconcile watchdog (#135). factory.yml runs it on every factory wake, beside `route`, so reconcile keeps a
// cadence even when GitHub drops its `schedule` run. It starts one reconcile sweep when the newest one is stale.
// It never fails: every error is logged to the job summary, and it exits 0. It wakes no agent, adds no label and
// posts no comment. Decision: factory/lib/reconcile-cadence.mjs (runWatchdog, shouldDispatchReconcile).
//
//   GITHUB_REPOSITORY, DEFAULT_BRANCH and GH_TOKEN (actions: write) come from the environment.
//   node factory/reconcile-watchdog.mjs

import { execFileSync } from 'node:child_process';
import { appendFileSync } from 'node:fs';
import { runWatchdog, RECONCILE_WORKFLOW } from './lib/reconcile-cadence.mjs';

const repo = process.env.GITHUB_REPOSITORY;
const ref = process.env.DEFAULT_BRANCH || 'main';
const summary = process.env.GITHUB_STEP_SUMMARY;
const lines = [];
const log = (line) => { lines.push(line); console.log(line); };

function gh(args) {
  return execFileSync('gh', args, { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
}

try {
  if (!repo) throw new Error('GITHUB_REPOSITORY is not set');
  runWatchdog({
    now: Date.now(),
    log,
    listRuns: () => JSON.parse(gh(['run', 'list', '--repo', repo, '--workflow', RECONCILE_WORKFLOW, '--limit', '5', '--json', 'createdAt,status'])),
    dispatch: () => { gh(['workflow', 'run', RECONCILE_WORKFLOW, '--repo', repo, '--ref', ref]); },
  });
} catch (e) {
  log(`reconcile watchdog: skipped (${String(e?.message ?? e).split('\n')[0].slice(0, 200)})`);
}

if (summary) {
  try { appendFileSync(summary, `### Reconcile watchdog\n${lines.map((l) => `- ${l}`).join('\n')}\n`); } catch { /* the summary is optional */ }
}
process.exitCode = 0;
