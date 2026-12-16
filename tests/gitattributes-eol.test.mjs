import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readdirSync } from 'node:fs';

function attrs(path) {
  const out = execFileSync('git', ['check-attr', 'text', 'eol', '--', path], { encoding: 'utf8' });
  const r = {};
  for (const line of out.trim().split(/\r?\n/)) {
    const m = line.match(/: (\w+): (.+)$/);
    if (m) r[m[1]] = m[2];
  }
  return r;
}

test('every workflow file is checked out as LF text', () => {
  const files = readdirSync('.github/workflows').filter((f) => f.endsWith('.yml'));
  assert.ok(files.length > 0);
  for (const f of files) {
    assert.deepEqual(attrs(`.github/workflows/${f}`), { text: 'set', eol: 'lf' }, f);
  }
});

test('the docs watermark is checked out as LF text', () => {
  assert.deepEqual(attrs('docs/.docs-watermark'), { text: 'set', eol: 'lf' });
});

test('the LF rule does not leak onto unrelated files', () => {
  assert.notEqual(attrs('README.md').eol, 'lf');
});
