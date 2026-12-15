import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, mkdirSync, writeFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(resolve(here, '../scripts/unreal/perf.ps1'), 'utf8');
const hasPwsh = spawnSync('pwsh', ['-NoProfile', '-Command', '1']).status === 0;
const opts = { skip: !hasPwsh && 'pwsh not available' };

function pull(re, what) {
  const m = src.match(re);
  assert.ok(m, `perf.ps1 no longer contains ${what}`);
  return m[0];
}
function runPwsh(script) {
  const r = spawnSync('pwsh', ['-NoProfile', '-Command', script], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stderr || r.stdout);
  return r.stdout.trim();
}

test('perf.ps1 parses a CSV with duplicate column names and keeps numeric FrameTime rows', opts, () => {
  const dir = mkdtempSync(join(tmpdir(), 'perf-csv-'));
  const csv = join(dir, 'p.csv');
  writeFileSync(csv, [
    'FrameTime,FMsgLogf/FMsgLogfCount,GameThreadTime,FMsgLogf/FMsgLogfCount',
    '10,1,5,2',
    '20,3,6,4',
    '[HasHeaderRowAtEnd],1,1,1',
    'Metadata,x,y,z',
  ].join('\n'));
  const block = pull(/\$lines = Get-Content[\s\S]*?Where-Object \{ \$_\.FrameTime -as \[double\] \}/, 'the header-dedupe parse');
  const out = runPwsh(`$csv = [pscustomobject]@{ FullName = '${csv}' }\n${block.replace(/\$csv\.FullName/, '$csv.FullName')}\n` +
    `@{ n = @($rows).Count; ft = @($rows | % { $_.FrameTime }) ; dup = $header[3]; gt = $rows[1].GameThreadTime } | ConvertTo-Json -Compress`);
  const r = JSON.parse(out);
  assert.equal(r.n, 2);
  assert.deepEqual(r.ft, ['10', '20']);
  assert.equal(r.dup, 'FMsgLogf/FMsgLogfCount#2');
  assert.equal(r.gt, '6');
});

test('perf.ps1 finds new CSVs under the engine LOCALAPPDATA folder and ignores empty ones', opts, () => {
  const root = mkdtempSync(join(tmpdir(), 'perf-root-'));
  const lad = mkdtempSync(join(tmpdir(), 'perf-lad-'));
  const eng = join(lad, 'UnrealEngine', '5.9', 'Saved', 'Profiling', 'CSV');
  mkdirSync(eng, { recursive: true });
  writeFileSync(join(eng, 'old.csv'), 'a\n1\n');
  const defs = pull(/\$csvDirs = @\([\s\S]*?\n\) \| Where-Object \{ \$_ \}/, '$csvDirs');
  const fn = pull(/function Get-Csvs \{.*\}/, 'Get-Csvs');
  const script = `$root='${root}'; $env:LOCALAPPDATA='${lad}'\n${defs}\n${fn}\n` +
    `$before = @(Get-Csvs | % FullName)\n` +
    `Set-Content '${join(eng, 'new.csv')}' 'a,b'\n` +
    `New-Item '${join(eng, 'empty.csv')}' -ItemType File | Out-Null\n` +
    `$csv = Get-Csvs | ? { $before -notcontains $_.FullName -and $_.Length -gt 0 }\n` +
    `($csv | % Name) -join ','`;
  assert.equal(runPwsh(script), 'new.csv');
});
