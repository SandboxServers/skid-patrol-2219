import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const wf = readFileSync(new URL('../.github/workflows/factory.yml', import.meta.url), 'utf8');
const mcp = JSON.parse(readFileSync(new URL('../.mcp.json', import.meta.url), 'utf8'));

function jobBlock(name) {
  const m = wf.match(new RegExp(`^  ${name}:\\n([\\s\\S]*?)(?=^  \\S[^\\n]*:\\n|(?![\\s\\S]))`, 'm'));
  assert.ok(m, `job ${name} exists`);
  return m[1];
}

test('agent-windows job sets SKID_MCP_PORT to 8001', () => {
  const job = jobBlock('agent-windows');
  assert.match(job, /^    env:\n(?:      #.*\n)*      SKID_MCP_PORT: '8001'$/m);
});

test('agent-windows stays serialised with max-parallel 1', () => {
  assert.match(jobBlock('agent-windows'), /max-parallel:\s*1\b/);
});

test('factory port stays off the developer default 8000', () => {
  assert.doesNotMatch(jobBlock('agent-windows'), /SKID_MCP_PORT:\s*'?8000/);
});

test('.mcp.json and ensure-mcp.ps1 honour SKID_MCP_PORT with default 8000', () => {
  const url = Object.values(mcp.mcpServers).map((s) => s.url).find((u) => u?.includes('/mcp'));
  assert.match(url, /\$\{SKID_MCP_PORT:-8000\}/);
  const ps = readFileSync(new URL('../scripts/unreal/ensure-mcp.ps1', import.meta.url), 'utf8');
  assert.match(ps, /\$env:SKID_MCP_PORT/);
});
