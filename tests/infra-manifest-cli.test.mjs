// `cli.mjs infra --manifest` is the Resolve manifest step's check (#198).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, writeFileSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const cli = join(dirname(fileURLToPath(import.meta.url)), '..', 'factory', 'cli.mjs');
const REV = 'c'.repeat(64);

function run(content) {
  const dir = mkdtempSync(join(tmpdir(), 'manifest-cli-'));
  const file = join(dir, 'lore-manifest.json');
  if (content !== null) writeFileSync(file, content);
  const out = join(dir, 'out');
  const r = spawnSync(process.execPath, [cli, 'infra', '--manifest', file, '--out', out], { encoding: 'utf8' });
  return { r, infra: join(out, 'infra.json') };
}

test('infra --manifest: a current manifest exits 0 and writes no infra.json', () => {
  const { r, infra } = run(JSON.stringify({ lore_revision: REV, assets: [] }));
  assert.equal(r.status, 0, r.stderr);
  assert.match(r.stdout, /manifest ok/);
  assert.equal(existsSync(infra), false);
});

test('infra --manifest: a legacy manifest exits 2 as manifest_invalid', () => {
  const { r, infra } = run(JSON.stringify({ assets: [] }));
  assert.equal(r.status, 2);
  assert.match(r.stdout, /legacy shape/);
  assert.equal(JSON.parse(readFileSync(infra, 'utf8')).class, 'manifest_invalid');
});

test('infra --manifest: a missing file exits 2 as manifest_invalid', () => {
  const { r, infra } = run(null);
  assert.equal(r.status, 2);
  assert.equal(JSON.parse(readFileSync(infra, 'utf8')).class, 'manifest_invalid');
});
