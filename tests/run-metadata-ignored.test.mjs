import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, cpSync, mkdirSync, writeFileSync, existsSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { dirname, join } from 'node:path';
import { refusePath, runMetadataPaths } from '../factory/lib/checkpoint.mjs';
import { pushPlan } from '../factory/lib/effects.mjs';
import { DOCS_BRANCH, DOCS_WATERMARK } from '../factory/lib/config.mjs';

// Run records (out/) and raw transcripts (transcript/) are git-ignored, and a branch that commits them anyway is
// refused twice: when the bundle is cut, and again by the trusted push step on the branch it fetched.

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const BRANCH = 'factory/issue-177';
const GIT_ID = ['-c', 'user.name=t', '-c', 'user.email=t@t'];
const META = /^(out|transcript)(\/|$)/;

const git = (cwd, ...args) => spawnSync('git', [...GIT_ID, ...args], { cwd, encoding: 'utf8' });
function must(cwd, ...args) {
  const r = git(cwd, ...args);
  assert.equal(r.status, 0, `git ${args.join(' ')}: ${r.stderr}`);
  return r.stdout;
}
const put = (dir, f, body = 'x\n') => {
  mkdirSync(dirname(join(dir, f)), { recursive: true });
  writeFileSync(join(dir, f), body);
};
const remoteHas = (bare, branch) => git(bare, 'rev-parse', '-q', '--verify', `refs/heads/${branch}`).status === 0;

/**
 * A scratch clone: its own copy of factory/ and of the real .gitignore, a main that origin/main points at, and a
 * bare `origin` to push into. `build(dir)` shapes the branches. Both directories are removed afterwards.
 */
async function withScratch(build, check) {
  const dir = mkdtempSync(join(tmpdir(), 'run-meta-'));
  const bare = mkdtempSync(join(tmpdir(), 'run-meta-origin-'));
  try {
    cpSync(join(ROOT, 'factory'), join(dir, 'factory'), { recursive: true });
    cpSync(join(ROOT, '.gitignore'), join(dir, '.gitignore'));
    put(dir, 'Source/x.cpp');
    must(bare, 'init', '-q', '--bare');
    must(dir, 'init', '-q', '-b', 'main');
    must(dir, 'add', '-A');
    must(dir, 'commit', '-qm', 'base');
    must(dir, 'update-ref', 'refs/remotes/origin/main', 'HEAD');
    must(dir, 'remote', 'add', 'origin', bare);
    build(dir);
    return await check({ dir, bare });
  } finally {
    rmSync(dir, { recursive: true, force: true });
    rmSync(bare, { recursive: true, force: true });
  }
}

/** Cuts `branch` from main, writes `files`, and commits them: `forced` paths go in with git add -f, past the ignore rules. */
function branchWith(dir, branch, files, forced = []) {
  must(dir, 'checkout', '-qb', branch);
  for (const [f, body] of Object.entries(files)) put(dir, f, body);
  must(dir, 'add', '-A');
  for (const f of forced) {
    put(dir, f, '{}\n');
    must(dir, 'add', '-f', f);
  }
  must(dir, 'commit', '-qm', 'agent work');
  must(dir, 'checkout', '-q', 'main');
}

/** The bundle the trusted push step receives, built the way the factory builds it, without the bundle-time guard. */
function rawBundle(dir, branch) {
  must(dir, 'bundle', 'create', 'b.bundle', `refs/heads/${branch}`, '--not', 'refs/remotes/origin/main');
}

const branchFor = (agent) => (agent === 'docs-keeper' ? DOCS_BRANCH : BRANCH);

const AGENTS = [
  ['cpp-implementer', {}],
  ['story-writer', {}],
  ['content-builder', {}],
  ['review-fixer', { type: 'pr', number: 42, headRef: BRANCH, autofix: true }],
  ['nit-sweeper', {}],
  ['docs-keeper', {}],
];

// ---- refusePath and runMetadataPaths (pure) ----

test('refusePath: run metadata under out/ and transcript/ is refused, whatever the spelling', () => {
  for (const p of [
    'out/pins.json', 'out/wake.json', 'transcript/x', 'transcript/x.json', 'transcript/denials.json',
    'out\\pins.json', './out/pins.json', 'OUT/pins.json', 'out./pins.json',
  ]) {
    assert.match(refusePath(p) ?? '', /run metadata is committed/, p);
  }
});

test('refusePath: outbound/, docs/out/ and Source/out.cpp are not run metadata', () => {
  for (const p of ['outbound/x.txt', 'docs/out/x.md', 'Source/out.cpp', 'Source/SkidPatrolSkid/Private/Skid.cpp']) {
    assert.equal(refusePath(p), null, p);
  }
});

test('runMetadataPaths lists only the run-metadata paths, each once, as given', () => {
  assert.deepEqual(
    runMetadataPaths(['Source/a.cpp', 'out/pins.json', 'transcript/x.json', 'out/pins.json', 'outbound/y.txt']),
    ['out/pins.json', 'transcript/x.json'],
  );
  assert.deepEqual(runMetadataPaths(undefined), []);
});

// ---- the real repo ----

test('the real repo git-ignores out/ and transcript/ at the root', () => {
  for (const p of [
    'out/pins.json', 'out/wake.json', 'out/run.json', 'out/result.json', 'out/branch.bundle',
    'out/checkpoint/manifest.json', 'transcript/denials.json',
  ]) {
    assert.equal(git(ROOT, 'check-ignore', '-q', p).status, 0, `${p} should be ignored`);
  }
});

test('the real repo does not ignore lookalike paths', () => {
  for (const p of ['outbound/x.txt', 'docs/out/x.md', 'Source/out.cpp']) {
    assert.equal(git(ROOT, 'check-ignore', '-q', p).status, 1, `${p} should not be ignored`);
  }
});

test('no run metadata is tracked in the real repo', () => {
  assert.equal(must(ROOT, 'ls-files', 'out', 'transcript').trim(), '');
});

test('docs/factory.md says out/ and transcript/ are git-ignored and refused if committed', () => {
  const doc = readFileSync(join(ROOT, 'docs/factory.md'), 'utf8');
  assert.match(doc, /`out\/`[^\n]*git-ignored/);
  assert.match(doc, /`transcript\/`/);
  assert.match(doc, /refuses? /);
});

// ---- git add -A in a scratch repo ----

test('git add -A with this .gitignore keeps run metadata out of status and the index', () => {
  const dir = mkdtempSync(join(tmpdir(), 'run-meta-add-'));
  try {
    cpSync(join(ROOT, '.gitignore'), join(dir, '.gitignore'));
    must(dir, 'init', '-q', '-b', 'main');
    for (const f of ['out/pins.json', 'out/wake.json', 'transcript/denials.json']) put(dir, f, '{}\n');
    for (const f of ['outbound/x.txt', 'docs/out/x.md', 'Source/out.cpp']) put(dir, f);
    must(dir, 'add', '-A');
    const status = must(dir, 'status', '--porcelain').split('\n').filter(Boolean).map((l) => l.slice(3));
    const staged = must(dir, 'diff', '--cached', '--name-only').split('\n').filter(Boolean);
    assert.deepEqual(status.filter((p) => META.test(p)), []);
    assert.deepEqual(staged.filter((p) => META.test(p)), []);
    for (const p of ['outbound/x.txt', 'docs/out/x.md', 'Source/out.cpp']) assert.ok(staged.includes(p), `${p} should be staged`);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

// ---- cmdBundle: the bundle-time refusal, for every agent that pushes ----

for (const [agent, subject] of AGENTS) {
  test(`cli bundle ${agent}: a branch that force-adds out/pins.json is refused; no bundle is written`, async () => {
    await withScratch((dir) => branchWith(dir, branchFor(agent), {}, ['out/pins.json']), ({ dir }) => {
      writeFileSync(join(dir, 'result.json'), JSON.stringify({ status: 'ready', branch: branchFor(agent), title: 't', body_markdown: 'b', watermark_to: 'x' }));
      const r = spawnSync('node', [
        join(dir, 'factory', 'cli.mjs'), 'bundle', '--agent', agent,
        '--wake', JSON.stringify({ agent, subject }), '--result', 'result.json', '--out', 'b.bundle',
      ], { cwd: dir, encoding: 'utf8' });
      assert.notEqual(r.status, 0, r.stdout);
      assert.match(r.stderr, /run metadata is committed: out\/pins\.json/);
      assert.equal(existsSync(join(dir, 'b.bundle')), false, 'no bundle written');
    });
  });
}

test('cli bundle cpp-implementer: a clean branch still bundles', async () => {
  await withScratch((dir) => branchWith(dir, BRANCH, { 'Source/y.cpp': 'y\n' }), ({ dir }) => {
    writeFileSync(join(dir, 'result.json'), JSON.stringify({ status: 'ready', branch: BRANCH, title: 't', body_markdown: 'b' }));
    const r = spawnSync('node', [
      join(dir, 'factory', 'cli.mjs'), 'bundle', '--agent', 'cpp-implementer',
      '--wake', JSON.stringify({ agent: 'cpp-implementer', subject: {} }), '--result', 'result.json', '--out', 'b.bundle',
    ], { cwd: dir, encoding: 'utf8' });
    assert.equal(r.status, 0, r.stderr);
    assert.equal(existsSync(join(dir, 'b.bundle')), true, 'bundle written');
  });
});

// ---- pushBundle: the push-time refusal, on the branch fetched from the bundle ----

async function pushOf(dir, agent, subject, result, gh = null) {
  const cli = await import(pathToFileURL(join(dir, 'factory', 'cli.mjs')).href);
  const plan = pushPlan(agent, result, subject);
  return cli.pushBundle({ bundle: join(dir, 'b.bundle'), plan, agent, result, subject, gh });
}

const implResult = (branch = BRANCH) => ({ status: 'ready', branch, title: 't', body_markdown: 'b' });

for (const path of ['out/wake.json', 'transcript/x.json', 'out/pins.json']) {
  test(`pushBundle cpp-implementer: a branch carrying ${path} is refused before any push`, async () => {
    await withScratch((dir) => branchWith(dir, BRANCH, {}, [path]), async ({ dir, bare }) => {
      rawBundle(dir, BRANCH);
      await assert.rejects(pushOf(dir, 'cpp-implementer', {}, implResult()), (e) => {
        assert.ok(e.message.includes(`run metadata is committed: ${path}`), e.message);
        return true;
      });
      assert.equal(remoteHas(bare, BRANCH), false, 'nothing reached origin');
    });
  });
}

test('pushBundle cpp-implementer: a clean branch is pushed to origin', async () => {
  await withScratch((dir) => branchWith(dir, BRANCH, { 'Source/y.cpp': 'y\n' }), async ({ dir, bare }) => {
    rawBundle(dir, BRANCH);
    const sha = await pushOf(dir, 'cpp-implementer', {}, implResult());
    assert.match(sha, /^[0-9a-f]{40}$/);
    assert.equal(remoteHas(bare, BRANCH), true);
  });
});

test('pushBundle review-fixer: a run-metadata branch is refused for an autofix pull request too', async () => {
  const subject = { type: 'pr', number: 42, headRef: BRANCH, autofix: true };
  await withScratch((dir) => branchWith(dir, BRANCH, {}, ['out/pins.json']), async ({ dir, bare }) => {
    rawBundle(dir, BRANCH);
    await assert.rejects(pushOf(dir, 'review-fixer', subject, implResult()), /run metadata is committed: out\/pins\.json/);
    assert.equal(remoteHas(bare, BRANCH), false);
  });
});

// docs-keeper's push also asks GitHub whether a docs pull request is open. The stub says none is, and the owner
// is set so the read is attempted.
async function withOwner(fn) {
  const prev = process.env.GITHUB_REPOSITORY;
  process.env.GITHUB_REPOSITORY = 'SandboxServers/skid-patrol-2219';
  try { return await fn(); } finally {
    if (prev === undefined) delete process.env.GITHUB_REPOSITORY;
    else process.env.GITHUB_REPOSITORY = prev;
  }
}
const noOpenDocsPr = { req: async () => [] };

test('pushBundle docs-keeper: a docs-only branch with the watermark is still pushed', async () => {
  await withOwner(() => withScratch((dir) => {
    const sha = must(dir, 'rev-parse', 'HEAD').trim();
    branchWith(dir, DOCS_BRANCH, { 'docs/factory.md': 'Docs.\n', [DOCS_WATERMARK]: `${sha}\n` });
  }, async ({ dir, bare }) => {
    rawBundle(dir, DOCS_BRANCH);
    const sha = must(dir, 'rev-parse', 'refs/remotes/origin/main').trim();
    const result = { status: 'ready', branch: DOCS_BRANCH, title: 'Docs', body_markdown: 'b', watermark_from: sha, watermark_to: sha, first_run: false, code_prs: 5, fixes: [], open_questions: [] };
    const out = await pushOf(dir, 'docs-keeper', {}, result, noOpenDocsPr);
    assert.match(out, /^[0-9a-f]{40}$/);
    assert.equal(remoteHas(bare, DOCS_BRANCH), true);
  }));
});

test('pushBundle docs-keeper: a docs branch with a real change and out/pins.json is refused whole, not stripped', async () => {
  await withOwner(() => withScratch((dir) => {
    const sha = must(dir, 'rev-parse', 'HEAD').trim();
    branchWith(dir, DOCS_BRANCH, { 'docs/factory.md': 'Docs.\n', 'Source/y.cpp': 'y\n', [DOCS_WATERMARK]: `${sha}\n` }, ['out/pins.json']);
  }, async ({ dir, bare }) => {
    rawBundle(dir, DOCS_BRANCH);
    const sha = must(dir, 'rev-parse', 'refs/remotes/origin/main').trim();
    const result = { status: 'ready', branch: DOCS_BRANCH, title: 'Docs', body_markdown: 'b', watermark_from: sha, watermark_to: sha, first_run: false, code_prs: 5, fixes: [], open_questions: [] };
    await assert.rejects(pushOf(dir, 'docs-keeper', {}, result, noOpenDocsPr), /run metadata is committed: out\/pins\.json/);
    assert.equal(remoteHas(bare, DOCS_BRANCH), false, 'the whole batch is refused, nothing reaches origin');
  }));
});
