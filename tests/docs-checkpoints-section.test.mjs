import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import * as checkpoint from '../factory/lib/checkpoint.mjs';

const doc = readFileSync(new URL('../docs/factory.md', import.meta.url), 'utf8');
const start = doc.indexOf('## Checkpoints (library only)');
const section = start < 0 ? '' : doc.slice(start, doc.indexOf('\n## ', start + 5));

test('factory.md has a Checkpoints section before Fix rounds', () => {
  assert.ok(start >= 0);
  assert.ok(start < doc.indexOf('## Fix rounds'));
});

test('every function the Checkpoints section names is exported by checkpoint.mjs', () => {
  const names = [...section.matchAll(/`(\w+)`/g)].map((m) => m[1])
    .filter((n) => /^[a-z]+[A-Z]\w*$|^(scanSecrets|refusePath)$/.test(n));
  assert.ok(names.length >= 8, `found ${names.join(',')}`);
  for (const n of names) {
    assert.equal(typeof checkpoint[n], 'function', `${n} is not an exported function`);
  }
});

test('"library only" claim holds: no factory source imports checkpoint.mjs', () => {
  const dirs = ['../factory', '../factory/lib', '../plugins/skid-factory/hooks'];
  for (const d of dirs) {
    let files = [];
    try { files = readdirSync(new URL(d + '/', import.meta.url)); } catch { continue; }
    for (const f of files.filter((x) => x.endsWith('.mjs') && x !== 'checkpoint.mjs')) {
      const src = readFileSync(new URL(`${d}/${f}`, import.meta.url), 'utf8');
      assert.ok(!/checkpoint\.mjs/.test(src), `${d}/${f} imports checkpoint.mjs`);
    }
  }
});
