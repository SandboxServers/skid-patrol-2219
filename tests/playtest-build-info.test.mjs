import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { scanText, loadAllowlist } from '../plugins/skid-factory/skills/originality-check/check.mjs';
import { loadDenylist } from '../plugins/skid-factory/skills/write-scene/scene.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SCRIPT = join(ROOT, 'scripts', 'unreal', 'write-build-info.ps1');
const FIXTURES = join(ROOT, 'tests', 'fixtures', 'playtest-build');
const GOLDEN = join(FIXTURES, 'BUILD.txt');
const LORE_FIXTURE = join(FIXTURES, 'lore-manifest.json');
const SHA = '0123456789abcdef0123456789abcdef01234567';
const CREDIT = 'Inspired by TD2192 by P-Squared Productions.';
const FIREWALL = 'Windows Firewall asks to allow the packaged exe on first launch. Allow it on the playtest machine, or the first launch looks hung behind the dialog.';
const QUESTION = JSON.parse(readFileSync(join(ROOT, 'factory', 'milestone.json'), 'utf8')).playtest_question;

// The writer is PowerShell. Without pwsh these tests skip with a reason; they never pass without running it.
const HAS_PWSH = spawnSync('pwsh', ['-NoProfile', '-Command', 'exit 0'], { encoding: 'utf8' }).status === 0;
const SKIP = HAS_PWSH ? false : 'pwsh is not on PATH';

// Each override replaces its default, so a value is never passed twice.
function runWriter(outDir, overrides = {}) {
  const args = { GitSha: SHA, LoreManifestPath: LORE_FIXTURE, EngineVersion: '5.9', ...overrides };
  const flat = Object.entries(args).flatMap(([k, v]) => [`-${k}`, v]);
  return spawnSync('pwsh', ['-NoProfile', '-File', SCRIPT, '-OutDir', outDir, ...flat], { encoding: 'utf8' });
}

/** Writes a build into a fresh folder and returns the BUILD.txt text. */
function buildText() {
  const out = mkdtempSync(join(tmpdir(), 'build-info-'));
  try {
    const r = runWriter(out);
    assert.equal(r.status, 0, r.stderr);
    return readFileSync(join(out, 'BUILD.txt'), 'utf8');
  } finally {
    rmSync(out, { recursive: true, force: true });
  }
}

test('golden: BUILD.txt matches the fixture byte for byte', { skip: SKIP }, () => {
  assert.equal(buildText(), readFileSync(GOLDEN, 'utf8'));
});

test('every BUILD.txt line is under 80 columns', { skip: SKIP }, () => {
  for (const line of buildText().split('\n')) {
    assert.ok(line.length < 80, `line is ${line.length} columns: ${line}`);
  }
});

test('the playtest question is exact: its wrapped lines join back to milestone.json', { skip: SKIP }, () => {
  const lines = buildText().split('\n');
  const start = lines.indexOf('Playtest question') + 1;
  assert.ok(start > 0, 'a "Playtest question" heading');
  const body = [];
  for (let i = start; i < lines.length && lines[i].trim() !== ''; i++) body.push(lines[i].trim());
  assert.equal(body.join(' '), QUESTION);
});

test('the credit is one exact line, and it is the reviewed allowlist entry', { skip: SKIP }, () => {
  const lines = buildText().split('\n').map((l) => l.trim());
  assert.ok(lines.includes(CREDIT), 'the credit line is present');
  assert.deepEqual(loadAllowlist(), [CREDIT]);
});

test('the firewall note is present, wrapped lines joined', { skip: SKIP }, () => {
  const joined = buildText().split('\n').map((l) => l.trim()).filter(Boolean).join(' ');
  assert.ok(joined.includes(FIREWALL), 'the firewall paragraph');
});

test('playtest-stamp.json carries the same build facts', { skip: SKIP }, () => {
  const out = mkdtempSync(join(tmpdir(), 'build-info-'));
  try {
    assert.equal(runWriter(out).status, 0);
    const stamp = JSON.parse(readFileSync(join(out, 'SkidPatrol', 'playtest-stamp.json'), 'utf8'));
    const loreHash = createHash('sha256').update(readFileSync(LORE_FIXTURE)).digest('hex');
    assert.equal(stamp.git_sha, SHA);
    assert.equal(stamp.lore_manifest_sha256, loreHash);
    assert.equal(stamp.engine_version, '5.9');
    assert.equal(stamp.tuning_preset, 'm1-default');
    assert.equal(stamp.playtest_question, QUESTION);
    assert.equal(stamp.inspiration_credit, CREDIT);
    assert.equal(stamp.controls.length, 18, 'nine classic and nine modern control lines');
  } finally {
    rmSync(out, { recursive: true, force: true });
  }
});

const MISSING = [
  ['an empty git SHA', () => ({ GitSha: '' })],
  ['an empty tuning preset', () => ({ TuningPreset: '' })],
  ['an empty playtest question', () => ({ PlaytestQuestion: '' })],
  ['a milestone file that does not exist', (out) => ({ MilestonePath: join(out, 'no-such-milestone.json') })],
  ['a lore manifest that does not exist', (out) => ({ LoreManifestPath: join(out, 'no-such-manifest.json') })],
];
for (const [label, overrides] of MISSING) {
  test(`a missing source value exits non-zero and writes nothing: ${label}`, { skip: SKIP }, () => {
    const out = mkdtempSync(join(tmpdir(), 'build-info-'));
    try {
      const r = runWriter(out, overrides(out));
      assert.notEqual(r.status, 0, 'exit code');
      assert.match(r.stderr, /missing source value/, 'the script names the missing value');
      assert.equal(existsSync(join(out, 'BUILD.txt')), false, 'no BUILD.txt');
      assert.equal(existsSync(join(out, 'SkidPatrol', 'playtest-stamp.json')), false, 'no stamp');
    } finally {
      rmSync(out, { recursive: true, force: true });
    }
  });
}

test('the default tuning preset is used only when the parameter is not given', { skip: SKIP }, () => {
  assert.match(buildText(), /^  Tuning preset: {4}m1-default$/m);
});

test('originality: the BUILD.txt fixture passes the scan with the credit allowlisted', () => {
  const terms = loadDenylist();
  const text = readFileSync(GOLDEN, 'utf8');
  assert.deepEqual(scanText(text, terms, loadAllowlist()), []);
  // Without the allowlist the same credit is a hit: the exemption is what lets it pass.
  assert.ok(scanText(text, terms).length > 0);
});

test('originality: the credit exemption is exact, and the terms stay flagged elsewhere', () => {
  const terms = loadDenylist();
  const allow = loadAllowlist();
  assert.deepEqual(scanText(CREDIT, terms, allow), []);
  assert.deepEqual(scanText(`  ${CREDIT}  `, terms, allow), [], 'trimmed whole line is still exact');
  assert.ok(scanText(`Credit: ${CREDIT}`, terms, allow).length > 0, 'a prefix is not the credit');
  assert.ok(scanText(`${CREDIT} Also Velasquez.`, terms, allow).some((h) => h.term === 'Velasquez'), 'other terms on the credit line still count');
});

test('originality: npm run originality scans the BUILD.txt fixture and passes', () => {
  const r = spawnSync(process.execPath, [join(ROOT, 'plugins', 'skid-factory', 'skills', 'originality-check', 'check.mjs'), 'tests/fixtures/playtest-build/BUILD.txt'], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stdout + r.stderr);
  assert.match(r.stdout, /No denylist hits in 1 file/);
});
