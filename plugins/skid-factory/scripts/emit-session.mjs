#!/usr/bin/env node
// Stop: desk sessions become factory events too. When a turn ends with new commits,
// POST a session.summary repository_dispatch to the event bus (GitHub).
// Opt-in: set SKID_FACTORY_EMIT=1 on the workstation. Never blocks; failures are silent.
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { join } from 'node:path';
import { readInput, projectDir, run } from './lib/hook.mjs';

const input = readInput();
if (process.env.SKID_FACTORY_EMIT !== '1' || process.env.SKID_FACTORY_AGENT) process.exit(0); // CI agents report through apply
const root = projectDir(input);
const git = (args) => run('git', args, { cwd: root, timeout: 10_000 });

const head = git(['rev-parse', 'HEAD']).stdout.trim();
if (!head) process.exit(0);
const stateDir = join(root, '.git', 'skid-factory');
const stateFile = join(stateDir, 'last-emit.json');
let last = null;
try { last = JSON.parse(readFileSync(stateFile, 'utf8')).head; } catch {}
if (last === head) process.exit(0);

const range = last ? `${last}..${head}` : '-5';
const commits = git(['log', '--format=%h %s', ...(last ? [range] : ['-5'])]).stdout.trim().split(/\r?\n/).filter(Boolean).slice(0, 20);
const branch = git(['rev-parse', '--abbrev-ref', 'HEAD']).stdout.trim();
const token = process.env.SKID_FACTORY_DISPATCH_TOKEN || run('gh', ['auth', 'token'], { timeout: 5000 }).stdout.trim();
const remote = git(['remote', 'get-url', 'origin']).stdout.trim();
const repo = /github\.com[/:]([^/]+\/[^/.]+)/.exec(remote)?.[1];
if (!token || !repo) process.exit(0);

const payload = {
  event_type: 'session.summary',
  client_payload: {
    hop: 0,
    session_id: input.session_id,
    branch,
    head,
    commits,
    summary: String(input.last_assistant_message ?? '').slice(0, 4000),
  },
};
try {
  const res = await fetch(`https://api.github.com/repos/${repo}/dispatches`, {
    method: 'POST',
    headers: { authorization: `Bearer ${token}`, accept: 'application/vnd.github+json', 'user-agent': 'skid-factory' },
    body: JSON.stringify(payload),
    signal: AbortSignal.timeout(8000),
  });
  if (res.ok) {
    mkdirSync(stateDir, { recursive: true });
    writeFileSync(stateFile, JSON.stringify({ head, at: new Date().toISOString() }));
  }
} catch {}
