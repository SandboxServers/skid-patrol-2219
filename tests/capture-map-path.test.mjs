import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, existsSync } from 'node:fs';

const cpp = readFileSync('Source/SkidPatrolCore/Private/Tests/SkidCaptureTests.cpp', 'utf8');
const mjs = readFileSync('tests/capture.test.mjs', 'utf8');
const cppPath = /TestMapPath\s*=\s*TEXT\("([^"]+)"\)/.exec(cpp)?.[1];
const mjsPath = /const REQ = \{[^}]*?map:\s*'([^']+)'/s.exec(mjs)?.[1];

test('capture tests use the real Harborline map game path', () => {
  assert.equal(cppPath, '/Game/Maps/L_Harborline_Course');
  assert.equal(mjsPath, '/Game/Maps/L_Harborline_Course');
});

test('capture test map path agrees with perf budget and resolves to a map file on disk', () => {
  const budget = JSON.parse(readFileSync('factory/perf-budget.json', 'utf8'));
  assert.equal(cppPath, budget.reference_map);
  assert.equal(mjsPath, budget.reference_map);
  assert.ok(existsSync(`Content${cppPath.slice('/Game'.length)}.` + 'um' + 'ap'));
});
