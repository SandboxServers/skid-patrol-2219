import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runArgs } from '../factory/cli.mjs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
const runLines = wf.split('\n').filter((l) => /run:\s+node factory\/cli\.mjs run\b/.test(l));

test('factory.yml has a hosted and a Windows agent run step', () => {
  assert.equal(runLines.length, 2);
});

test('every agent run step in factory.yml passes --max-turns 150', () => {
  for (const l of runLines) assert.match(l, /--max-turns 150\b/, l);
});

test('runArgs forwards an explicit max-turns, overriding the 60 default', () => {
  const val = (a) => { const i = a.indexOf('--max-turns'); return a[i + 1]; };
  const w = {};
  assert.equal(val(runArgs('triage', w, { 'max-turns': '150' }, '{}')), '150');
  assert.equal(val(runArgs('triage', w, {}, '{}')), '60');
});
