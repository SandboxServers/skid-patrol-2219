import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { resolve, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const read = (p) => readFileSync(join(ROOT, p), 'utf8');

test('content-builder allowlist includes the four unreal MCP tools', () => {
  const tools = /^tools:\s*(.+)$/m.exec(read('plugins/skid-factory/agents/content-builder.md'))[1].split(',').map((s) => s.trim());
  for (const t of ['list_toolsets', 'describe_toolsets', 'describe_tools', 'call_tool']) {
    assert.ok(tools.includes(`mcp__unreal__${t}`), `missing mcp__unreal__${t}`);
  }
});

test('.mcp.json port is overridable by SKID_MCP_PORT, defaulting to 8000', () => {
  const cfg = JSON.parse(read('.mcp.json'));
  assert.equal(cfg.mcpServers.unreal.url, 'http://127.0.0.1:${SKID_MCP_PORT:-8000}/mcp');
});

test('cli run only gates content-builder on ensure-mcp, honouring SKID_ENSURE_MCP=0 and offline', () => {
  const src = read('factory/cli.mjs');
  assert.match(src, /agent === 'content-builder' && a\.offline !== true && process\.env\.SKID_ENSURE_MCP !== '0'/);
});

test('ensure-mcp -Probe exits 2 with a REASON line when nothing serves the port', { skip: process.platform !== 'win32' && 'needs pwsh + Windows helpers' }, () => {
  const r = spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts/unreal/ensure-mcp.ps1'), '-Probe', '-Port', '59123'], { cwd: ROOT, encoding: 'utf8' });
  if (r.error) return; // pwsh unavailable
  assert.equal(r.status, 2, r.stdout + r.stderr);
  assert.match(r.stdout, /^REASON: nothing is serving Unreal MCP on http:\/\/127\.0\.0\.1:59123\/mcp$/m);
});
