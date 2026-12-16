#!/usr/bin/env node
// The reconcile scan's cadence line (#135): appends the previous reconcile run and, if the gap was over 45 minutes, a
// warning to the job summary. Read-only (gh run list). It never rewrites the tracking comment and never fails the job.
// Decision: factory/lib/reconcile-cadence.mjs (cadenceLines).
//
//   GITHUB_RUN_ID, GITHUB_REPOSITORY, GITHUB_STEP_SUMMARY and GH_TOKEN (actions: read) come from the environment.

import { execFileSync } from 'node:child_process';
import { appendFileSync } from 'node:fs';
import { cadenceLines, RECONCILE_WORKFLOW } from './lib/reconcile-cadence.mjs';

const repo = process.env.GITHUB_REPOSITORY;
const summary = process.env.GITHUB_STEP_SUMMARY;
let lines;
try {
  if (!repo) throw new Error('GITHUB_REPOSITORY is not set');
  const out = execFileSync('gh', ['run', 'list', '--repo', repo, '--workflow', RECONCILE_WORKFLOW, '--limit', '20', '--json', 'databaseId,createdAt,event'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
  lines = cadenceLines(JSON.parse(out), process.env.GITHUB_RUN_ID, Date.now());
} catch (e) {
  lines = [`Previous reconcile run: unavailable (${String(e?.message ?? e).split('\n')[0].slice(0, 200)})`];
}
const warn = lines.filter((l) => l.startsWith('Reconcile cadence slipped'));
const text = `### Reconcile cadence\n${lines.map((l) => `- ${l}`).join('\n')}\n`;
console.log(text);
if (summary) {
  try { appendFileSync(summary, text); } catch { /* the summary is optional */ }
}
if (warn.length) console.log(`::warning::${warn[0]}`);
process.exitCode = 0;
