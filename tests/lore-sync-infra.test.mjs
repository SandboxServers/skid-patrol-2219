// The Lore sync failure line and the manifest shape, as the factory classifies them (#198). Pure: no pwsh, no Lore.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { classifyText, describeClass, infraTelemetry, renderInfraComment, syncDetail } from '../factory/lib/infra.mjs';
import { isLegacyManifest, manifestProblem } from '../factory/lib/manifest-schema.mjs';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const WANTED = 'b'.repeat(64);
const FOUND = 'a'.repeat(64);
const syncLine = `lore sync failed: wanted ${WANTED} found ${FOUND}. lore sync to revision ${WANTED} failed (exit 3)`;

test('the sync failure line is classified as lore_sync_failed, with the wanted and found revisions in the detail', () => {
  const cls = classifyText(`Starting\n${syncLine}\n`);
  assert.equal(cls.class, 'lore_sync_failed');
  assert.equal(cls.check, 'lore_sync');
  assert.deepEqual(cls.detail, { wanted: WANTED, found: FOUND });
});

test('syncDetail keeps only 64-hex revisions, and reports unknown for anything else', () => {
  assert.deepEqual(syncDetail(syncLine), { wanted: WANTED, found: FOUND });
  assert.deepEqual(syncDetail(`lore sync failed: wanted ${WANTED} found unknown. x`), { wanted: WANTED, found: 'unknown' });
  assert.deepEqual(syncDetail('lore sync failed: wanted rm found x.'), { wanted: 'unknown', found: 'unknown' }, 'a non-revision token is unknown');
  assert.equal(syncDetail('lore sync failed: wanted rm -rf found x.'), null, 'a line with spaces in the revisions is not a sync line, so no log text reaches the detail');
  assert.equal(syncDetail('no sync line here'), null);
});

test('the detail reaches the infra telemetry and the comment, and no other class carries one', () => {
  const cls = classifyText(syncLine);
  const telemetry = infraTelemetry(cls, { runner: 'win-1', slot: 'a' });
  assert.equal(telemetry.outcome, 'infrastructure_failed');
  assert.equal(telemetry.infra.class, 'lore_sync_failed');
  assert.deepEqual(telemetry.infra.detail, { wanted: WANTED, found: FOUND });
  const comment = renderInfraComment({ agent: 'content-builder', cls });
  assert.match(comment, new RegExp(`wanted revision ${WANTED} and found ${FOUND}`));
  assert.equal(describeClass('tooling_missing').detail, undefined, 'a class without a sync detail has none');
});

test('a sync failure with no revisions still classifies, with unknown revisions', () => {
  const cls = describeClass('lore_sync_failed', { check: 'lore_sync', detail: { wanted: 'x', found: 'y' } });
  assert.deepEqual(cls.detail, { wanted: 'unknown', found: 'unknown' });
});

test('the sync script prints the wanted and found line on both of its failures (#198)', () => {
  const ps = readFileSync(join(root, 'scripts/lore/sync-content.ps1'), 'utf8');
  assert.match(ps, /lore sync failed: wanted \$target found unknown\./, 'a status failure names the wanted revision');
  assert.match(ps, /lore sync failed: wanted \$target found \$before\./, 'a sync failure names the wanted and found revisions');
});

test('manifest shape: a current manifest is accepted', () => {
  const m = { schema: 1, lore_revision: WANTED, assets: [{ path: 'Content/a.uasset', sha256: FOUND, lore_revision: WANTED }] };
  assert.equal(manifestProblem(JSON.stringify(m)), null);
  assert.equal(isLegacyManifest(m), false);
  assert.equal(manifestProblem(JSON.stringify({ ...m, assets: [] })), null, 'an empty asset list is valid');
});

test('manifest shape: the legacy shape (no top-level lore_revision) is refused as legacy', () => {
  const legacy = { schema: 1, assets: [{ path: 'Content/a.uasset', sha256: FOUND }] };
  assert.equal(isLegacyManifest(legacy), true);
  assert.match(manifestProblem(JSON.stringify(legacy)), /legacy shape/);
});

test('manifest shape: each problem is named once, in order', () => {
  assert.match(manifestProblem(''), /missing or empty/);
  assert.match(manifestProblem('{not json'), /not valid JSON/);
  assert.match(manifestProblem('[]'), /not a JSON object/);
  assert.match(manifestProblem('null'), /not a JSON object/);
  assert.match(manifestProblem(JSON.stringify({ lore_revision: 'abc', assets: [] })), /64-character hex revision/);
  assert.match(manifestProblem(JSON.stringify({ lore_revision: WANTED, assets: {} })), /assets is not an array/);
  assert.match(manifestProblem(JSON.stringify({ lore_revision: WANTED, assets: [{ sha256: FOUND }] })), /assets\[0\] has no path/);
  assert.match(manifestProblem(JSON.stringify({ lore_revision: WANTED, assets: [{ path: 'a', sha256: 'zz' }] })), /assets\[0\] sha256 is not a 64-character hex digest/);
});
