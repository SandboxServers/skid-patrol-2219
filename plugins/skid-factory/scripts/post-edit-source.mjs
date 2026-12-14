#!/usr/bin/env node
// PostToolUse on Source/**: clang-format the file, then a fast compile of the touched module.
// Errors go to stderr with exit 2, which lands them in Claude's next turn.
// SKID_FAST_COMPILE=0 turns the compile off (formatting still runs).
import { join } from 'node:path';
import { readInput, projectDir, repoPath, run, findUproject, findClangFormat, tail } from './lib/hook.mjs';
import { moduleOf } from './lib/areas.mjs';

const CPP_RE = /\.(h|hpp|cpp|cc|inl)$/i;

const input = readInput();
const root = projectDir(input);
const rel = repoPath(input.tool_input?.file_path, root);
const mod = moduleOf(rel);
if (!mod || !CPP_RE.test(rel)) process.exit(0);

const problems = [];
const cf = findClangFormat();
if (cf) {
  const r = run(cf, ['-i', '--style=file', '--fallback-style=none', join(root, rel)], { cwd: root, timeout: 30_000 });
  if (!r.ok) problems.push(`clang-format failed on ${rel}:\n${tail(r.stderr)}`);
} else {
  problems.push('clang-format is not installed; run scripts/setup/setup-workstation.ps1.');
}

if (process.env.SKID_FAST_COMPILE !== '0' && findUproject(root) && process.platform === 'win32') {
  const r = run('pwsh', ['-NoProfile', '-File', join(root, 'scripts', 'unreal', 'build.ps1'), '-Module', mod, '-Fast'], { cwd: root, timeout: 540_000 });
  if (!r.ok) {
    const errs = (r.stdout + r.stderr).split(/\r?\n/).filter((l) => /\berror\b|: fatal|LNK\d{4}/i.test(l));
    problems.push(`Fast compile of module ${mod} failed:\n${tail((errs.length ? errs : [r.stdout + r.stderr]).join('\n'))}`);
  }
}

if (problems.length) {
  process.stderr.write(problems.join('\n\n'));
  process.exit(2);
}
