#!/usr/bin/env node
// TaskCompleted / SubagentStop: tests for the touched areas must pass before "done".
// Exit 2 refuses completion. After MAX_REFUSALS refusals in one session it lets go
// with a warning, so a broken environment cannot trap an agent forever.
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { readInput, projectDir, run, findUproject, tail, block } from './lib/hook.mjs';
import { areasFor, isEditingAgent, testPrefixFor } from './lib/areas.mjs';

const MAX_REFUSALS = 3;
const input = readInput();
const root = projectDir(input);
if (process.env.SKID_REQUIRE_TESTS === '0') process.exit(0);
if (input.hook_event_name === 'SubagentStop' && !isEditingAgent(input.agent_type)) process.exit(0);

// Changed files: uncommitted work plus commits on this branch since it left main.
const git = (args) => run('git', args, { cwd: root, timeout: 15_000 });
const files = new Set();
for (const l of git(['status', '--porcelain', '--untracked-files=all']).stdout.split(/\r?\n/)) {
  const f = l.slice(3).split(' -> ').pop()?.trim().replace(/^"|"$/g, '');
  if (f) files.add(f);
}
const base = git(['merge-base', 'HEAD', 'origin/main']);
if (base.ok) for (const f of git(['diff', '--name-only', `${base.stdout.trim()}...HEAD`]).stdout.split(/\r?\n/)) if (f) files.add(f);

const areas = areasFor([...files]);
const failures = [];

if (areas.harness) {
  const r = run(process.execPath, ['--test', 'tests/**/*.test.mjs'], { cwd: root, timeout: 300_000, env: { SKID_REQUIRE_TESTS: '0' } });
  if (!r.ok) failures.push(`Harness tests (npm test) failed:\n${tail(r.stdout + r.stderr)}`);
}
if (areas.story) {
  const r = run('node', [join(root, 'plugins/skid-factory/skills/write-scene/scene.mjs'), 'validate'], { cwd: root, timeout: 60_000 });
  if (!r.ok) failures.push(`Story data failed validation:\n${tail(r.stdout + r.stderr)}`);
}
if (areas.modules.length && findUproject(root) && process.platform === 'win32') {
  const filter = areas.modules.map(testPrefixFor).join('+');
  const r = run('pwsh', ['-NoProfile', '-File', join(root, 'scripts/unreal/test.ps1'), '-Filter', filter], { cwd: root, timeout: 1_100_000 });
  if (!r.ok) failures.push(`Unreal automation tests (${filter}) failed:\n${tail(r.stdout + r.stderr)}`);
}

if (!failures.length) process.exit(0);

// Refusal counter per session.
const dir = join(tmpdir(), 'skid-factory');
mkdirSync(dir, { recursive: true });
const counter = join(dir, `refusals-${input.session_id ?? 'none'}-${input.agent_id ?? 'main'}.json`);
let n = 0;
try { n = JSON.parse(readFileSync(counter, 'utf8')).n; } catch {}
if (n >= MAX_REFUSALS) {
  process.stderr.write(`Tests still failing after ${MAX_REFUSALS} refusals; letting go. Report this as not done:\n${failures.join('\n\n')}`);
  process.exit(0);
}
writeFileSync(counter, JSON.stringify({ n: n + 1 }));
block(`Not done: tests for the touched areas must pass (attempt ${n + 1}/${MAX_REFUSALS}).\n\n${failures.join('\n\n')}`);
