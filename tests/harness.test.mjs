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

test('Windows-lane agents run Unreal scripts through Bash: no PowerShell tool', async () => {
  // Under --permission-mode dontAsk no PowerShell(...) allow rule matches, so a PowerShell
  // tool call is always denied; the allowed path is Bash(pwsh -NoProfile -File scripts/unreal/*).
  const { readdirSync, readFileSync } = await import('node:fs');
  const { TOOLS } = await import('../factory/lib/prompts.mjs');
  const dir = new URL('../plugins/skid-factory/agents/', import.meta.url);
  for (const f of readdirSync(dir).filter((n) => n.endsWith('.md'))) {
    const tools = readFileSync(new URL(f, dir), 'utf8').match(/^tools:(.*)$/m)?.[1] ?? '';
    assert.doesNotMatch(tools, /\bPowerShell\b/, `${f} lists PowerShell`);
  }
  for (const [agent, list] of Object.entries(TOOLS)) assert.ok(!list.some((t) => /^PowerShell\b/.test(t)), `${agent} allows PowerShell`);
  assert.ok(TOOLS['perf-sentinel'].includes('Bash(pwsh -NoProfile -File scripts/unreal/*)'));
});
