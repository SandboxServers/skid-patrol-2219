// #202: triage and spec-writer set area:factory when every path their result names is harness-only.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { planEffects, briefPaths, areaLabelsFor } from '../factory/lib/effects.mjs';
import { harnessBrief } from '../factory/lib/routes.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const ctx = { hop: 1, subject: { type: 'issue', number: 202 } };

const triage = (summary, extra = {}) => ({ kind: 'chore', labels: [], duplicate_of: null, needs_spec: true, summary, ...extra });
const spec = (brief_markdown, extra = {}) => ({ kind: 'chore', brief_markdown, open_questions: [], ...extra });

/** Every label the effects add to the issue, flattened. */
const addedLabels = (fx) => fx.filter((e) => e.op === 'addLabels').flatMap((e) => e.labels);

test('a spec-writer brief naming only harness paths plans area:factory', () => {
  const fx = planEffects('spec-writer', spec('Edit `factory/lib/routes.mjs` and `tests/factory.test.mjs`. Update docs/factory.md.'), ctx);
  const add = fx.find((e) => e.op === 'addLabels' && e.labels.includes('area:factory'));
  assert.ok(add, 'an addLabels effect carries area:factory');
  assert.equal(add.issue, 202);
  assert.ok(addedLabels(fx).includes('kind:chore'), 'the kind label is still added');
});

test('a triage summary naming only harness paths plans area:factory', () => {
  const fx = planEffects('triage', triage('The fix is in plugins/skid-factory/agents/triage.md and tests/area-factory.test.mjs.'), ctx);
  assert.ok(addedLabels(fx).includes('area:factory'));
});

test('a brief that also names Source/ or Content/ paths gets no area:factory', () => {
  const sourceBrief = spec('Change `factory/lib/effects.mjs` and `Source/SkidPatrolSkid/Foo.cpp`.');
  const contentBrief = spec('Change `factory/lib/effects.mjs` and `Content/Maps/Port.umap`.');
  assert.equal(addedLabels(planEffects('spec-writer', sourceBrief, ctx)).includes('area:factory'), false);
  assert.equal(addedLabels(planEffects('spec-writer', contentBrief, ctx)).includes('area:factory'), false);
  assert.equal(addedLabels(planEffects('triage', triage('Touches Source/SkidPatrolWeapons and factory/cli.mjs.'), ctx)).includes('area:factory'), false);
});

test('a brief that names a game module or a bare Source word gets no area:factory', () => {
  assert.deepEqual(areaLabelsFor('Fix the SkidPatrolSkid hull, see factory/cli.mjs.'), []);
  assert.deepEqual(areaLabelsFor('Look at Source, then tests/factory.test.mjs.'), []);
  assert.deepEqual(areaLabelsFor('See https://github.com/SandboxServers/skid-patrol-2219/blob/main/Source/X.cpp and tests/a.mjs.'), []);
});

test('Unreal scripts, lore-manifest.json and project files are not harness-only', () => {
  assert.deepEqual(areaLabelsFor('Run scripts/unreal/build.ps1 after factory/cli.mjs.'), []);
  assert.deepEqual(areaLabelsFor('Change scripts/unreal and factory/cli.mjs.'), [], 'a bare scripts/unreal has no trailing slash');
  assert.deepEqual(areaLabelsFor('Update lore-manifest.json and tests/a.mjs.'), []);
  assert.deepEqual(areaLabelsFor('Edit Skid.uproject and tests/a.mjs.'), []);
});

test('a brief naming no path gets no area:factory', () => {
  assert.deepEqual(areaLabelsFor('No paths are named here.'), []);
  assert.equal(addedLabels(planEffects('spec-writer', spec('Just prose.'), ctx)).includes('area:factory'), false);
  assert.equal(addedLabels(planEffects('triage', triage('Just prose.'), ctx)).includes('area:factory'), false);
});

test('a duplicate triage plans no area label', () => {
  const fx = planEffects('triage', triage('Duplicate of the factory fix.', { duplicate_of: 7 }), ctx);
  assert.equal(addedLabels(fx).includes('area:factory'), false);
});

test('harnessBrief needs at least one path and every path harness-only', () => {
  assert.equal(harnessBrief([]), false);
  assert.equal(harnessBrief(['factory/a.mjs', 'tests/b.mjs', 'CLAUDE.md']), true);
  assert.equal(harnessBrief(['factory/a.mjs', 'Source/SkidPatrol/X.cpp']), false);
  assert.equal(harnessBrief(['factory/a.mjs', 'Content/Maps/Port.umap']), false);
  assert.equal(harnessBrief(['scripts/unreal/build.ps1']), false);
  assert.equal(harnessBrief(['scripts/unreal']), false);
  assert.equal(harnessBrief(['lore-manifest.json']), false);
});

test('briefPaths returns normalised repo paths and game words', () => {
  assert.deepEqual(briefPaths('Edit ./factory/cli.mjs, docs/factory.md#x and tests/*.mjs.'), ['docs/factory.md', 'factory/cli.mjs', 'tests/*.mjs']);
  assert.deepEqual(briefPaths('Touch Source/SkidPatrolSkid/A.cpp and Skid.uproject.'), ['Skid.uproject', 'Source', 'Source/SkidPatrolSkid/A.cpp', 'SkidPatrolSkid'].sort());
  assert.deepEqual(briefPaths(''), []);
  assert.deepEqual(briefPaths(undefined), []);
});

test('triage and spec-writer prompts tell the agent to set area:factory for harness-only work', () => {
  for (const file of ['plugins/skid-factory/agents/triage.md', 'plugins/skid-factory/agents/spec-writer.md']) {
    const text = readFileSync(resolve(ROOT, file), 'utf8');
    assert.match(text, /area:factory/, `${file} names the label`);
    assert.match(text, /harness-only/, `${file} says when to set it`);
    assert.match(text, /Source\//, `${file} says what rules it out`);
  }
});
