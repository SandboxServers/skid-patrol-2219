// Shared helpers for skid-factory hook scripts.
import { readFileSync, existsSync, readdirSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { relative, resolve, isAbsolute, join } from 'node:path';

export function readInput() {
  try {
    const raw = readFileSync(0, 'utf8');
    return raw.trim() ? JSON.parse(raw) : {};
  } catch {
    return {};
  }
}

export function projectDir(input = {}) {
  return resolve(process.env.CLAUDE_PROJECT_DIR || input.cwd || process.cwd());
}

/** Repo-relative path with forward slashes, or null if outside the repo. */
export function repoPath(file, root) {
  if (!file) return null;
  const abs = isAbsolute(file) ? file : resolve(root, file);
  const rel = relative(root, abs).replace(/\\/g, '/');
  if (!rel || rel.startsWith('../') || rel === '..' || isAbsolute(rel)) return null;
  return rel;
}

export function run(cmd, args, { cwd, timeout = 60_000, env } = {}) {
  const r = spawnSync(cmd, args, { cwd, timeout, encoding: 'utf8', env: { ...process.env, ...env }, maxBuffer: 32 * 1024 * 1024, windowsHide: true });
  return { ok: r.status === 0 && !r.error, status: r.status, stdout: r.stdout ?? '', stderr: r.stderr ?? '', error: r.error };
}

/** The .uproject at the repo root, if the Unreal project exists yet. */
export function findUproject(root) {
  try {
    const f = readdirSync(root).find((n) => n.endsWith('.uproject'));
    return f ? join(root, f) : null;
  } catch {
    return null;
  }
}

/** Block with a reason Claude sees (exit 2 + stderr). */
export function block(reason) {
  process.stderr.write(`${reason}\n`);
  process.exit(2);
}

export function findClangFormat() {
  const candidates = [process.env.CLANG_FORMAT, 'clang-format'];
  if (process.platform === 'win32') candidates.push('C:/Program Files/LLVM/bin/clang-format.exe');
  for (const c of candidates.filter(Boolean)) {
    if (c.includes('/') && !existsSync(c)) continue;
    const r = run(c, ['--version'], { timeout: 5000 });
    if (r.ok) return c;
  }
  return null;
}

export const tail = (s, n = 4000) => (s.length > n ? `…${s.slice(-n)}` : s);
