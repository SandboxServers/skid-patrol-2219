import { test } from 'node:test';
import assert from 'node:assert/strict';
import { editVerdict, commandVerdict } from '../plugins/skid-factory/scripts/lib/guards.mjs';
import { moduleOf, areasFor, isEditingAgent, testPrefixFor } from '../plugins/skid-factory/scripts/lib/areas.mjs';
import { parseCsv, toCsv, deniedTerms, validateAll, sceneRecords, loadAll, loadDenylist, TABLES } from '../plugins/skid-factory/skills/write-scene/scene.mjs';
import { scanText } from '../plugins/skid-factory/skills/originality-check/check.mjs';

test('edit guard blocks binary assets and story data only', () => {
  assert.match(editVerdict('Content/Maps/L_Harbor.umap'), /binary/);
  assert.match(editVerdict('Content/Blueprints/BP_Skid.uasset'), /binary/);
  assert.match(editVerdict('Content/Data/Story/Dialogue.csv'), /write-scene/);
  assert.equal(editVerdict('Source/SkidPatrolSkid/Private/SkidMovement.cpp'), null);
  assert.equal(editVerdict('docs/story/bible.md'), null);
});

test('command guard: writes blocked, reads and git and scene.mjs allowed', () => {
  assert.ok(commandVerdict('echo x >> Content/Data/Story/Dialogue.csv'));
  assert.ok(commandVerdict("sed -i 's/a/b/' Content/Data/Story/Missions.csv"));
  assert.ok(commandVerdict('Set-Content Content\\Data\\Story\\Characters.csv "x"'));
  assert.ok(commandVerdict('cp a.uasset Content/b.uasset'));
  assert.equal(commandVerdict('cat Content/Data/Story/Dialogue.csv'), null);
  assert.equal(commandVerdict('git add Content/Data/Story/Dialogue.csv'), null);
  assert.equal(commandVerdict('node plugins/skid-factory/skills/write-scene/scene.mjs write --scene E1M01_pre --file rows.json'), null);
  assert.ok(commandVerdict('node plugins/skid-factory/skills/write-scene/scene.mjs show > Content/Data/Story/Dialogue.csv'));
  assert.ok(commandVerdict('git status && rm Content/Data/Story/Dialogue.csv'));
});

test('areas map changed files to suites', () => {
  assert.equal(moduleOf('Source/SkidPatrolAI/Private/Drone.cpp'), 'SkidPatrolAI');
  assert.equal(moduleOf('docs/x.md'), null);
  assert.deepEqual(areasFor(['Source/SkidPatrolSkid/a.cpp', 'Source/SkidPatrolAI/b.h', 'factory/cli.mjs', 'Content/Data/Story/Dialogue.csv']),
    { harness: true, story: true, modules: ['SkidPatrolAI', 'SkidPatrolSkid'] });
  assert.ok(isEditingAgent('skid-factory:cpp-implementer'));
  assert.ok(!isEditingAgent('skid-factory:code-reviewer'));
  assert.ok(isEditingAgent(undefined));
});

test('CSV round-trips quotes, commas and newlines', () => {
  const header = ['Name', 'Line'];
  const records = [{ Name: 'a', Line: 'She said, "go."' }, { Name: 'b', Line: 'two\nlines' }];
  assert.deepEqual(parseCsv(toCsv(header, records)), [header, ['a', 'She said, "go."'], ['b', 'two\nlines']]);
});

test('denylist matches whole words, case-insensitively', () => {
  const terms = loadDenylist();
  assert.ok(terms.length > 5);
  assert.deepEqual(deniedTerms('the vultures circle', ['Vultures']), ['Vultures']);
  assert.deepEqual(deniedTerms('vulturesque', ['Vultures']), []);
  assert.equal(scanText('fine\nTraffic Department memo', terms)[0].line, 2);
});

test('committed story data validates', () => {
  assert.deepEqual(validateAll(loadAll(), loadDenylist()), []);
});

const fixture = () => {
  const t = (name, records) => ({ header: TABLES[name], records });
  return {
    Factions: t('Factions', [{ Name: 'Transit', DisplayName: 'HTA', Color: '#fff', Description: 'd' }]),
    Characters: t('Characters', [{ Name: 'Rhea', DisplayName: 'Rhea', Faction: 'Transit', Role: 'lead', Portrait: '', Bio: 'b' }]),
    Missions: t('Missions', []),
    Dialogue: t('Dialogue', sceneRecords('E1M01_pre', [{ speaker: 'Rhea', line: 'Rain again.', mood: 'flat' }])),
  };
};

test('validation catches story errors', () => {
  const terms = loadDenylist();
  assert.deepEqual(validateAll(fixture(), terms), []);
  const bad = fixture();
  bad.Dialogue.records.push(...sceneRecords('E1M02_post', [{ speaker: 'Nobody', line: 'x'.repeat(300) }]));
  bad.Characters.records[0].Bio = 'Grew up in Vulthaven.';
  bad.Missions.records.push({ Name: 'E1M01', Episode: '1', Index: '1', Type: 'Racing', Title: 't', District: 'd', Objective: 'o', Twist: '', PreScene: 'E1M01_pre', PostScene: 'E1M01_post' });
  const errs = validateAll(bad, terms).join('\n');
  for (const re of [/unknown speaker Nobody/, /longer than/, /off-limits/, /Type must be/, /twist/, /E1M01_post has no dialogue/]) assert.match(errs, re);
});

test('scene ids are checked', () => {
  assert.throws(() => sceneRecords('E4M01_pre', [{ speaker: 'Rhea', line: 'x' }]));
  assert.throws(() => sceneRecords('E1M01_pre', []));
  assert.equal(sceneRecords('HUB_Hangar', [{ speaker: 'Rhea', line: ' hi ', mature: true }])[0].Mature, 'True');
});

test('test prefixes match the automation test naming', () => {
  assert.equal(testPrefixFor('SkidPatrolCore'), 'SkidPatrol.Core');
  assert.equal(testPrefixFor('SkidPatrolAI'), 'SkidPatrol.AI');
  assert.equal(testPrefixFor('SkidPatrol'), 'SkidPatrol.Game');
});

test('every factory agent may return structured output', async () => {
  // An agent's `tools:` allowlist hides StructuredOutput unless it is listed, and
  // `--json-schema` then silently falls back to prose.
  const { readdirSync, readFileSync } = await import('node:fs');
  const dir = new URL('../plugins/skid-factory/agents/', import.meta.url);
  for (const f of readdirSync(dir).filter((n) => n.endsWith('.md'))) {
    const tools = readFileSync(new URL(f, dir), 'utf8').match(/^tools:(.*)$/m)?.[1];
    if (tools) assert.match(tools, /\bStructuredOutput\b/, `${f} lacks StructuredOutput`);
  }
});

// ---------- /new-mission flow, run against a temp copy of the tables (never the real CSVs) ----------
import { spawnSync } from 'node:child_process';
import { mkdtempSync as mkTemp, copyFileSync, writeFileSync as writeFile, readFileSync as readFile } from 'node:fs';
import { tmpdir as osTmp } from 'node:os';
import { join as pjoin, resolve as presolve, dirname as pdirname } from 'node:path';
import { fileURLToPath as toPath } from 'node:url';
import { MISSION_RE } from '../plugins/skid-factory/skills/write-scene/scene.mjs';

const HROOT = presolve(pdirname(toPath(import.meta.url)), '..');
const SCENE_CLI = pjoin(HROOT, 'plugins/skid-factory/skills/write-scene/scene.mjs');
function storyCopy() {
  const dir = mkTemp(pjoin(osTmp(), 'skid-story-'));
  for (const t of ['Factions', 'Characters']) copyFileSync(pjoin(HROOT, 'Content', 'Data', 'Story', `${t}.csv`), pjoin(dir, `${t}.csv`));
  const scene = (...args) => {
    const r = spawnSync(process.execPath, [SCENE_CLI, ...args], { env: { ...process.env, SKID_STORY_DIR: dir }, encoding: 'utf8', cwd: dir });
    return { code: r.status, out: r.stdout + r.stderr };
  };
  const json = (name, value) => { const p = pjoin(dir, name); writeFile(p, JSON.stringify(value)); return p; };
  return { dir, scene, json };
}
const mission = (over = {}) => ({ Name: 'E1M04', Episode: '1', Index: '4', Type: 'ConvoyEscort', Title: 'Low Tide', District: 'Harborline', Objective: 'Bring the barge in.', Twist: 'The barge is the bait.', PreScene: 'E1M04_pre', PostScene: 'E1M04_post', ...over });
const lines = [{ speaker: 'Cantor', line: 'The tide is singing tonight.' }, { speaker: 'CrewChief', line: 'Then keep your head down.' }];

test('new-mission: scenes first, then the mission; a rerun replaces, never duplicates', () => {
  const { dir, scene, json } = storyCopy();
  // a mission before its scenes is refused
  const early = scene('upsert', '--table', 'Missions', '--file', json('m.json', mission()));
  assert.equal(early.code, 1);
  assert.match(early.out, /E1M04_pre has no dialogue yet/);
  for (const s of ['E1M04_pre', 'E1M04_post']) assert.equal(scene('write', '--scene', s, '--file', json('l.json', lines)).code, 0);
  assert.equal(scene('upsert', '--table', 'Missions', '--file', json('m.json', mission())).code, 0);
  // rerun both steps: same rows, nothing duplicated
  assert.equal(scene('write', '--scene', 'E1M04_pre', '--file', json('l.json', lines)).code, 0);
  assert.equal(scene('upsert', '--table', 'Missions', '--file', json('m.json', mission({ Title: 'Low Tide II' }))).code, 0);
  const tables = loadAll(dir);
  assert.deepEqual(tables.Missions.records.map((m) => m.Title), ['Low Tide II']);
  assert.equal(tables.Dialogue.records.filter((d) => d.Scene === 'E1M04_pre').length, 2);
  const ok = scene('validate');
  assert.equal(ok.code, 0, ok.out);
  assert.match(ok.out, /1 missions, 2 scenes, 4 lines/);
});

test('new-mission: invalid ids, mismatched episode/index, empty objective and wrong scene names are refused', () => {
  const { scene, json } = storyCopy();
  for (const s of ['E1M04_pre', 'E1M04_post']) scene('write', '--scene', s, '--file', json('l.json', lines));
  for (const [over, why] of [
    [{ Name: 'E1M16', PreScene: 'E1M16_pre', PostScene: 'E1M16_post' }, /Name must be a mission id/],
    [{ Episode: '2' }, /Episode must be 1/],
    [{ Index: '04' }, /Index must be 4/],
    [{ Objective: ' ' }, /needs an Objective/],
    [{ PostScene: 'E1M05_post' }, /PostScene must be E1M04_post/],
    [{ Type: 'Racing' }, /Type must be one of/],
  ]) {
    const r = scene('upsert', '--table', 'Missions', '--file', json('m.json', mission(over)));
    assert.equal(r.code, 1, JSON.stringify(over));
    assert.match(r.out, why);
  }
  assert.equal(scene('write', '--scene', 'E1M00_pre', '--file', json('l.json', lines)).code, 1, 'E1M00 is not a mission');
  assert.ok(MISSION_RE.test('E3M15') && !MISSION_RE.test('E4M01') && !MISSION_RE.test('E1M1'));
});

test('a scene must still play with mature content off, and sequence numbers are unique', () => {
  const { scene, json } = storyCopy();
  const r = scene('write', '--scene', 'HUB_Bar', '--file', json('l.json', lines.map((l) => ({ ...l, mature: true }))));
  assert.equal(r.code, 1);
  assert.match(r.out, /no non-mature line/);
  const tables = { Factions: { header: TABLES.Factions, records: [] }, Characters: { header: TABLES.Characters, records: [] }, Missions: { header: TABLES.Missions, records: [] }, Dialogue: { header: TABLES.Dialogue, records: [
    { Name: 'HUB_A_001', Scene: 'HUB_A', Seq: '1', Speaker: 'x', Line: 'a', Mood: '', Mature: 'False' },
    { Name: 'HUB_A_002', Scene: 'HUB_A', Seq: '1', Speaker: 'x', Line: 'b', Mood: '', Mature: 'False' },
  ] } };
  assert.ok(validateAll(tables, []).some((e) => /more than one line with Seq 1/.test(e)));
});

test('AgentDocsMentionAmendments: every factory agent prompt says what to do with pinned amendments', async () => {
  // The agents that read the contract (the brief, plan and pinned amendments) or write the spec that gets pinned.
  const { readFileSync } = await import('node:fs');
  const dir = new URL('../plugins/skid-factory/agents/', import.meta.url);
  const reads = ['spec-writer', 'architect', 'code-reviewer', 'originality-reviewer', 'test-engineer', 'cpp-implementer', 'story-writer', 'content-builder', 'review-fixer', 'build-doctor'];
  for (const name of reads) {
    assert.match(readFileSync(new URL(`${name}.md`, dir), 'utf8'), /amendment/i, name);
  }
});
