import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import * as checkpoint from '../factory/lib/checkpoint.mjs';
import * as capture from '../factory/lib/checkpoint-capture.mjs';

const doc = readFileSync(new URL('../docs/factory.md', import.meta.url), 'utf8');
const start = doc.indexOf('## Checkpoints');
const section = start < 0 ? '' : doc.slice(start, doc.indexOf('\n## ', start + 5));

test('factory.md has a Checkpoints section before Fix rounds', () => {
  assert.ok(start >= 0);
  assert.ok(start < doc.indexOf('## Fix rounds'));
});

test('every function the Checkpoints section names is exported by checkpoint.mjs or checkpoint-capture.mjs', () => {
  const names = [...section.matchAll(/`(\w+)`/g)].map((m) => m[1])
    .filter((n) => /^[a-z]+[A-Z]\w*$|^(scanSecrets|refusePath)$/.test(n));
  assert.ok(names.length >= 8, `found ${names.join(',')}`);
  for (const n of names) {
    assert.ok(typeof checkpoint[n] === 'function' || typeof capture[n] === 'function', `${n} is not an exported function`);
  }
});

test('the docs describe what is built: the resume outcomes, the fresh-start fallback and the run.json fields', () => {
  assert.doesNotMatch(section, /Not built yet/);
  assert.doesNotMatch(section, /Nothing consumes that decision yet/);
  assert.match(section, /\*\*Resume\.\*\*/);
  assert.match(section, /Identical pin: resume/);
  assert.match(section, /restore-start only/);
  assert.match(section, /refuse\.\*\*/);
  assert.match(section, /starts fresh/);
  assert.match(section, /`resumed_from`/);
  assert.match(section, /`checkpoint_skipped`/);
  assert.match(section, /`resume_saved_commits`/);
  assert.match(section, /A resume never publishes/);
});

// The checkpoint modules that may import checkpoint.mjs directly: the pure rules, the agent-side capture, the
// trusted-side resolver and its GitHub adapter (checkpoint-gh.mjs, which posts and reads pointers). Everything else
// (the CLI included) reaches checkpoint.mjs through one of them.
const MAY_IMPORT_CHECKPOINT = ['checkpoint.mjs', 'checkpoint-capture.mjs', 'checkpoint-resolve.mjs', 'checkpoint-gh.mjs'];

test('only the checkpoint modules import checkpoint.mjs directly; the CLI reaches it through checkpoint-capture or checkpoint-resolve', () => {
  const dirs = ['../factory', '../factory/lib', '../plugins/skid-factory/hooks'];
  for (const d of dirs) {
    let files = [];
    try { files = readdirSync(new URL(d + '/', import.meta.url)); } catch { continue; }
    for (const f of files.filter((x) => x.endsWith('.mjs') && !MAY_IMPORT_CHECKPOINT.includes(x))) {
      const src = readFileSync(new URL(`${d}/${f}`, import.meta.url), 'utf8');
      assert.ok(!/['"]\.\/?(?:lib\/)?checkpoint\.mjs['"]/.test(src), `${d}/${f} imports checkpoint.mjs directly`);
    }
  }
  const cli = readFileSync(new URL('../factory/cli.mjs', import.meta.url), 'utf8');
  assert.match(cli, /from '\.\/lib\/checkpoint-capture\.mjs'/);
  assert.doesNotMatch(cli, /from '\.\/lib\/checkpoint\.mjs'/);
});

test('checkpoint-capture.mjs no longer re-exports checkpoint.mjs; the resolver imports it directly', () => {
  const capSrc = readFileSync(new URL('../factory/lib/checkpoint-capture.mjs', import.meta.url), 'utf8');
  assert.doesNotMatch(capSrc, /^export \{[^}]*\} from '\.\/checkpoint\.mjs'/m);
  const resSrc = readFileSync(new URL('../factory/lib/checkpoint-resolve.mjs', import.meta.url), 'utf8');
  assert.match(resSrc, /from '\.\/checkpoint\.mjs'/);
});
