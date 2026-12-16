#!/usr/bin/env node
// Mechanical originality pass: scans files for denylisted TD2192 terms.
import { readFileSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { loadDenylist, deniedTerms } from '../write-scene/scene.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../..');
const DENYLIST = join(ROOT, 'docs', 'originality', 'denylist.json');
const SCOPE = ['Content/Data/Story/', 'docs/story/', 'docs/art-briefs/', 'tests/fixtures/playtest-build/'];
// Scanned on every default run, even when unchanged: the BUILD.txt golden carries the credit.
const ALWAYS = ['tests/fixtures/playtest-build/BUILD.txt'];

/** Whole lines that are exempt, read from the denylist's "allowlist" (the reviewed credit line only). */
export function loadAllowlist(path = DENYLIST) {
  try { return (JSON.parse(readFileSync(path, 'utf8')).allowlist ?? []).map((a) => String(a.line ?? '').trim()).filter(Boolean); } catch { return []; }
}

// A line is exempt only when, trimmed, it equals an allowlisted line exactly. Other terms on the line still count.
export function scanText(text, terms, allowlist = []) {
  return text.split(/\r?\n/).flatMap((l, i) => {
    if (allowlist.includes(l.trim())) return [];
    return deniedTerms(l, terms).map((t) => ({ line: i + 1, term: t, text: l.trim().slice(0, 160) }));
  });
}

function changedFiles() {
  const git = (...a) => execFileSync('git', a, { cwd: ROOT, encoding: 'utf8' }).trim();
  let base = 'HEAD';
  try { base = git('merge-base', 'HEAD', 'origin/main'); } catch {}
  const out = git('diff', '--name-only', base, '--', ...SCOPE) + '\n' + git('ls-files', '--others', '--exclude-standard', '--', ...SCOPE);
  return [...new Set(out.split('\n').filter(Boolean))];
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const terms = loadDenylist();
  const allowlist = loadAllowlist();
  const files = process.argv.length > 2 ? process.argv.slice(2) : [...new Set([...changedFiles(), ...ALWAYS])];
  let hits = 0;
  for (const f of files) {
    const p = join(ROOT, f);
    if (!existsSync(p)) continue;
    for (const h of scanText(readFileSync(p, 'utf8'), terms, allowlist)) {
      hits++;
      console.log(`${f}:${h.line}: "${h.term}" — ${h.text}`);
    }
  }
  console.log(hits ? `${hits} denylist hit(s).` : `No denylist hits in ${files.length} file(s).`);
  process.exit(hits ? 1 : 0);
}
