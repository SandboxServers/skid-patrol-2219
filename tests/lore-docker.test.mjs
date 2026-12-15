import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const compose = readFileSync(new URL('../docker/lore/compose.yml', import.meta.url), 'utf8');
const toml = readFileSync(new URL('../docker/lore/local.toml', import.meta.url), 'utf8');
const docs = readFileSync(new URL('../docs/factory.md', import.meta.url), 'utf8');
const lines = compose.split('\n').filter((l) => !l.trim().startsWith('#'));

test('lore compose pins the server image to an exact version', () => {
  const m = compose.match(/^\s*image:\s*(\S+)$/m);
  assert.ok(m, 'image line present');
  assert.match(m[1], /loreserver:\d+\.\d+\.\d+$/);
  assert.doesNotMatch(m[1], /latest/);
});

test('lore compose binds every published port to loopback only', () => {
  const ports = lines.map((l) => l.match(/^\s*-\s*"([^"]+:\d+\/(?:tcp|udp))"/)?.[1]).filter(Boolean);
  assert.ok(ports.length >= 3, 'ports are published');
  for (const p of ports) assert.ok(p.startsWith('127.0.0.1:'), `${p} must bind to loopback`);
});

test('lore compose keeps data on the named volume and config read-only', () => {
  assert.match(compose, /lore-data:\/data/);
  assert.match(compose, /name:\s*skid-lore-data/);
  assert.match(compose, /\.\/local\.toml:\/etc\/lore\/config\/local\.toml:ro/);
});

test('lore docs match the compose pin and repository URL', () => {
  const image = compose.match(/loreserver:(\d+\.\d+\.\d+)/)[1];
  assert.ok(docs.includes(`loreserver:${image}`), 'docs cite the pinned server version');
  assert.ok(docs.includes('lore://127.0.0.1:41337/skid-patrol'));
  assert.ok(docs.includes('skid-lore-data'));
});

test('lore local.toml only relaxes identity for the single-user server', () => {
  assert.match(toml, /^\[server\]/m);
  assert.match(toml, /^trust_unsigned_identity\s*=\s*true/m);
});
