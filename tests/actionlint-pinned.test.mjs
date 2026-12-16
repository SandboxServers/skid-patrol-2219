import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const wf = readFileSync(new URL('../.github/workflows/factory-ci.yml', import.meta.url), 'utf8');
const lint = wf.slice(wf.indexOf('- name: Lint workflows'));
const step = lint.split(/\n\s+- name: /)[0];

test('actionlint step does not use Docker Hub', () => {
  assert.ok(step.includes('Lint workflows'));
  assert.doesNotMatch(step, /docker\s+run/);
  assert.doesNotMatch(step, /rhysd\/actionlint:/);
});

test('actionlint is downloaded from a pinned release and verified by sha256', () => {
  const url = step.match(/releases\/download\/v(\d+\.\d+\.\d+)\/actionlint_(\d+\.\d+\.\d+)_linux_amd64\.tar\.gz/);
  assert.ok(url, 'release tarball URL');
  assert.equal(url[1], url[2], 'tag and asset version agree');
  const sum = step.match(/echo "([0-9a-f]{64})  actionlint\.tgz" \| sha256sum -c -/);
  assert.ok(sum, 'sha256 check of the downloaded file');
  // verification must happen before extraction and execution
  assert.ok(step.indexOf('sha256sum -c') < step.indexOf('tar -xzf'));
  assert.ok(step.indexOf('tar -xzf') < step.indexOf('./actionlint -color'));
});

test('download file name matches the checksummed name', () => {
  assert.match(step, /-o actionlint\.tgz/);
  assert.match(step, /tar -xzf actionlint\.tgz actionlint/);
});
