import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');

test('M1-perf doc agrees with the capture hook switch', () => {
  const ps = read('scripts/unreal/capture.ps1');
  const m = ps.match(/^\$HookBuilt\s*=\s*\$(true|false)/m);
  assert.ok(m, '$HookBuilt assignment found');
  const doc = read('docs/milestones/M1-perf.md');
  assert.match(doc, new RegExp(`\\$HookBuilt\` is ${m[1]}`));
  assert.doesNotMatch(doc, /built \(#85\) but switched off/);
});

test('factory.md actionlint note matches the CI workflow', () => {
  const doc = read('docs/factory.md');
  assert.match(doc, /actionlint`; CI installs it from a pinned release binary/);
  const ci = read('.github/workflows/factory-ci.yml');
  assert.match(ci, /actionlint_[\d.]+_linux_amd64\.tar\.gz/);
  assert.match(ci, /sha256sum -c/);
});

test('docs watermark is a full 40-hex sha', () => {
  assert.match(read('docs/.docs-watermark').trim(), /^[0-9a-f]{40}$/);
});
