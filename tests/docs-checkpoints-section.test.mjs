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

test('the docs say what is not built yet, so no one reads a resume into the capture', () => {
  assert.match(section, /Not built yet/);
  assert.match(section, /nothing reads a checkpoint/);
});

test('only the capture module imports checkpoint.mjs directly; the CLI reaches it through checkpoint-capture.mjs', () => {
  const dirs = ['../factory', '../factory/lib', '../plugins/skid-factory/hooks'];
  for (const d of dirs) {
    let files = [];
    try { files = readdirSync(new URL(d + '/', import.meta.url)); } catch { continue; }
    for (const f of files.filter((x) => x.endsWith('.mjs') && x !== 'checkpoint.mjs' && x !== 'checkpoint-capture.mjs')) {
      const src = readFileSync(new URL(`${d}/${f}`, import.meta.url), 'utf8');
      assert.ok(!/['"]\.\/?(?:lib\/)?checkpoint\.mjs['"]/.test(src), `${d}/${f} imports checkpoint.mjs directly`);
    }
  }
  const cli = readFileSync(new URL('../factory/cli.mjs', import.meta.url), 'utf8');
  assert.match(cli, /from '\.\/lib\/checkpoint-capture\.mjs'/);
});
