#!/usr/bin/env node
// Mechanical originality pass: scans files for denylisted TD2192 terms.
import { readFileSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { loadDenylist, deniedTerms } from '../write-scene/scene.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../..');
const SCOPE = ['Content/Data/Story/', 'docs/story/', 'docs/art-briefs/'];

export function scanText(text, terms) {
  return text.split(/\r?\n/).flatMap((l, i) => deniedTerms(l, terms).map((t) => ({ line: i + 1, term: t, text: l.trim().slice(0, 160) })));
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
  const files = process.argv.length > 2 ? process.argv.slice(2) : changedFiles();
  let hits = 0;
  for (const f of files) {
    const p = join(ROOT, f);
    if (!existsSync(p)) continue;
    for (const h of scanText(readFileSync(p, 'utf8'), terms)) {
      hits++;
      console.log(`${f}:${h.line}: "${h.term}" — ${h.text}`);
    }
  }
  console.log(hits ? `${hits} denylist hit(s).` : `No denylist hits in ${files.length} file(s).`);
  process.exit(hits ? 1 : 0);
}
