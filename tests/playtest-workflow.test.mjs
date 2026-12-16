// Wiring and rule checks for the playtest build workflow (M1 brief 08, #216): .github/workflows/playtest-build.yml.
// The workflow is read as text (no YAML parser is a dependency), so each check reads one slice of it. Rules come from
// .claude/rules/ci.md. The last test runs sync-content.ps1 with SKID_LORE_WORKSPACE unset and checks it stops at its
// ::error:: line, the failure the build depends on.

import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { join } from 'node:path';
import { tmpdir } from 'node:os';
import { fileURLToPath } from 'node:url';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');
const WF = read('.github/workflows/playtest-build.yml');
const RELEASE = read('.github/workflows/release.yml');
const UNREAL_COMMON = read('scripts/unreal/UnrealCommon.psm1');
const ROOT = fileURLToPath(new URL('..', import.meta.url));

// Lines of the workflow, and the run: bodies (single-line or block) with their step name.
const lines = WF.split('\n');

function steps() {
  const out = [];
  let current = null;
  for (let i = 0; i < lines.length; i++) {
    const m = lines[i].match(/^      - (name|uses): (.*)$/);
    if (m) { current = { kind: m[1], title: m[2].trim(), start: i, text: [] }; out.push(current); continue; }
    if (current) current.text.push(lines[i]);
  }
  return out;
}
const STEPS = steps();
// Step titles are unique, and a uses: step is titled by its action (actions/checkout@v4).
const stepNamed = (name) => {
  const s = STEPS.find((x) => x.title === name);
  assert.ok(s, `missing step: ${name}`);
  return s;
};
const indexOfStep = (name) => STEPS.findIndex((x) => x.title === name);
const stepText = (name) => stepNamed(name).text.join('\n');

// The run: bodies of every step: a block (run: |) runs to the next line indented less than its body.
function runBodies() {
  const bodies = [];
  for (let i = 0; i < lines.length; i++) {
    const m = lines[i].match(/^(\s*)run:\s*(.*)$/);
    if (!m) continue;
    const indent = m[1].length;
    if (m[2] && m[2] !== '|') { bodies.push(m[2]); continue; }
    const body = [];
    for (let j = i + 1; j < lines.length; j++) {
      const l = lines[j];
      if (l.trim() !== '' && l.match(/^\s*/)[0].length <= indent) break;
      body.push(l);
    }
    bodies.push(body.join('\n'));
  }
  return bodies;
}

const topLevel = (key) => lines.filter((l) => l.startsWith(`${key}:`) || l.startsWith(`${key} `));

test('the workflow runs only on workflow_dispatch, with no inputs and no tag, release, push or pull_request trigger', () => {
  const onStart = lines.findIndex((l) => l === 'on:');
  const permStart = lines.findIndex((l) => l.startsWith('permissions:'));
  assert.ok(onStart >= 0 && permStart > onStart, 'on: block precedes permissions:');
  const onBlock = lines.slice(onStart + 1, permStart).filter((l) => l.trim() !== '');
  assert.deepEqual(onBlock.map((l) => l.trim()), ['workflow_dispatch:']);
  assert.doesNotMatch(WF, /\binputs:/, 'no dispatch inputs: the run builds the ref the human picks');
});

test('top-level permissions are empty, and concurrency is on the job, never at workflow level', () => {
  assert.deepEqual(topLevel('permissions'), ['permissions: {}']);
  assert.deepEqual(topLevel('concurrency'), [], 'no top-level concurrency');
});

test('the job gets contents: read only and nothing else', () => {
  const jobStart = lines.findIndex((l) => l === '  package:');
  const jobPerm = lines.findIndex((l, i) => i > jobStart && l === '    permissions:');
  assert.ok(jobStart >= 0 && jobPerm > jobStart, 'job-level permissions block');
  assert.equal(lines[jobPerm + 1].trim(), 'contents: read');
  assert.doesNotMatch(lines[jobPerm + 2] ?? '', /^ {6}\w/, 'no second permission key');
});

test('the job is self-hosted on the unreal lane, with the 240 minute timeout of release.yml', () => {
  assert.match(WF, /^ {4}runs-on: \[self-hosted, windows, unreal\]$/m);
  assert.match(WF, /^ {4}timeout-minutes: 240$/m);
  assert.match(RELEASE, /timeout-minutes: 240/);
});

test('the job has the fork guard: not a pull request, or a pull request from this repository', () => {
  assert.match(
    WF,
    /^ {4}if: github\.event_name != 'pull_request' \|\| github\.event\.pull_request\.head\.repo\.full_name == github\.repository$/m,
  );
});

test('the job concurrency is one fixed group that never cancels a running build', () => {
  assert.match(WF, /^ {4}concurrency:\n {6}group: playtest-build\n {6}cancel-in-progress: false$/m);
});

test('every third-party action is pinned to a full SHA with a version comment; first-party actions/* use a major tag', () => {
  // A step can open with `- uses:` or name its step first and put `uses:` on the next line.
  const uses = [...WF.matchAll(/^ *(?:- )?uses: (\S+)/gm)].map((m) => m[1]);
  assert.ok(uses.length >= 2, 'the workflow uses checkout and upload-artifact');
  for (const u of uses) {
    if (u.startsWith('actions/')) assert.match(u, /^actions\/[\w-]+@v\d+$/, `first-party action uses a major tag: ${u}`);
    else assert.fail(`third-party action must be SHA-pinned: ${u}`);
  }
});

test('checkout has persist-credentials: false', () => {
  assert.match(stepText('actions/checkout@v4'), /persist-credentials: false/);
  assert.equal(STEPS.find((s) => s.kind === 'uses' && s.title.startsWith('actions/checkout')).title, 'actions/checkout@v4');
});

test('no run: block interpolates event or input text, or the SHA: values reach scripts through env:', () => {
  for (const body of runBodies()) {
    assert.doesNotMatch(body, /\$\{\{/, `run: has an expression:\n${body}`);
    assert.doesNotMatch(body, /github\.event|inputs\./, 'run: names event or input text');
  }
  assert.match(WF, /^ {10}HEAD_SHA: \$\{\{ github\.sha \}\}$/m, 'the SHA reaches the scripts through env:');
});

test('the workflow calls no factory/cli.mjs subcommand, so it needs no New CLI subcommands line', () => {
  assert.doesNotMatch(WF, /factory\/cli\.mjs/);
});

test('Stage 0 runs before checkout, and its block matches release.yml so the two cannot drift', () => {
  const s0 = indexOfStep('Stage 0 runner check');
  const co = STEPS.findIndex((s) => s.kind === 'uses' && s.title.startsWith('actions/checkout'));
  assert.ok(s0 >= 0 && s0 < co, 'Stage 0 before checkout');
  const body = (text) => text
    .split('\n')
    .filter((l) => !l.trimStart().startsWith('#'))
    .join('\n')
    .replace(/^\s*- name: .*\n/m, '')
    .trim();
  const mine = body(stepNamed('Stage 0 runner check').text.join('\n'));
  const theirs = RELEASE.slice(RELEASE.indexOf('      - name: Stage 0 runner check'), RELEASE.indexOf('      - uses: actions/checkout@v4'));
  assert.equal(mine, body(theirs), 'Stage 0 block matches release.yml');
  assert.doesNotMatch(mine, /scripts\//, 'Stage 0 runs no repository file');
});

test('Preflight uses run-preflight.ps1 after checkout and before any Lore, cook or package step', () => {
  const pre = indexOfStep('Preflight (runner health)');
  assert.ok(pre > indexOfStep('actions/checkout@v4'), 'after checkout');
  assert.match(stepText('Preflight (runner health)'), /scripts\/setup\/run-preflight\.ps1/);
  assert.ok(pre < indexOfStep('Lore content (required)'), 'before the Lore sync');
  assert.ok(pre < indexOfStep('Package Win64 (E1M01 playtest)'), 'before packaging');
});

test('sync-content.ps1 runs with -Require before the cook-input check and before packaging', () => {
  const sync = indexOfStep('Lore content (required)');
  assert.match(stepText('Lore content (required)'), /scripts\/lore\/sync-content\.ps1 -Require/);
  assert.ok(sync < indexOfStep('Cook inputs in the manifest and on disk'), 'sync before the cook-input check');
  assert.ok(sync < indexOfStep('Package Win64 (E1M01 playtest)'), 'sync before packaging');
});

test('the cook-input check names the map and the route asset that package.ps1 requires', () => {
  const text = stepText('Cook inputs in the manifest and on disk');
  assert.match(text, /Content\/Maps\/L_E1M01\.umap/);
  assert.match(text, /Content\/Missions\/E1M01\/DA_E1M01_CourierRoute\.uasset/);
  assert.match(UNREAL_COMMON, /'\/Game\/Maps\/L_E1M01' = '\/Game\/Missions\/E1M01\/DA_E1M01_CourierRoute'/);
  assert.match(text, /exit 1/, 'a missing input fails the job');
  assert.doesNotMatch(text, /package\.ps1/, 'the check runs before packaging, not inside it');
});

test('the editor and Live Coding check fails early with the one-line error, before packaging', () => {
  const text = stepText('Editor and Live Coding closed');
  assert.match(text, /Get-OpenEditorProcesses/);
  assert.match(text, /::error::Close the Unreal editor or turn Live Coding off on the build box, then re-run\./);
  assert.ok(indexOfStep('Editor and Live Coding closed') < indexOfStep('Package Win64 (E1M01 playtest)'));
});

test('packaging runs package.ps1 for Win64 with the E1M01 map, after the checks', () => {
  const pkg = indexOfStep('Package Win64 (E1M01 playtest)');
  assert.match(stepText('Package Win64 (E1M01 playtest)'), /scripts\/unreal\/package\.ps1 -Platform Win64 -Config Development -Map \/Game\/Maps\/L_E1M01/);
  assert.ok(pkg > indexOfStep('Cook inputs in the manifest and on disk'));
  assert.ok(pkg > indexOfStep('Editor and Live Coding closed'));
});

test('BUILD.txt and SkidPatrol/playtest-stamp.json are written beside SkidPatrol.exe, after packaging', () => {
  const stamp = stepText('Stamp BUILD.txt and the playtest stamp');
  assert.match(stamp, /scripts\/unreal\/write-build-info\.ps1 -OutDir \$stage -GitSha \$sha/);
  assert.match(stamp, /'BUILD\.txt', 'SkidPatrol\/playtest-stamp\.json', 'SkidPatrol\.exe'/);
  assert.ok(indexOfStep('Stamp BUILD.txt and the playtest stamp') > indexOfStep('Package Win64 (E1M01 playtest)'));
});

test('the stage root is the one folder whose SkidPatrol.exe has a SkidPatrol/Binaries/Win64 sibling; exactly one is required', (t) => {
  const text = stepText('Stamp BUILD.txt and the playtest stamp');
  assert.match(text, /Where-Object \{ Test-Path -LiteralPath \(Join-Path \$_\.Directory\.FullName 'SkidPatrol\/Binaries\/Win64\/SkidPatrol\.exe'\) -PathType Leaf \}/);
  assert.match(text, /if \(\$exes\.Count -ne 1\) \{ Write-Host "::error::Expected one stage root/);
  assert.doesNotMatch(text, /if \(\$exes\.Count -ne 1\) \{ Write-Host "::error::Expected one SkidPatrol\.exe/, 'the old first-match check is gone');

  const probe = spawnSync('pwsh', ['-NoProfile', '-Command', 'exit 0']);
  if (probe.error || probe.status !== 0) { t.skip('pwsh is not installed'); return; }
  // Run the selection lines of the step (from $candidates to $stage) against fake UE5 staged trees.
  const body = text.split('\n').map((l) => l.replace(/^ {10}/, ''));
  const start = body.findIndex((l) => l.startsWith('$candidates ='));
  const end = body.findIndex((l) => l.startsWith('$stage = $exes[0]'));
  assert.ok(start >= 0 && end > start, 'selection lines found in the stamp step');
  const script = [
    '$ErrorActionPreference = "Stop"',
    ...body.slice(start, end + 1),
    'Write-Output "STAGE=$stage"',
  ].join('\n');
  const stub = (dir) => {
    mkdirSync(join(dir, 'SkidPatrol', 'Binaries', 'Win64'), { recursive: true });
    writeFileSync(join(dir, 'SkidPatrol.exe'), 'stub');
    writeFileSync(join(dir, 'SkidPatrol', 'Binaries', 'Win64', 'SkidPatrol.exe'), 'game');
  };
  const run = (layout) => {
    const tree = mkdtempSync(join(tmpdir(), 'pp-stage-tree-'));
    const scriptDir = mkdtempSync(join(tmpdir(), 'pp-stage-script-'));
    const scriptPath = join(scriptDir, 'select.ps1');
    writeFileSync(scriptPath, script);
    layout(join(tree, 'Saved', 'Packages', 'Win64'));
    return spawnSync('pwsh', ['-NoProfile', '-File', scriptPath], { cwd: tree, encoding: 'utf8', timeout: 120000 });
  };

  // The UE5 layout: the launcher stub at the stage root, the game binary below it. The stage root is Windows/.
  const ok = run((pkg) => { mkdirSync(join(pkg, 'Windows'), { recursive: true }); stub(join(pkg, 'Windows')); });
  assert.equal(ok.status, 0, `${ok.stdout}${ok.stderr}`);
  assert.match(ok.stdout, /STAGE=.*[\\/]Windows\s*$/m, 'the stage is the folder with the stub, not the Binaries folder');

  // Two stage roots: refuse.
  const two = run((pkg) => { stub(join(pkg, 'Windows')); stub(join(pkg, 'Other')); });
  assert.equal(two.status, 1, `${two.stdout}${two.stderr}`);
  assert.match(`${two.stdout}${two.stderr}`, /Expected one stage root/);

  // Only the nested game binary, no stub beside it: refuse.
  const none = run((pkg) => { mkdirSync(join(pkg, 'Windows', 'SkidPatrol', 'Binaries', 'Win64'), { recursive: true }); writeFileSync(join(pkg, 'Windows', 'SkidPatrol', 'Binaries', 'Win64', 'SkidPatrol.exe'), 'game'); });
  assert.equal(none.status, 1, `${none.stdout}${none.stderr}`);
});

test('the artifact is SkidPatrol2219-playtest-Win64-<sha8>, the staged folder, 30-day retention and an error on no files', () => {
  const up = stepText('Upload the playtest build');
  assert.match(up, /name: SkidPatrol2219-playtest-Win64-\$\{\{ steps\.stamp\.outputs\.short \}\}/);
  assert.match(up, /path: \$\{\{ steps\.stamp\.outputs\.stage \}\}/, 'uploads the folder, so BUILD.txt sits at the zip root');
  assert.match(up, /if-no-files-found: error/);
  assert.match(up, /retention-days: 30/);
  assert.match(stepText('Stamp BUILD.txt and the playtest stamp'), /\$sha\.Substring\(0, 8\)/, 'the short SHA is eight characters');
  assert.ok(indexOfStep('Upload the playtest build') > indexOfStep('Stamp BUILD.txt and the playtest stamp'));
});

test('the job summary names the artifact, SHA, Lore revision, size and the firewall prompt', () => {
  const text = stepText('Job summary');
  assert.match(text, /SkidPatrol2219-playtest-Win64-\$short/);
  assert.match(text, /Git SHA/);
  assert.match(text, /Lore revision/);
  assert.match(text, /Firewall/);
  assert.match(text, /GITHUB_STEP_SUMMARY/);
});

test('with SKID_LORE_WORKSPACE unset, sync-content.ps1 -Require stops at its ::error:: line and changes nothing', (t) => {
  const probe = spawnSync('pwsh', ['-NoProfile', '-Command', 'exit 0']);
  if (probe.error || probe.status !== 0) { t.skip('pwsh is not installed'); return; }
  const env = { ...process.env };
  delete env.SKID_LORE_WORKSPACE;
  const r = spawnSync('pwsh', ['-NoProfile', '-File', 'scripts/lore/sync-content.ps1', '-Require'], {
    cwd: ROOT, env, encoding: 'utf8', timeout: 120000,
  });
  const out = `${r.stdout ?? ''}${r.stderr ?? ''}`;
  assert.equal(r.status, 1, out);
  assert.match(out, /^::error::SKID_LORE_WORKSPACE is not set; this job cannot build the Lore content\.$/m);
});
