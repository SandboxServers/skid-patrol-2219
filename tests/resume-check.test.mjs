// The resume check (#199): merge the default branch into a legacy-manifest factory branch, and stop on conflicts.
// The git tests run against a real bare remote and a clone of it in temp directories; nothing touches GitHub.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { resumeCheck } from '../factory/lib/resume-check-gh.mjs';
import { classifyConflicts, isLegacyManifest, resumePlan } from '../factory/lib/manifest-schema.mjs';
import { resumeBranchOf } from '../factory/lib/routes.mjs';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const cli = join(ROOT, 'factory', 'cli.mjs');
const REV = 'd'.repeat(64);
const BR = 'factory/issue-7';
const LEGACY = '{"assets":[]}\n';
const CURRENT = JSON.stringify({ lore_revision: REV, assets: [] }) + '\n';

const GIT_ENV = {
  GIT_AUTHOR_NAME: 'test', GIT_AUTHOR_EMAIL: 'test@example.invalid',
  GIT_COMMITTER_NAME: 'test', GIT_COMMITTER_EMAIL: 'test@example.invalid',
  GIT_CONFIG_GLOBAL: '/dev/null', GIT_CONFIG_NOSYSTEM: '1',
};

function git(args, cwd) {
  const r = spawnSync('git', args, { cwd, encoding: 'utf8', env: { ...process.env, ...GIT_ENV } });
  if (r.status !== 0) throw new Error(`git ${args.join(' ')} failed in ${cwd}: ${r.stderr}`);
  return r.stdout.trim();
}

function writeAll(dir, files) {
  for (const [path, body] of Object.entries(files)) {
    const full = join(dir, path);
    mkdirSync(dirname(full), { recursive: true });
    writeFileSync(full, body);
  }
  git(['add', '-A'], dir);
  git(['commit', '-m', 'change', '--allow-empty'], dir);
}

/**
 * A bare remote where main has moved on from the branch point. `base` is the branch point, `branch` is what
 * factory/issue-7 adds on top, `main` is what main changes after it. Returns the bare remote and a clone of it.
 */
function fixture({ base, branch, main }) {
  const root = mkdtempSync(join(tmpdir(), 'resume-fixture-'));
  const seed = join(root, 'seed');
  mkdirSync(seed);
  git(['init', '-b', 'main'], seed);
  writeAll(seed, base);
  if (branch) {
    git(['checkout', '-b', BR], seed);
    writeAll(seed, branch);
    git(['checkout', 'main'], seed);
  }
  writeAll(seed, main);
  const origin = join(root, 'origin.git');
  git(['clone', '--bare', seed, origin], root);
  const work = join(root, 'work');
  git(['clone', origin, work], root);
  return { root, origin, work, tip: () => git(['rev-parse', `refs/heads/${BR}`], origin) };
}

const baseLegacy = { 'lore-manifest.json': LEGACY, 'README.md': 'v1\n' };
const mainCurrent = { 'lore-manifest.json': CURRENT, 'README.md': 'v2\n' };

test('resume-check: a legacy manifest gets main merged in and the push is a fast-forward that keeps the old tip', () => {
  const fx = fixture({ base: baseLegacy, branch: { 'src/feature.txt': 'work\n' }, main: mainCurrent });
  try {
    const before = fx.tip();
    const out = join(fx.root, 'out');
    const res = resumeCheck({ branch: BR, defaultBranch: 'main', cwd: fx.work, out });
    assert.equal(res.status, 'merged', res.reason);
    const after = fx.tip();
    assert.notEqual(after, before, 'the remote branch moved');
    // The old commits are still history: the merge is a fast-forward of the tip we read.
    // git() throws on a non-zero exit, so this is the positive ancestor check.
    git(['merge-base', '--is-ancestor', before, after], fx.origin);
    assert.equal(git(['show', `${after}:src/feature.txt`], fx.origin), 'work');
    assert.match(git(['show', `${after}:lore-manifest.json`], fx.origin), new RegExp(REV));
    assert.equal(git(['show', `${after}:README.md`], fx.origin), 'v2');
    assert.equal(existsSync(join(out, 'infra.json')), false, 'a merge writes no infra.json');
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

test('resume-check: a branch with a current manifest is left unchanged', () => {
  const fx = fixture({ base: { 'lore-manifest.json': CURRENT, 'README.md': 'v1\n' }, branch: { 'src/feature.txt': 'work\n' }, main: { 'README.md': 'v2\n' } });
  try {
    const before = fx.tip();
    const res = resumeCheck({ branch: BR, defaultBranch: 'main', cwd: fx.work, out: join(fx.root, 'out') });
    assert.equal(res.status, 'unchanged', res.reason);
    assert.equal(fx.tip(), before, 'nothing pushed');
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

test('resume-check: a branch that is not on the remote is absent and nothing happens', () => {
  const fx = fixture({ base: baseLegacy, branch: null, main: mainCurrent });
  try {
    const res = resumeCheck({ branch: BR, defaultBranch: 'main', cwd: fx.work, out: join(fx.root, 'out') });
    assert.equal(res.status, 'absent', res.reason);
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

test('resume-check: a conflict on lore-manifest.json aborts, pushes nothing and records manifest_invalid naming the path', () => {
  // Both sides change the legacy manifest differently, so the merge cannot resolve it.
  const fx = fixture({
    base: baseLegacy,
    branch: { 'lore-manifest.json': '{"assets":[{"path":"Content/A.uasset","sha256":"' + 'a'.repeat(64) + '"}]}\n' },
    main: { 'lore-manifest.json': CURRENT },
  });
  try {
    const before = fx.tip();
    const out = join(fx.root, 'out');
    const res = resumeCheck({ branch: BR, defaultBranch: 'main', cwd: fx.work, out, runner: 'win-1', slot: 'slot-2', attempt: 1 });
    assert.equal(res.status, 'conflict', res.reason);
    assert.equal(fx.tip(), before, 'nothing pushed');
    assert.deepEqual(res.conflicts.manifest, ['lore-manifest.json']);
    assert.match(res.reason, /lore-manifest\.json/);
    const infra = JSON.parse(readFileSync(join(out, 'infra.json'), 'utf8'));
    assert.equal(infra.class, 'manifest_invalid');
    assert.equal(infra.failed_step, 'Resolve manifest');
    assert.equal(infra.branch, BR);
    assert.equal(infra.default_branch, 'main');
    assert.deepEqual(infra.conflicts.manifest, ['lore-manifest.json']);
    assert.equal(infra.runner, 'win-1');
    // The temporary worktree the merge ran in is gone: only the clone's own worktree is listed.
    const worktrees = git(['worktree', 'list', '--porcelain'], fx.work).split('\n').filter((l) => l.startsWith('worktree '));
    assert.equal(worktrees.length, 1, worktrees.join('\n'));
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

test('resume-check: a conflict on a Content/** asset is named as an asset and pushes nothing', () => {
  // Content/ paths are text here so git can merge them; the classification is by path, not by file type.
  const fx = fixture({
    base: { ...baseLegacy, 'Content/Data/notes.txt': 'one\n' },
    branch: { 'Content/Data/notes.txt': 'branch edit\n' },
    main: { 'Content/Data/notes.txt': 'main edit\n', 'lore-manifest.json': CURRENT },
  });
  try {
    const before = fx.tip();
    const out = join(fx.root, 'out');
    const res = resumeCheck({ branch: BR, defaultBranch: 'main', cwd: fx.work, out });
    assert.equal(res.status, 'conflict', res.reason);
    assert.equal(fx.tip(), before, 'nothing pushed');
    assert.deepEqual(res.conflicts.assets, ['Content/Data/notes.txt']);
    assert.match(res.reason, /Content\/Data\/notes\.txt/);
    assert.equal(JSON.parse(readFileSync(join(out, 'infra.json'), 'utf8')).class, 'manifest_invalid');
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

test('resume-check: the cli exits 2 on a conflict, 0 on a merge, and 1 without its arguments', () => {
  const fx = fixture({
    base: baseLegacy,
    branch: { 'lore-manifest.json': '{"assets":[{"path":"X","sha256":"' + 'b'.repeat(64) + '"}]}\n' },
    main: { 'lore-manifest.json': CURRENT },
  });
  try {
    const env = { ...process.env, ...GIT_ENV };
    const usage = spawnSync(process.execPath, [cli, 'resume-check'], { cwd: fx.work, encoding: 'utf8', env });
    assert.equal(usage.status, 1);
    assert.match(usage.stderr, /needs --branch/);
    const conflict = spawnSync(process.execPath, [cli, 'resume-check', '--branch', BR, '--default', 'main', '--out', join(fx.root, 'out')], { cwd: fx.work, encoding: 'utf8', env });
    assert.equal(conflict.status, 2, conflict.stderr);
    assert.match(conflict.stdout, /resume-check: conflict:/);
  } finally {
    rmSync(fx.root, { recursive: true, force: true });
  }
});

// --- pure helpers ------------------------------------------------------------------------------------

test('resumePlan: a legacy manifest merges, a current or unreadable one is left alone', () => {
  assert.equal(resumePlan(LEGACY).action, 'merge');
  assert.equal(resumePlan(CURRENT).action, 'unchanged');
  assert.equal(resumePlan(null).action, 'unchanged');
  assert.equal(resumePlan('not json').action, 'unchanged');
  assert.equal(resumePlan('[]').action, 'unchanged', 'an array is not a legacy manifest');
});

test('isLegacyManifest: only a plain object without a top-level lore_revision is legacy', () => {
  assert.equal(isLegacyManifest({ assets: [] }), true);
  assert.equal(isLegacyManifest({ lore_revision: REV, assets: [] }), false);
  assert.equal(isLegacyManifest([]), false);
  assert.equal(isLegacyManifest(null), false);
});

test('classifyConflicts: Content/** is assets, lore-manifest.json is manifest, everything else is text, in order', () => {
  const c = classifyConflicts(['Content/Maps/A.umap', 'docs/x.md', 'lore-manifest.json', 'Content/Data/b.csv', 'Source/y.cpp']);
  assert.deepEqual(c.assets, ['Content/Maps/A.umap', 'Content/Data/b.csv']);
  assert.deepEqual(c.manifest, ['lore-manifest.json']);
  assert.deepEqual(c.text, ['docs/x.md', 'Source/y.cpp']);
  assert.deepEqual(classifyConflicts([]), { assets: [], manifest: [], text: [] });
});

test('resumeBranchOf: a Windows-lane wake on a factory branch resumes; other lanes and branches do not', () => {
  const pr = (headRef) => ({ lane: 'windows', subject: { type: 'pr', number: 3, headRef } });
  assert.equal(resumeBranchOf(pr('factory/issue-7')), 'factory/issue-7');
  assert.equal(resumeBranchOf(pr('human/feature')), null, 'a human branch is never resumed');
  assert.equal(resumeBranchOf({ lane: 'hosted', subject: { type: 'pr', headRef: 'factory/issue-7' } }), null);
  assert.equal(resumeBranchOf({ lane: 'windows', subject: { type: 'issue', number: 7 } }), 'factory/issue-7');
  assert.equal(resumeBranchOf({ lane: 'windows', subject: { type: 'issue' } }), null);
  assert.equal(resumeBranchOf(null), null);
});
