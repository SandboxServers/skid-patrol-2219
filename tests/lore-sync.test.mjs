import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { delimiter, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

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

// ---- Wiring (source assertions, run everywhere) ----

test('runtime CI makes Lore content mandatory', () => {
  assert.match(read('.github/workflows/factory-ci.yml'), /run: pwsh -NoProfile -File scripts\/lore\/sync-content\.ps1 -Require/);
  assert.match(read('.github/workflows/release.yml'), /sync-content\.ps1 -Require/);
});

test('Windows-lane agents: strict for the four that build or run the game, others unchanged', () => {
  const wf = read('.github/workflows/factory.yml');
  assert.ok(wf.includes('LORE_REQUIRE: ${{ contains(fromJSON(\'["content-builder","verify","perf-sentinel","test-engineer"]\'), matrix.wake.agent) }}'), 'LORE_REQUIRE expression');
  assert.ok(wf.includes('$lore += \'-Require\''), 'the flag is passed only when LORE_REQUIRE is true');
  assert.ok(wf.includes('& "$env:GITHUB_WORKSPACE/scripts/lore/sync-content.ps1" @lore'), 'the script runs from the checkout');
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
