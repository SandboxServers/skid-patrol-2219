#!/usr/bin/env node
// SessionStart: every session starts with the factory's state —
// current milestone, last CI result, open blockers and halted chains.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { readInput, projectDir, run, findUproject } from './lib/hook.mjs';

const input = readInput();
const root = projectDir(input);
const lines = ['Skid Patrol 2219 factory state at session start:'];

try {
  const m = JSON.parse(readFileSync(join(root, 'factory', 'milestone.json'), 'utf8'));
  lines.push(`- Current milestone: ${m.id} — ${m.name}. Gate: ${m.gate}.`);
  if (m.focus?.length) lines.push(`- Milestone focus: ${m.focus.join('; ')}.`);
} catch {
  lines.push('- Current milestone: unknown (factory/milestone.json missing).');
}

lines.push(`- Unreal project: ${findUproject(root) ? 'present' : 'not created yet (C++/Unreal hooks and CI stages skip until a .uproject exists)'}.`);

const gh = (args) => run('gh', args, { cwd: root, timeout: 8000 });
const ci = gh(['run', 'list', '--workflow', 'Factory CI', '--limit', '1', '--json', 'conclusion,status,headBranch,url,displayTitle']);
if (ci.ok) {
  const r = JSON.parse(ci.stdout || '[]')[0];
  lines.push(r ? `- Last CI run: ${r.conclusion || r.status} on ${r.headBranch} ("${r.displayTitle}") ${r.url}` : '- Last CI run: none yet.');
} else {
  lines.push('- Last CI run: unavailable (gh offline or not authenticated).');
}
for (const [label, what] of [['blocker', 'Open blockers'], ['factory:halted', 'Halted factory chains'], ['spec:ready', 'Specs waiting for approval']]) {
  const r = gh(['issue', 'list', '--label', label, '--state', 'open', '--limit', '10', '--json', 'number,title']);
  if (!r.ok) continue;
  const items = JSON.parse(r.stdout || '[]');
  lines.push(`- ${what}: ${items.length ? items.map((i) => `#${i.number} ${i.title}`).join('; ') : 'none'}.`);
}

process.stdout.write(JSON.stringify({ hookSpecificOutput: { hookEventName: 'SessionStart', additionalContext: lines.join('\n') } }));
