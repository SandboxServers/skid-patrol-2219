import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');

for (const s of ['test', 'perf', 'ensure-mcp']) {
  test(`scripts/unreal/${s}.ps1 takes its MCP port from Get-McpPort`, () => {
    assert.match(read(`scripts/unreal/${s}.ps1`), /Get-McpPort/);
  });
}

const pwsh = spawnSync('pwsh', ['-NoProfile', '-Command', '$PSVersionTable.PSVersion.Major']);
const run = (env) => {
  const cmd = `Import-Module ./scripts/unreal/UnrealCommon.psm1 -Force; try { Get-McpPort } catch { 'ERR' }`;
  return spawnSync('pwsh', ['-NoProfile', '-Command', cmd], { env: { ...process.env, SKID_MCP_PORT: '', ...env }, encoding: 'utf8' }).stdout.trim();
};

test('Get-McpPort reads SKID_MCP_PORT, defaults to 8000, rejects junk', { skip: pwsh.status !== 0 }, () => {
  assert.equal(run({ SKID_MCP_PORT: '8002' }), '8002');
  assert.equal(run({}), '8000');
  assert.equal(run({ SKID_MCP_PORT: 'abc' }), 'ERR');
  assert.equal(run({ SKID_MCP_PORT: '80' }), 'ERR');
});
