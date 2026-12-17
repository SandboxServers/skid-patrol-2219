import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { delimiter, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { ROSTER, LORE_STRICT_AGENTS, LORE_NOT_STRICT_AGENTS } from '../factory/lib/routes.mjs';

// scripts/lore/sync-content.ps1 run against a test double for the lore CLI and robocopy (bash), so the real
// script logic (sync, copy, hash verify, mutex) runs on Linux without Lore or Windows. Skipped on Windows.
const root = fileURLToPath(new URL('..', import.meta.url));
const read = (p) => readFileSync(join(root, p), 'utf8');
const SCRIPT = join(root, 'scripts/lore/sync-content.ps1');
const A = 'a'.repeat(64); // the workspace's starting revision
const B = 'b'.repeat(64); // the manifest's revision
const C = 'c'.repeat(64); // a revision the remote does not have
const MAP = 'Content/Maps/L_Harborline_Course.umap';
const WALL = 'Content/Maps/Course/MI_Course_Wall.uasset';
const NEW = { [MAP]: 'map-v2', [WALL]: 'wall-v2' };
const OLD = { [MAP]: 'map-v1', [WALL]: 'wall-v1' };

// The lore CLI double. Revisions are folders under $LORE_REMOTE; the workspace keeps .lore/revision, .lore/dirty
// (local changes) and .lore/calls.log. Env switches: LORE_SERVER_DOWN, LORE_CONFLICT, LORE_SLOW (seconds, after logging).
const LORE_SHIM = String.raw`#!/usr/bin/env bash
cmd="$1"; shift
rev=""
if [ "$cmd" = sync ]; then rev="$1"; shift; fi
ws=""; reset=0
while [ $# -gt 0 ]; do
  case "$1" in
    --repository) ws="$2"; shift 2 ;;
    --reset) reset=1; shift ;;
    *) shift ;;
  esac
done
echo "$cmd $rev --repository $ws reset=$reset" >> "$ws/.lore/calls.log"
case "$cmd" in
  status)
    echo "Revision: $(cat "$ws/.lore/revision" 2>/dev/null || echo none)"
    if [ -f "$ws/.lore/dirty" ]; then
      while IFS= read -r p || [ -n "$p" ]; do [ -n "$p" ] && echo "Modified: $p"; done < "$ws/.lore/dirty"
    fi
    exit 0 ;;
  sync)
    if [ -n "$LORE_SLOW" ]; then sleep "$LORE_SLOW"; fi
    if [ -n "$LORE_SERVER_DOWN" ]; then echo "error: connection refused (127.0.0.1:41337)" >&2; exit 3; fi
    if [ -n "$LORE_CONFLICT" ]; then echo "conflict: Content/Maps/L_Harborline_Course.umap changed locally and remotely" >&2; exit 4; fi
    if [ ! -d "$LORE_REMOTE/$rev" ]; then echo "error: unknown revision $rev" >&2; exit 2; fi
    if [ "$reset" != 1 ] && [ -f "$ws/.lore/dirty" ]; then echo "error: local changes; pass --reset" >&2; exit 5; fi
    rm -rf "$ws/Content"
    if [ -d "$LORE_REMOTE/$rev/Content" ]; then cp -R "$LORE_REMOTE/$rev/Content" "$ws/Content"; fi
    echo "$rev" > "$ws/.lore/revision"
    rm -f "$ws/.lore/dirty"
    echo "Synced to $rev"
    exit 0 ;;
  *) echo "unsupported: $cmd" >&2; exit 9 ;;
esac
`;

// The robocopy double for "robocopy SRC DST *.uasset *.umap /E ...": copies matching files, keeps the folder layout.
const ROBOCOPY_SHIM = String.raw`#!/usr/bin/env bash
src="$1"; dst="$2"
cd "$src" || exit 16
find . -type f \( -name '*.uasset' -o -name '*.umap' \) | while IFS= read -r f; do
  mkdir -p "$dst/$(dirname "$f")"
  cp -f "$f" "$dst/$f"
done
exit 1
`;

const isWin = process.platform === 'win32';
const havePwsh = !isWin && spawnSync('pwsh', ['-NoProfile', '-Command', 'exit 0']).status === 0;
const shimSkip = isWin ? 'shim tests run on Linux or macOS only' : havePwsh ? false : 'pwsh is not installed';
const sha = (text) => createHash('sha256').update(text).digest('hex');

function writeFiles(base, files) {
  for (const [rel, body] of Object.entries(files)) {
    const p = join(base, rel);
    mkdirSync(dirname(p), { recursive: true });
    writeFileSync(p, body);
  }
}

function writeManifest(dir, { manifestRev = B, wrongSha = false, noRevision = false } = {}) {
  const assets = [MAP, WALL].map((path) => ({
    path,
    sha256: wrongSha && path === WALL ? '0'.repeat(64) : sha(NEW[path]),
    lore_revision: manifestRev,
  }));
  const manifest = { schema: 1, ...(noRevision ? {} : { lore_revision: manifestRev }), assets };
  writeFileSync(join(dir, 'lore-manifest.json'), JSON.stringify(manifest, null, 2));
}

// A temporary workspace, remote and checkout. Defaults: workspace at A with stale content, remote has A (old) and
// B (new), checkout has no Content yet, and the manifest names B.
function setup(t, o = {}) {
  const dir = mkdtempSync(join(tmpdir(), 'lore-sync-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const ctx = {
    dir,
    shim: join(dir, 'shim'),
    remote: join(dir, 'remote'),
    ws: join(dir, 'ws'),
    checkout: join(dir, 'checkout'),
  };
  mkdirSync(ctx.shim);
  mkdirSync(join(ctx.ws, '.lore'), { recursive: true });
  mkdirSync(ctx.checkout);
  writeFileSync(join(ctx.shim, 'lore'), LORE_SHIM, { mode: 0o755 });
  writeFileSync(join(ctx.shim, 'robocopy'), ROBOCOPY_SHIM, { mode: 0o755 });

  writeFiles(join(ctx.remote, A), OLD);
  mkdirSync(join(ctx.remote, B), { recursive: true });
  if (!o.remoteNoContent) {
    const newFiles = o.omitWall ? { [MAP]: NEW[MAP] } : NEW;
    writeFiles(join(ctx.remote, B), newFiles);
  }

  const wsRev = o.wsRev === undefined ? A : o.wsRev;
  if (wsRev !== null) writeFileSync(join(ctx.ws, '.lore', 'revision'), wsRev);
  if (o.wsContent !== false) writeFiles(ctx.ws, o.wsContent ?? OLD);
  if (o.dirty) writeFileSync(join(ctx.ws, '.lore', 'dirty'), o.dirty.map((p) => `${p}\n`).join(''));
  if (o.manifest !== null) writeManifest(ctx.checkout, o.manifest);
  return ctx;
}

const envFor = (ctx, extra = {}) => {
  const env = { ...process.env, PATH: `${ctx.shim}${delimiter}${process.env.PATH}`, LORE_REMOTE: ctx.remote };
  for (const k of ['SKID_LORE_WORKSPACE', 'LORE_SERVER_DOWN', 'LORE_CONFLICT', 'LORE_SLOW']) delete env[k];
  return { ...env, ...extra };
};

const base = (ctx) => ['-Workspace', ctx.ws, '-Checkout', ctx.checkout];

function runScript(args, env) {
  const r = spawnSync('pwsh', ['-NoProfile', '-File', SCRIPT, ...args], { env, encoding: 'utf8', timeout: 240000 });
  return { code: r.status, out: `${r.stdout ?? ''}${r.stderr ?? ''}` };
}

const callsLog = (ctx) => (existsSync(join(ctx.ws, '.lore', 'calls.log')) ? readFileSync(join(ctx.ws, '.lore', 'calls.log'), 'utf8') : '');
const checkoutFile = (ctx, rel) => readFileSync(join(ctx.checkout, rel), 'utf8');

async function waitFor(predicate, ms) {
  const end = Date.now() + ms;
  while (!predicate()) {
    if (Date.now() > end) throw new Error('timed out waiting for condition');
    await new Promise((r) => setTimeout(r, 100));
  }
}

// ---- Behaviour (runs the real script under pwsh with the shims) ----

test('sync: a stale workspace is synced to the manifest revision, copied, and verified', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 0, r.out);
  assert.match(r.out, new RegExp(`from ${A} to ${B}`));
  assert.match(r.out, new RegExp(`Verified 2 assets at revision ${B}`));
  assert.match(callsLog(ctx), new RegExp(`^sync ${B} --repository .* reset=1$`, 'm'));
  assert.equal(checkoutFile(ctx, MAP), NEW[MAP]);
  assert.equal(checkoutFile(ctx, WALL), NEW[WALL]);
});

test('sync: a workspace already at the revision with no local changes is not re-synced', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { wsRev: B, wsContent: NEW, manifest: {} });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 0, r.out);
  assert.match(r.out, /already at revision/);
  assert.doesNotMatch(callsLog(ctx), /^sync /m);
  assert.equal(checkoutFile(ctx, MAP), NEW[MAP]);
});

test('sync: local changes are discarded with --reset and each one is logged', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { wsRev: B, wsContent: { ...NEW, [MAP]: 'map-local-edit' }, dirty: [MAP], manifest: {} });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 0, r.out);
  assert.match(r.out, new RegExp(`Discarding local change in the Lore workspace \\(--reset\\): Modified: ${MAP}`));
  assert.match(callsLog(ctx), /^sync .* reset=1$/m);
  assert.equal(checkoutFile(ctx, MAP), NEW[MAP]);
});

test('sync: an unknown revision fails with the revision needed and the revision the workspace was at', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: { manifestRev: C } });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /lore sync to revision c+ failed \(exit 2\)/);
  assert.match(r.out, new RegExp(`was at revision ${A}`));
});

test('sync: a server that is down fails with the CLI output and the needed revision', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const r = runScript(base(ctx), envFor(ctx, { LORE_SERVER_DOWN: '1' }));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /failed \(exit 3\)/);
  assert.match(r.out, /connection refused/);
  assert.match(r.out, new RegExp(`revision ${B}`));
});

test('sync: a conflict fails and names the conflict', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const r = runScript(base(ctx), envFor(ctx, { LORE_CONFLICT: '1' }));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /failed \(exit 4\)/);
  assert.match(r.out, /conflict/);
});

test('sync: a runner without the lore CLI fails before it touches anything', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const pwshPath = spawnSync('which', ['pwsh'], { encoding: 'utf8' }).stdout.trim();
  const env = envFor(ctx, { PATH: dirname(pwshPath) });
  const r = runScript(base(ctx), env);
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /lore CLI is not on PATH/);
  assert.equal(callsLog(ctx), '');
});

test('unset SKID_LORE_WORKSPACE: -Require fails, without it the job notices and goes on', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const strict = runScript(['-Checkout', ctx.checkout, '-Require'], envFor(ctx));
  assert.equal(strict.code, 1, strict.out);
  assert.match(strict.out, /SKID_LORE_WORKSPACE is not set/);
  const lax = runScript(['-Checkout', ctx.checkout], envFor(ctx));
  assert.equal(lax.code, 0, lax.out);
  assert.match(lax.out, /::notice::SKID_LORE_WORKSPACE is not set/);
});

test('a folder that is not a Lore workspace fails', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  const bare = join(ctx.dir, 'bare');
  mkdirSync(bare);
  const r = runScript(['-Workspace', bare, '-Checkout', ctx.checkout], envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /no \.lore folder/);
});

test('a missing manifest: -Require fails; without it nothing is synced or copied', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: null });
  const strict = runScript(base(ctx), envFor(ctx));
  // Without -Require the step exits 0 after the notice; with it the job stops.
  assert.equal(strict.code, 0, strict.out);
  assert.match(strict.out, /::notice::lore-manifest\.json is missing/);
  assert.equal(callsLog(ctx), '');
  const required = runScript([...base(ctx), '-Require'], envFor(ctx));
  assert.equal(required.code, 1, required.out);
  assert.match(required.out, /lore-manifest\.json is missing/);
});

test('a manifest with no top-level lore_revision fails under -Require', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: { noRevision: true } });
  const r = runScript([...base(ctx), '-Require'], envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /has no top-level lore_revision/);
  assert.equal(callsLog(ctx), '');
});

test('verify: a hash mismatch fails and lists the asset with expected and actual hashes', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: { wrongSha: true } });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /1 of 2 asset\(s\) do not match/);
  assert.match(r.out, new RegExp(`${WALL}: expected 0{64}, actual ${sha(NEW[WALL])}`));
});

test('verify: an asset missing from the checkout fails and is listed as missing', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { omitWall: true, manifest: {} });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, new RegExp(`${WALL}: expected [0-9a-f]{64}, actual missing`));
});

test('no Content folder anywhere: -Require fails; without it the job notices and passes', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { remoteNoContent: true, wsContent: false, manifest: {} });
  const strict = runScript([...base(ctx), '-Require'], envFor(ctx));
  assert.equal(strict.code, 1, strict.out);
  assert.match(strict.out, /checkout has no Content folder/);
  const lax = runScript(base(ctx), envFor(ctx));
  assert.equal(lax.code, 0, lax.out);
  assert.match(lax.out, /::notice::.*no Content folder/);
});

test('a checkout that is the workspace is verified only, with no lore calls', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { wsRev: B, wsContent: NEW, manifest: null });
  writeManifest(ctx.ws, {});
  const r = runScript(['-Workspace', ctx.ws, '-Checkout', ctx.ws], envFor(ctx));
  assert.equal(r.code, 0, r.out);
  assert.match(r.out, /Checkout is the Lore workspace/);
  assert.match(r.out, new RegExp(`Verified 2 assets at revision ${B}`));
  assert.equal(callsLog(ctx), '');
});

test('mutex: a second job waits for the workspace and fails at its timeout', { skip: shimSkip, timeout: 300000 }, async (t) => {
  const ctx = setup(t, { manifest: {} });
  const args = base(ctx);
  // The first job holds the workspace while its sync sleeps (LORE_SLOW).
  const first = spawn('pwsh', ['-NoProfile', '-File', SCRIPT, ...args], { env: envFor(ctx, { LORE_SLOW: '8' }) });
  let firstOut = '';
  first.stdout.on('data', (d) => { firstOut += d; });
  first.stderr.on('data', (d) => { firstOut += d; });
  const firstDone = new Promise((resolve) => first.on('close', resolve));
  await waitFor(() => /^sync /m.test(callsLog(ctx)), 120000);
  const second = runScript([...args, '-LockTimeoutSeconds', '1'], envFor(ctx));
  assert.equal(second.code, 1, second.out);
  assert.match(second.out, /Timed out after 1 s waiting for another job/);
  assert.equal(await firstDone, 0, firstOut);
  assert.match(firstOut, new RegExp(`from ${A} to ${B}`));
});

// The arguments the workflow's Lore step builds for an agent: -Require only for the strict set (#178).
const loreArgsFor = (agent) => (LORE_STRICT_AGENTS.includes(agent) ? ['-Require'] : []);
// The checkout only: no -Workspace, and envFor() drops SKID_LORE_WORKSPACE, so the workspace is unset.
const unsetWorkspace = (ctx) => ['-Checkout', ctx.checkout];

test('strict agents: with the workspace unset, each job fails at the Lore step with the "not set" error and no lore call', { skip: shimSkip, timeout: 600000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  for (const agent of LORE_STRICT_AGENTS) {
    const r = runScript([...unsetWorkspace(ctx), ...loreArgsFor(agent)], envFor(ctx));
    assert.equal(r.code, 1, `${agent}: ${r.out}`);
    assert.match(r.out, /SKID_LORE_WORKSPACE is not set; this job cannot build the Lore content\./, agent);
  }
  assert.equal(callsLog(ctx), '');
});

test('not strict agents: with the workspace unset, the job prints the notice and exits 0', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: {} });
  for (const agent of Object.keys(LORE_NOT_STRICT_AGENTS)) {
    const r = runScript([...unsetWorkspace(ctx), ...loreArgsFor(agent)], envFor(ctx));
    assert.equal(r.code, 0, `${agent}: ${r.out}`);
    assert.match(r.out, /::notice::SKID_LORE_WORKSPACE is not set/, agent);
  }
});

// ---- Wiring (source assertions, run everywhere) ----

test('runtime CI makes Lore content mandatory', () => {
  assert.match(read('.github/workflows/factory-ci.yml'), /run: pwsh -NoProfile -File scripts\/lore\/sync-content\.ps1 -Require/);
  assert.match(read('.github/workflows/release.yml'), /sync-content\.ps1 -Require/);
});

// The workflow's "Lore content" step: its text, from its name to the Validate Lore step (#198 split it).
const loreStep = () => {
  const wf = read('.github/workflows/factory.yml');
  const start = wf.indexOf('- name: Lore content');
  const end = wf.indexOf('- name: Validate Lore', start);
  assert.ok(start > 0 && end > start, 'the Lore content step is in factory.yml');
  return { wf, step: wf.slice(start, end), start };
};

// The "Resolve manifest" step (#198 stage 2): it picks the manifest the sync reads, from its name to the Lore content step.
const manifestStep = () => {
  const wf = read('.github/workflows/factory.yml');
  const start = wf.indexOf('- name: Resolve manifest');
  const end = wf.indexOf('- name: Lore content', start);
  assert.ok(start > 0 && end > start, 'the Resolve manifest step is in factory.yml');
  return { wf, step: wf.slice(start, end), start };
};

test('Windows-lane agents: the workflow strict list is exactly LORE_STRICT_AGENTS', () => {
  const { step } = loreStep();
  const m = step.match(/LORE_REQUIRE: \$\{\{ contains\(fromJSON\('(\[[^']*\])'\), matrix\.wake\.agent\) \}\}/);
  assert.ok(m, 'LORE_REQUIRE expression');
  assert.deepEqual([...JSON.parse(m[1])].sort(), [...LORE_STRICT_AGENTS].sort());
});

test('Windows-lane agents: -Require is passed only when LORE_REQUIRE is true, and the script runs from the checkout', () => {
  const { step } = loreStep();
  assert.equal(step.split('$lore[\'Require\'] = ').length - 1, 1, 'one place adds -Require');
  assert.ok(step.includes('if ($env:LORE_REQUIRE -eq \'true\') { $lore[\'Require\'] = $true }'), 'the flag is added only when LORE_REQUIRE is true');
  assert.ok(step.includes('& "$env:GITHUB_WORKSPACE/scripts/lore/sync-content.ps1" @lore'), 'the script runs from the checkout');
  assert.doesNotMatch(step, /continue-on-error/, 'a failed Lore step is not allowed to pass');
});

test('Windows-lane agents: the Lore step runs before the agent, so a strict failure makes no model call', () => {
  const { wf, start } = loreStep();
  const agentAt = wf.indexOf('- name: Run agent (read-only token)', start);
  assert.ok(agentAt > start, 'the agent step comes after the Lore step');
  // Same job: no job header (two-space indent) between the two steps.
  assert.doesNotMatch(wf.slice(start, agentAt), /^  [a-z][a-z0-9-]*:\s*$/m, 'the agent runs in the same job as the Lore step');
});

test('docs/factory.md and the sync-content.ps1 header name every strict agent', () => {
  // The paragraph in docs/factory.md (Lore, item 3) that says which jobs pass -Require.
  const para = read('docs/factory.md').split('\n').find((l) => l.includes('pass `-Require`, so an unset')) ?? '';
  assert.ok(para, 'docs/factory.md has the -Require coverage paragraph');
  const header = read('scripts/lore/sync-content.ps1').split('\n').slice(0, 30).join('\n');
  for (const a of LORE_STRICT_AGENTS) {
    assert.ok(para.includes(a), `docs/factory.md names ${a}`);
    assert.ok(header.includes(a), `sync-content.ps1 header names ${a}`);
  }
});

test('every Windows-lane agent is strict or listed as not strict, with a reason', () => {
  const windows = Object.keys(ROSTER).filter((a) => ROSTER[a].lane === 'windows');
  for (const a of windows) {
    assert.ok(LORE_STRICT_AGENTS.includes(a) || LORE_NOT_STRICT_AGENTS[a], `${a} is on the Windows lane: add it to LORE_STRICT_AGENTS or LORE_NOT_STRICT_AGENTS (with why)`);
  }
  for (const a of Object.keys(LORE_NOT_STRICT_AGENTS)) {
    assert.ok(windows.includes(a), `${a} is listed as not strict but is not a Windows-lane agent`);
    assert.ok(LORE_NOT_STRICT_AGENTS[a].length > 0, `${a} needs a reason`);
    assert.ok(!LORE_STRICT_AGENTS.includes(a), `${a} is both strict and not strict`);
  }
  for (const a of LORE_STRICT_AGENTS) assert.equal(ROSTER[a]?.lane, 'windows', `${a} is strict but not a Windows-lane agent`);
});

test('sync script: mutex name, the lore sync command, and the verify step', () => {
  const ps = read('scripts/lore/sync-content.ps1');
  assert.ok(ps.includes('Global\\SkidPatrol.LoreWorkspace'));
  assert.ok(ps.includes('lore sync $target --repository $Workspace --reset'));
  assert.ok(ps.includes('Get-FileHash'));
});

test('workstation check and docs describe the new failure modes', () => {
  assert.match(read('scripts/setup/check-workstation.ps1'), /unset: runtime CI and release fail at Lore content/);
  const docs = read('docs/factory.md');
  assert.match(docs, /After a submit\.\*\*/);
  assert.match(docs, /top-level `lore_revision`/);
  assert.match(docs, /runs `lore sync` itself/);
});

test('SkidPatrol.Factory.Lore.RequireIsSplattedAsASwitch: the agent job passes -Require by hashtable, never as an array element', async () => {
  const { readFileSync } = await import('node:fs');
  const wf = readFileSync(join(root, '.github/workflows/factory.yml'), 'utf8');
  assert.ok(/\$lore\s*=\s*@\{\}/.test(wf), 'splat arguments are a hashtable');
  assert.ok(/\$lore\['Require'\]\s*=\s*\$true/.test(wf), 'Require is set as a named switch');
  assert.ok(!/\$lore\s*\+=\s*'-Require'/.test(wf), 'an array splat would pass -Require as the Path argument');
});

test('sync: -Manifest syncs to that manifest\'s revision, not the checkout\'s (#188)', { skip: shimSkip, timeout: 300000 }, (t) => {
  // The checkout (main) names the old revision; the work branch's manifest names the new one.
  const ctx = setup(t, { manifest: { manifestRev: A } });
  const alt = mkdtempSync(join(tmpdir(), 'lore-branch-manifest-'));
  t.after(() => rmSync(alt, { recursive: true, force: true }));
  writeManifest(alt, {});
  const r = runScript([...base(ctx), '-Manifest', join(alt, 'lore-manifest.json')], envFor(ctx));
  assert.equal(r.code, 0, r.out);
  assert.match(r.out, new RegExp(`Verified 2 assets at revision ${B}`));
  assert.match(callsLog(ctx), new RegExp(`^sync ${B} --repository .* reset=1$`, 'm'));
});

test('Windows-lane agents: an issue wake syncs to the work branch\'s manifest, with the number passed through env (#188)', () => {
  const { step } = manifestStep();
  assert.match(step, /SUBJECT_NUMBER: \$\{\{ matrix\.wake\.subject\.number \}\}/);
  assert.match(step, /refs\/remotes\/origin\/factory\/issue-\$\(\$env:SUBJECT_NUMBER\):lore-manifest\.json/);
  assert.match(step, /\$manifest = \$branchManifest/);
  assert.match(loreStep().step, /\$lore\['Manifest'\] = \$env:LORE_MANIFEST/, 'the sync reads the path the manifest step chose');
  assert.match(loreStep().step, /LORE_MANIFEST: \$\{\{ steps\.manifest\.outputs\.path \}\}/);
  assert.doesNotMatch(step, /\$\{\{\s*github\.event/, 'no event text is interpolated into the script');
});

test('sync: a -Manifest that does not exist fails under -Require and does not fall back to the checkout\'s manifest (#188)', { skip: shimSkip, timeout: 300000 }, (t) => {
  const ctx = setup(t, { manifest: { manifestRev: A } });
  const missing = join(ctx.checkout, 'no-such-manifest.json');
  const r = runScript([...base(ctx), '-Require', '-Manifest', missing], envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, /lore-manifest\.json is missing/);
  assert.equal(callsLog(ctx), '', 'nothing is synced from the checkout manifest');
});

test('Windows-lane agents: the branch manifest is only used for issue wakes and only when it was read, else main\'s manifest stands (#188)', () => {
  const { step } = manifestStep();
  assert.match(step, /\$env:SUBJECT_TYPE -eq 'issue'/);
  assert.match(step, /SUBJECT_NUMBER -match '\^\[0-9\]\+\$'/, 'the number is validated as digits');
  assert.match(step, /\$LASTEXITCODE -eq 0[^\n]*Length -gt 0\)\s*\{\s*\$manifest = \$branchManifest/, 'the manifest is set only after a successful, non-empty read');
  assert.match(step, /"path=\$manifest" >> \$env:GITHUB_OUTPUT/, 'the chosen path is passed to the next steps');
});

test('preflight order (#198): the manifest is resolved before the Lore sync, and the sync before the Lore validation', () => {
  const m = manifestStep();
  const l = loreStep();
  const wf = m.wf;
  const validateAt = wf.indexOf('- name: Validate Lore');
  assert.ok(m.start > 0 && l.start > m.start && validateAt > l.start, 'Resolve manifest < Lore content < Validate Lore');
  assert.ok(wf.indexOf('- name: Resolve manifest') < wf.indexOf('- name: Lore content'));
});

test('the Lore sync failure is classified from its own line, before the agent starts (#198)', () => {
  const { step } = loreStep();
  assert.match(step, /node factory\/cli\.mjs infra --log \$log --out out/, 'the failed sync is classified from its log');
  assert.match(step, /exit \$code/, 'a failed sync exits non-zero, before Mark start');
});

test('a mirror missing 3 of 10 manifest paths is synced forward and the validate stage passes (#198)', { skip: shimSkip, timeout: 600000 }, (t) => {
  const paths = Array.from({ length: 10 }, (_, i) => `Content/Maps/Course/Asset_${i}.uasset`);
  const oldBody = (p) => `old ${p}`;
  const newBody = (p) => `new ${p}`;
  // No manifest from setup(): this test writes the checkout's manifest itself, naming 10 assets at B.
  const ctx = setup(t, { manifest: null, remoteNoContent: true, wsContent: false });
  writeFiles(join(ctx.remote, A), Object.fromEntries(paths.map((p) => [p, oldBody(p)])));
  writeFiles(join(ctx.remote, B), Object.fromEntries(paths.map((p) => [p, newBody(p)])));
  // The mirror is at A with the first 7 paths only: 3 of the 10 are missing.
  writeFiles(ctx.ws, Object.fromEntries(paths.slice(0, 7).map((p) => [p, oldBody(p)])));
  const manifestPath = join(ctx.checkout, 'lore-manifest.json');
  writeFileSync(manifestPath, JSON.stringify({
    schema: 1,
    lore_revision: B,
    assets: paths.map((path) => ({ path, sha256: sha(newBody(path)), lore_revision: B })),
  }, null, 2));

  const validate = () => {
    const r = spawnSync('pwsh', ['-NoProfile', '-File', join(root, 'scripts/setup/run-preflight.ps1'),
      '-OutFile', join(ctx.dir, 'validate.txt'), '-WorkRoot', ctx.checkout, '-Stage', 'validate', '-Manifest', manifestPath],
    { env: envFor(ctx, { SKID_LORE_WORKSPACE: ctx.ws }), encoding: 'utf8', timeout: 240000 });
    return { code: r.status, out: `${r.stdout ?? ''}${r.stderr ?? ''}` };
  };

  // Before the sync: the validate stage fails on the 3 missing paths.
  const before = validate();
  assert.equal(before.code, 2, before.out);
  assert.match(before.out, /CHECK lore fail .*3 of 10 manifest asset\(s\) are missing/);

  // The sync moves the mirror forward to the manifest's revision and copies all 10 paths.
  const synced = runScript([...base(ctx), '-Manifest', manifestPath], envFor(ctx));
  assert.equal(synced.code, 0, synced.out);
  assert.match(synced.out, new RegExp(`Verified 10 assets at revision ${B}`));
  assert.match(callsLog(ctx), new RegExp(`^sync ${B} --repository .* reset=1$`, 'm'));

  // After the sync: the validate stage passes, so the run proceeds.
  const after = validate();
  assert.equal(after.code, 0, after.out);
  assert.match(after.out, /CHECK lore ok Lore workspace present with all 10 manifest asset\(s\)/);
});

test('sync: a failed sync prints one "lore sync failed: wanted <rev> found <rev>" line that the factory classifies (#198)', { skip: shimSkip, timeout: 300000 }, (t) => {
  // The remote has no revision C, so the sync fails with the workspace still at A.
  const ctx = setup(t, { manifest: { manifestRev: C } });
  const r = runScript(base(ctx), envFor(ctx));
  assert.equal(r.code, 1, r.out);
  assert.match(r.out, new RegExp(`lore sync failed: wanted ${C} found ${A}\\.`));
});
