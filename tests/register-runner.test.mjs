import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const src = readFileSync(new URL('../scripts/setup/register-runner.ps1', import.meta.url), 'utf8');

test('register-runner writes SKID_LORE_WORKSPACE from the User environment into .env', () => {
  assert.match(src, /GetEnvironmentVariable\('SKID_LORE_WORKSPACE',\s*'User'\)/);
  assert.match(src, /\$envLines \+= "SKID_LORE_WORKSPACE=\$lore"/);
});

test('register-runner only writes the Lore line when the variable is set', () => {
  assert.match(src, /if \(\$lore\) \{ \$envLines \+= "SKID_LORE_WORKSPACE=/);
});

test('register-runner keeps the editor MCP port and does not gate Lore on role', () => {
  assert.match(src, /if \(\$Role -eq 'editor'\) \{ \$envLines \+= "SKID_MCP_PORT=\$\(8000 \+ \$Slot\)"; \$envLines \+= "SKID_RUNNER_SLOT=\$Slot" \}/);
  const loreLine = src.split('\n').find(l => l.includes('SKID_LORE_WORKSPACE=$lore'));
  assert.ok(!/\$Role/.test(loreLine), 'build runners need the Lore workspace too');
});

test('register-runner writes .env once, after both lines are collected, only when non-empty', () => {
  const lines = src.split('\n');
  const writes = lines.filter(l => /Set-Content .*'\.env'/.test(l));
  assert.equal(writes.length, 1);
  assert.match(writes[0], /if \(\$envLines\)/);
  assert.ok(src.indexOf('SKID_LORE_WORKSPACE=$lore') < src.indexOf(writes[0]));
});
