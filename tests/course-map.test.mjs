import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';

const COURSE = '/Game/Maps/L_Harborline_Course';
const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');

test('lore manifest: schema, unique Content paths, sha256 hex, includes the map', () => {
  const m = JSON.parse(read('lore-manifest.json'));
  assert.equal(m.schema, 1);
  assert.match(m.lore_revision, /^[0-9a-f]{64}$/, 'top-level lore_revision (the revision the CI workspace syncs to)');
  assert.ok(Array.isArray(m.assets) && m.assets.length > 0);
  const paths = m.assets.map((a) => a.path);
  assert.equal(new Set(paths).size, paths.length, 'duplicate asset paths');
  assert.ok(paths.includes('Content/Maps/L_Harborline_Course.umap'));
  for (const a of m.assets) {
    assert.match(a.path, /^Content\/.+\.(uasset|umap)$/);
    assert.ok(!a.path.includes('\\'), `forward slashes: ${a.path}`);
    assert.match(a.sha256, /^[0-9a-f]{64}$/, a.path);
    assert.ok('lore_revision' in a, `${a.path} has lore_revision`);
    assert.ok(a.lore_revision === null || (typeof a.lore_revision === 'string' && a.lore_revision), a.path);
  }
});

test('perf budget points at the course and leaves require_capture as on main', () => {
  const b = JSON.parse(read('factory/perf-budget.json'));
  assert.equal(b.reference_map, COURSE);
  let base;
  try {
    base = JSON.parse(execFileSync('git', ['show', 'HEAD~1:factory/perf-budget.json'], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }));
  } catch { return; } // no parent available (shallow clone)
  if (base.reference_map === COURSE) return; // already on main; nothing to compare
  assert.equal(b.require_capture, base.require_capture);
});

test('DefaultEngine.ini boots into the course and keeps the game mode', () => {
  const ini = read('Config/DefaultEngine.ini');
  const section = ini.split(/^\[/m).find((s) => s.startsWith('/Script/EngineSettings.GameMapsSettings]'));
  assert.ok(section, 'GameMapsSettings section');
  const want = `${COURSE}.L_Harborline_Course`;
  assert.match(section, new RegExp(`^GameDefaultMap=${want}\\s*$`, 'm'));
  assert.match(section, new RegExp(`^EditorStartupMap=${want}\\s*$`, 'm'));
  assert.match(section, /^GlobalDefaultGameMode=\/Script\/SkidPatrol\.SkidPatrolGameMode\s*$/m);
});
