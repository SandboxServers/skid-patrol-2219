import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { SCHEMA, loadFolder, parseSummary, renderReport, summarise } from '../scripts/playtest/summarise.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const FIX = join(ROOT, 'tests', 'fixtures', 'playtest-summarise');
const ALICE = join(FIX, 'valid', 'alice');
const BOB = join(FIX, 'valid', 'bob');
const GOLDEN = join(FIX, 'expected-report.txt');
const CLI = join(ROOT, 'scripts', 'playtest', 'summarise.mjs');

const record = (over = {}) => JSON.stringify({
  schema: SCHEMA, mission: 'E1M01', outcome: 'lost', cause: 'time_out', route: 'main', retries: 0,
  time_seconds: 60, pre_skipped: false, post_skipped: false, scheme: 'classic', scheme_switches: 0, ...over,
});

test('the report table and mission lines match the golden', () => {
  assert.equal(renderReport([ALICE, BOB]), readFileSync(GOLDEN, 'utf8').replace(/\n$/, ''));
});

test('the CLI prints the golden report and exits 0 for valid folders', () => {
  const r = spawnSync(process.execPath, [CLI, ALICE, BOB], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stderr);
  assert.equal(r.stdout, readFileSync(GOLDEN, 'utf8'));
});

test('attempts are retries + 1, rows are in participant, mission, attempt order', () => {
  const { rows } = summarise([...loadFolder(ALICE), ...loadFolder(BOB)]);
  assert.deepEqual(rows.map((r) => `${r.participant}/${r.attempt}`), ['alice/1', 'alice/2', 'bob/1', 'bob/2', 'bob/3']);
});

test('first win is the attempt that won, for each participant', () => {
  const { missions } = summarise([...loadFolder(ALICE), ...loadFolder(BOB)]);
  const byName = Object.fromEntries(missions.map((m) => [m.participant, m]));
  assert.equal(byName.alice.firstWinAttempt, 2);
  assert.equal(byName.bob.firstWinAttempt, 3);
});

test('the second-attempt route change is reported as main to service for alice, same for bob', () => {
  const { missions } = summarise([...loadFolder(ALICE), ...loadFolder(BOB)]);
  const byName = Object.fromEntries(missions.map((m) => [m.participant, m]));
  assert.deepEqual(byName.alice.secondAttemptRoute, { result: 'changed', from: 'main', to: 'service' });
  assert.deepEqual(byName.bob.secondAttemptRoute, { result: 'same', from: 'main', to: 'main' });
});

test('a schema 2 summary parses to the fields the report uses', () => {
  const parsed = parseSummary(record({ scheme: 'modern', scheme_switches: 1, retries: 2, time_seconds: 47.25, post_skipped: true, outcome: 'won', cause: 'none' }), 'x.json');
  assert.equal(parsed.scheme, 'modern');
  assert.equal(parsed.schemeSwitches, 1);
  assert.equal(parsed.retries, 2);
  assert.equal(parsed.timeSeconds, 47.25);
  assert.equal(parsed.postSkipped, true);
});

test('schema 1 is rejected, and the error names the file and the schema', () => {
  assert.throws(() => parseSummary(record({ schema: 1 }), 'alice/run-S1-01.json'), /alice\/run-S1-01\.json: schema 1 is not supported; need schema 2/);
});

test('schema 3 is rejected, and the error names the file and the schema', () => {
  assert.throws(() => parseSummary(record({ schema: 3 }), 'alice/run-S1-01.json'), /alice\/run-S1-01\.json: schema 3 is not supported; need schema 2/);
});

test('a summary with no schema key is rejected, and the error names the file and the schema', () => {
  const text = record();
  const noSchema = JSON.stringify(Object.fromEntries(Object.entries(JSON.parse(text)).filter(([k]) => k !== 'schema')));
  assert.throws(() => parseSummary(noSchema, 'alice/run-S1-01.json'), /alice\/run-S1-01\.json: no schema; need schema 2/);
});

test('the rejected fixtures fail to load, each naming its file and the schema', () => {
  const cases = [
    ['schema-1', /run-S1-01\.json: schema 1 is not supported/],
    ['schema-3', /run-S1-01\.json: schema 3 is not supported/],
    ['no-schema', /run-S1-01\.json: no schema/],
  ];
  for (const [dir, pattern] of cases) {
    assert.throws(() => loadFolder(join(FIX, 'rejected', dir)), pattern, dir);
  }
});

test('the CLI exits 1 and reports the file when a folder holds a rejected summary', () => {
  const r = spawnSync(process.execPath, [CLI, join(FIX, 'rejected', 'schema-1')], { encoding: 'utf8' });
  assert.equal(r.status, 1, r.stdout + r.stderr);
  assert.match(r.stderr, /run-S1-01\.json: schema 1 is not supported/);
});

test('a missing key or a bad enum is rejected', () => {
  const missingKey = JSON.stringify(Object.fromEntries(Object.entries(JSON.parse(record())).filter(([k]) => k !== 'cause')));
  assert.throws(() => parseSummary(missingKey, 'a.json'), /missing key "cause"/);
  assert.throws(() => parseSummary(record({ route: 'hub' }), 'a.json'), /route "hub" is not one of/);
});
