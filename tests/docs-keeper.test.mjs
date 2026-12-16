import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, mkdtempSync, cpSync, mkdirSync, writeFileSync, existsSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { tmpdir } from 'node:os';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import {
  parseWatermark, isDocsOnlyPath, isCodePr, docsPathViolations, watermarkProblem, watermarkAgeDays,
  firstRunBase, resolveDocsBase, docsTrigger, docsHintApplies,
} from '../factory/lib/docs.mjs';
import { planEffects, pushPlan } from '../factory/lib/effects.mjs';
import { validate } from '../factory/lib/validate.mjs';
import { DOCS_BRANCH, DOCS_WATERMARK, DOCS_PR_THRESHOLD, DOCS_MAX_AGE_DAYS, DOCS_FIRST_RUN_DAYS } from '../factory/lib/config.mjs';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const SHA = '7633c7b06f89e8dae32017429d14496de2f1f36f';
const SHA2 = '0123456789abcdef0123456789abcdef01234567';
const NOW = new Date('2026-12-15T12:00:00Z');
const daysAgo = (d) => new Date(NOW.getTime() - d * 86400000).toISOString();
const readJson = (rel) => JSON.parse(readFileSync(join(ROOT, rel), 'utf8'));

test('the docs batch constants match the brief', () => {
  assert.equal(DOCS_BRANCH, 'factory/docs');
  assert.equal(DOCS_WATERMARK, 'docs/.docs-watermark');
  assert.equal(DOCS_PR_THRESHOLD, 5);
  assert.equal(DOCS_MAX_AGE_DAYS, 7);
  assert.equal(DOCS_FIRST_RUN_DAYS, 14);
});

test('parseWatermark accepts one full lowercase SHA with an optional newline', () => {
  assert.equal(parseWatermark(`${SHA}\n`), SHA);
  assert.equal(parseWatermark(SHA), SHA);
  assert.equal(parseWatermark(`${SHA}\n\n`), null);
  assert.equal(parseWatermark(`${SHA}\nextra`), null);
  assert.equal(parseWatermark(SHA.toUpperCase()), null);
  assert.equal(parseWatermark(SHA.slice(0, 39)), null);
  assert.equal(parseWatermark(''), null);
  assert.equal(parseWatermark(null), null);
  assert.equal(parseWatermark(undefined), null);
});

test('isDocsOnlyPath: docs/, CLAUDE.md and the watermark are docs paths; everything else is code', () => {
  assert.equal(isDocsOnlyPath('docs/factory.md'), true);
  assert.equal(isDocsOnlyPath('docs/design/README.md'), true);
  assert.equal(isDocsOnlyPath('CLAUDE.md'), true);
  assert.equal(isDocsOnlyPath(DOCS_WATERMARK), true);
  assert.equal(isDocsOnlyPath('Source/SkidPatrolSkid/Private/Skid.cpp'), false);
  assert.equal(isDocsOnlyPath('factory/lib/effects.mjs'), false);
  assert.equal(isDocsOnlyPath('README.md'), false);
  assert.equal(isDocsOnlyPath('docsfoo/x.md'), false);
});

test('isCodePr: a pull request is code when it touches any path outside the docs batch', () => {
  assert.equal(isCodePr(['docs/factory.md', 'CLAUDE.md', DOCS_WATERMARK]), false);
  assert.equal(isCodePr(['docs/factory.md', 'factory/lib/config.mjs']), true);
  assert.equal(isCodePr(['Content/Data/Story/missions.csv']), true);
  assert.equal(isCodePr([]), false);
  assert.equal(isCodePr(undefined), false);
});

test('docsPathViolations: docs/, CLAUDE.md and the watermark pass; code, story, binaries and escapes are refused', () => {
  assert.deepEqual(docsPathViolations(['docs/factory.md', 'docs/img/factory-internals.svg', 'CLAUDE.md', DOCS_WATERMARK]), []);
  assert.deepEqual(docsPathViolations(['Source/SkidPatrol/Private/Game.cpp']), ['Source/SkidPatrol/Private/Game.cpp']);
  assert.deepEqual(docsPathViolations(['factory/cli.mjs']), ['factory/cli.mjs']);
  // Story data and the story-side docs folders are refused even under docs/ or in the tree.
  assert.deepEqual(docsPathViolations(['Content/Data/Story/missions.csv']), ['Content/Data/Story/missions.csv']);
  assert.deepEqual(docsPathViolations(['docs/story/e1m01.md']), ['docs/story/e1m01.md']);
  assert.deepEqual(docsPathViolations(['docs/art-briefs/ship.md']), ['docs/art-briefs/ship.md']);
  assert.deepEqual(docsPathViolations(['docs/originality/denylist.json']), ['docs/originality/denylist.json']);
  // Binaries are refused, including Unreal assets and art under docs/.
  for (const f of ['docs/design/img/map.png', 'docs/diagram.PDF', 'Content/Maps/Port.umap', 'Content/Art/Hull.uasset', 'docs/audio/theme.wav']) {
    assert.deepEqual(docsPathViolations([f]), [f], f);
  }
  // Paths that escape the tree, are absolute, use backslashes, or are empty are refused.
  for (const f of ['docs/../factory/cli.mjs', '../etc/passwd', '/docs/x.md', 'docs\\x.md', '']) {
    assert.equal(docsPathViolations([f]).length, 1, JSON.stringify(f));
  }
  assert.deepEqual(docsPathViolations(['docs/a.md', 'docs/a.md', 'x.js', 'x.js']), ['x.js']);
});

test('watermarkProblem: the file must hold exactly the SHA the run documented up to', () => {
  assert.equal(watermarkProblem(`${SHA}\n`, SHA), null);
  assert.match(watermarkProblem(`${SHA2}\n`, SHA), /not the diffed main SHA/);
  assert.match(watermarkProblem(null, SHA), /missing/);
  assert.match(watermarkProblem('not a sha\n', SHA), /40-character/);
  assert.match(watermarkProblem(`${SHA}\n`, 'short'), /no valid watermark SHA/);
  assert.match(watermarkProblem(`${SHA}\n`, undefined), /no valid watermark SHA/);
});

test('watermarkAgeDays: whole and fractional days between an ISO date and now, null when unparseable', () => {
  assert.equal(watermarkAgeDays(daysAgo(2), NOW), 2);
  assert.equal(watermarkAgeDays(daysAgo(0), NOW), 0);
  assert.equal(watermarkAgeDays('not a date', NOW), null);
  assert.equal(watermarkAgeDays(undefined, NOW), null);
});

test('firstRunBase: the newest merged pull request within 14 days, with a valid merge SHA', () => {
  const mergedPrs = [
    { number: 10, mergedAt: daysAgo(3), mergeCommitSha: SHA },
    { number: 12, mergedAt: daysAgo(1), mergeCommitSha: SHA2 },
    { number: 14, mergedAt: daysAgo(20), mergeCommitSha: SHA },
  ];
  const base = firstRunBase({ mergedPrs, now: NOW });
  assert.equal(base.number, 12);
  assert.equal(base.sha, SHA2);
  // Nothing inside the window, or no valid merge SHA: no base.
  assert.equal(firstRunBase({ mergedPrs: [{ number: 14, mergedAt: daysAgo(20), mergeCommitSha: SHA }], now: NOW }), null);
  assert.equal(firstRunBase({ mergedPrs: [{ number: 9, mergedAt: daysAgo(1), mergeCommitSha: 'nope' }], now: NOW }), null);
  assert.equal(firstRunBase({ mergedPrs: [], now: NOW }), null);
});

test('resolveDocsBase: a reachable watermark is the base; a missing, malformed or unreachable one takes the bounded first run, never the root', () => {
  assert.deepEqual(resolveDocsBase({ watermarkText: `${SHA}\n`, reachable: true, mergedPrs: [], now: NOW }).mode, 'watermark');
  assert.equal(resolveDocsBase({ watermarkText: `${SHA}\n`, reachable: true, now: NOW }).base, SHA);
  // Unreachable: the default is false, so the bounded path is the fallback.
  const mergedPrs = [{ number: 12, mergedAt: daysAgo(1), mergeCommitSha: SHA2 }];
  const unreachable = resolveDocsBase({ watermarkText: `${SHA}\n`, mergedPrs, now: NOW });
  assert.equal(unreachable.mode, 'first-run');
  assert.equal(unreachable.base, SHA2);
  assert.notEqual(unreachable.base, null);
  const malformed = resolveDocsBase({ watermarkText: 'garbage', mergedPrs, now: NOW });
  assert.equal(malformed.mode, 'first-run');
  assert.equal(malformed.base, SHA2);
  // No watermark and no recent merge: nothing to diff, and never a null base that means the root.
  const none = resolveDocsBase({ watermarkText: undefined, mergedPrs: [], now: NOW });
  assert.equal(none.mode, 'none');
  assert.equal(none.base, null);
});

test('docsTrigger: nothing changed does not wake; docs-only merges do not count as code', () => {
  assert.equal(docsTrigger({ mergedSince: [], ageDays: 0 }).wake, false);
  const docsOnly = [{ number: 1, files: ['docs/factory.md'] }, { number: 2, files: ['CLAUDE.md'] }];
  const r = docsTrigger({ mergedSince: docsOnly, ageDays: 30 });
  assert.equal(r.wake, false);
  assert.equal(r.codePrs, 0);
});

test('docsTrigger: the threshold wakes; the 7-day age wakes only once a code pull request has merged', () => {
  const code = (n) => ({ number: n, files: ['factory/lib/config.mjs'] });
  const four = [code(1), code(2), code(3), code(4)];
  assert.equal(docsTrigger({ mergedSince: four, ageDays: 2 }).wake, false);
  assert.equal(docsTrigger({ mergedSince: [...four, code(5)], ageDays: 2 }).wake, true);
  assert.equal(docsTrigger({ mergedSince: [code(1)], ageDays: 8 }).wake, true);
  // Age is inclusive: a watermark exactly 7 days old is stale, so weekly runs are not skipped.
  assert.equal(docsTrigger({ mergedSince: [code(1)], ageDays: 7 }).wake, true);
  assert.equal(docsTrigger({ mergedSince: [code(1)], ageDays: 6.9 }).wake, false);
  // A missing or malformed watermark is stale once a code pull request has merged.
  assert.equal(docsTrigger({ mergedSince: [code(1)], ageDays: 0, watermarkValid: false }).wake, true);
});

test('docsTrigger: a milestone change wakes even with no code pull requests; an open docs pull request blocks every wake', () => {
  assert.equal(docsTrigger({ mergedSince: [], milestoneChanged: true }).wake, true);
  const code = { number: 1, files: ['factory/lib/config.mjs'] };
  const blocked = docsTrigger({ mergedSince: [code, code, code, code, code], ageDays: 30, milestoneChanged: true, openDocsPr: 88 });
  assert.equal(blocked.wake, false);
  assert.match(blocked.reason, /#88/);
});

test('docsHintApplies: silent on docs-only changes, the docs branch, and changes that already touch docs', () => {
  assert.equal(docsHintApplies({ files: ['docs/factory.md'], headRef: 'feature/x' }), false);
  assert.equal(docsHintApplies({ files: ['factory/lib/config.mjs'], headRef: DOCS_BRANCH }), false);
  assert.equal(docsHintApplies({ files: ['factory/lib/config.mjs', 'docs/factory.md'], headRef: 'feature/x' }), false);
  assert.equal(docsHintApplies({ files: ['CLAUDE.md', 'factory/lib/config.mjs'], headRef: 'feature/x' }), false);
  assert.equal(docsHintApplies({ files: [], headRef: 'feature/x' }), false);
  assert.equal(docsHintApplies({ files: ['factory/lib/config.mjs'], headRef: 'feature/x' }), true);
});

const docsOut = (over = {}) => ({
  status: 'ready', branch: DOCS_BRANCH, title: 'Docs: catch up with 5 merged pull requests',
  body_markdown: 'Documented the factory and the trigger.',
  watermark_from: SHA, watermark_to: SHA2, first_run: false, code_prs: 5,
  fixes: [{ path: 'docs/factory.md', summary: 'Describe the docs batch.', caused_by_pr: 42 }],
  open_questions: [],
  ...over,
});
const docsCtx = (over = {}) => ({ hop: 1, round: 0, subject: {}, defaultBranch: 'main', openDocsPr: null, pushed: true, ...over });

test('planEffects docs-keeper: opens one pull request on factory/docs, with no issue to report on', () => {
  const fx = planEffects('docs-keeper', docsOut(), docsCtx());
  const pr = fx.find((e) => e.op === 'createPr');
  assert.ok(pr, 'a createPr effect');
  assert.equal(pr.head, DOCS_BRANCH);
  assert.equal(pr.base, 'main');
  assert.equal(pr.title, 'Docs: catch up with 5 merged pull requests');
  assert.equal(pr.issue, undefined);
  assert.match(pr.body, /Watermark:\*\* `7633c7b06f89`/);
  assert.match(pr.body, /`docs\/factory\.md`: Describe the docs batch\. \(from #42\)/);
  assert.match(pr.body, /Only a person merges/);
  assert.match(pr.body, /hop 1\/5/);
  assert.equal(fx.some((e) => e.op === 'comment' || e.op === 'addLabels'), false);
});

test('planEffects docs-keeper: a first run says it is bounded, and a watermark-only run says so', () => {
  const first = planEffects('docs-keeper', docsOut({ first_run: true, watermark_from: '', fixes: [] }), docsCtx());
  const body = first.find((e) => e.op === 'createPr').body;
  assert.match(body, /First run:\*\* there was no usable watermark/);
  assert.match(body, /not the repo root/);
  assert.match(body, /Watermark only/);
  assert.match(body, /Watermark:\*\* none/);
});

test('planEffects docs-keeper: one docs pull request at a time; a second run only notes it', () => {
  const fx = planEffects('docs-keeper', docsOut(), docsCtx({ openDocsPr: 88 }));
  assert.equal(fx.some((e) => e.op === 'createPr'), false);
  assert.equal(fx.length, 1);
  assert.equal(fx[0].op, 'note');
  assert.match(fx[0].message, /#88/);
});

test('planEffects docs-keeper: fails closed when the open-pull-request state is unknown', () => {
  assert.throws(() => planEffects('docs-keeper', docsOut(), docsCtx({ openDocsPr: undefined })), /state unknown/);
});

test('planEffects docs-keeper: a blocked run opens nothing; a ready run with no commits opens nothing', () => {
  const blocked = planEffects('docs-keeper', { ...docsOut(), status: 'blocked', branch: 'factory/docs' }, docsCtx());
  assert.equal(blocked.some((e) => e.op === 'createPr'), false);
  const nothing = planEffects('docs-keeper', docsOut(), docsCtx({ pushed: false }));
  assert.equal(nothing.some((e) => e.op === 'createPr'), false);
  assert.equal(nothing[0].op, 'note');
});

test('planEffects docs-keeper: refuses a ready run on any branch other than factory/docs', () => {
  assert.throws(() => planEffects('docs-keeper', docsOut({ branch: 'factory/other' }), docsCtx()), /is not factory\/docs/);
});

test('pushPlan docs-keeper: a ready run on factory/docs pushes that branch; anything else pushes nothing', () => {
  assert.deepEqual(pushPlan('docs-keeper', docsOut(), {}), { local: DOCS_BRANCH, remote: DOCS_BRANCH, newPrInto: null });
  assert.equal(pushPlan('docs-keeper', docsOut({ branch: 'factory/other' }), {}), null);
  assert.equal(pushPlan('docs-keeper', { ...docsOut(), status: 'blocked' }, {}), null);
});

test('the docs-keeper result schema accepts a real result and refuses stray or malformed fields', () => {
  const schema = readJson('factory/schemas/docs-keeper.json');
  assert.deepEqual(validate(schema, docsOut()), []);
  assert.deepEqual(validate(schema, docsOut({ watermark_from: '' })), []);
  assert.notDeepEqual(validate(schema, docsOut({ watermark_to: 'abc' })), []);
  assert.notDeepEqual(validate(schema, docsOut({ watermark_to: SHA.toUpperCase() })), []);
  assert.notDeepEqual(validate(schema, { ...docsOut(), extra: true }), []);
  assert.notDeepEqual(validate(schema, docsOut({ code_prs: -1 })), []);
  assert.notDeepEqual(validate(schema, docsOut({ fixes: [{ path: 'docs/a.md', summary: 'x' }] })), []);
  assert.deepEqual(validate(schema, docsOut({ fixes: [{ path: 'docs/a.md', summary: 'x', caused_by_pr: null }] })), []);
});

test('a watermark with Windows line endings still parses', () => {
  assert.equal(parseWatermark(''+'a'.repeat(40)+'\r\n'), 'a'.repeat(40));
});

test('the committed watermark parses to a full SHA', () => {
  const text = readFileSync(join(ROOT, DOCS_WATERMARK), 'utf8');
  assert.match(parseWatermark(text), /^[0-9a-f]{40}$/);
});

// End to end: `cli.mjs bundle` in a scratch repo, so the push guard runs against real commits.
function scratchBundle(touched) {
  const dir = mkdtempSync(join(tmpdir(), 'docs-bundle-'));
  const sh = (...args) => { const r = spawnSync('git', ['-c', 'user.name=t', '-c', 'user.email=t@t', ...args], { cwd: dir, encoding: 'utf8' }); assert.equal(r.status, 0, r.stderr); };
  try {
    cpSync(join(ROOT, 'factory'), join(dir, 'factory'), { recursive: true });
    sh('init', '-q', '-b', 'main');
    sh('add', '-A'); sh('commit', '-qm', 'base');
    sh('update-ref', 'refs/remotes/origin/main', 'HEAD');
    sh('checkout', '-qb', DOCS_BRANCH);
    for (const f of touched) { mkdirSync(dirname(join(dir, f)), { recursive: true }); writeFileSync(join(dir, f), 'x\n'); }
    sh('add', '-A'); sh('commit', '-qm', 'docs');
    writeFileSync(join(dir, 'result.json'), JSON.stringify(docsOut()));
    const r = spawnSync('node', [join(dir, 'factory', 'cli.mjs'), 'bundle', '--agent', 'docs-keeper', '--wake', JSON.stringify({ agent: 'docs-keeper', subject: {} }), '--result', 'result.json', '--out', 'b.bundle'], { cwd: dir, encoding: 'utf8' });
    return { status: r.status, stderr: r.stderr, bundled: existsSync(join(dir, 'b.bundle')) };
  } finally { rmSync(dir, { recursive: true, force: true }); }
}

test('cli bundle docs-keeper: bundles a docs-only branch', () => {
  const r = scratchBundle(['docs/factory.md', 'docs/.docs-watermark']);
  assert.equal(r.status, 0, r.stderr);
  assert.ok(r.bundled);
});

// Like scratchBundle, but `build` shapes the branch's history: merges, renames and so on. main has Source/x.cpp.
function bundleAfter(build) {
  const dir = mkdtempSync(join(tmpdir(), 'docs-bundle-'));
  const sh = (...args) => { const r = spawnSync('git', ['-c', 'user.name=t', '-c', 'user.email=t@t', ...args], { cwd: dir, encoding: 'utf8' }); assert.equal(r.status, 0, r.stderr); };
  const put = (f) => { mkdirSync(dirname(join(dir, f)), { recursive: true }); writeFileSync(join(dir, f), 'x\n'); };
  try {
    cpSync(join(ROOT, 'factory'), join(dir, 'factory'), { recursive: true });
    put('Source/x.cpp');
    sh('init', '-q', '-b', 'main');
    sh('add', '-A'); sh('commit', '-qm', 'base');
    sh('update-ref', 'refs/remotes/origin/main', 'HEAD');
    build({ sh, put, dir });
    writeFileSync(join(dir, 'result.json'), JSON.stringify(docsOut()));
    const r = spawnSync('node', [join(dir, 'factory', 'cli.mjs'), 'bundle', '--agent', 'docs-keeper', '--wake', JSON.stringify({ agent: 'docs-keeper', subject: {} }), '--result', 'result.json', '--out', 'b.bundle'], { cwd: dir, encoding: 'utf8' });
    return { status: r.status, stderr: r.stderr, bundled: existsSync(join(dir, 'b.bundle')) };
  } finally { rmSync(dir, { recursive: true, force: true }); }
}

test('cli bundle docs-keeper: refuses an evil merge that adds a code file (merge commits do not hide paths)', () => {
  const r = bundleAfter(({ sh, put }) => {
    sh('checkout', '-qb', 'side'); put('docs/x.md'); sh('add', '-A'); sh('commit', '-qm', 'side docs');
    sh('checkout', '-q', 'main'); sh('checkout', '-qb', DOCS_BRANCH);
    sh('merge', '-q', '--no-ff', '--no-commit', 'side');
    put('Source/y.cpp'); sh('add', '-A'); sh('commit', '-qm', 'merge side and add code');
  });
  assert.notEqual(r.status, 0);
  assert.match(r.stderr, /refused/);
  assert.match(r.stderr, /Source\/y\.cpp/);
  assert.ok(!r.bundled);
});

test('cli bundle docs-keeper: refuses a rename that moves a code file into docs (the source half is listed)', () => {
  const r = bundleAfter(({ sh, dir }) => {
    sh('checkout', '-qb', DOCS_BRANCH);
    mkdirSync(join(dir, 'docs'), { recursive: true });
    sh('mv', 'Source/x.cpp', 'docs/x.md'); sh('commit', '-qam', 'rename code into docs');
  });
  assert.notEqual(r.status, 0);
  assert.match(r.stderr, /Source\/x\.cpp/);
  assert.ok(!r.bundled);
});

test('cli bundle docs-keeper: refuses code, story data and binaries, and writes no bundle', () => {
  for (const bad of ['Source/SkidPatrol/Foo.cpp', 'Content/Data/Story/missions.csv', 'docs/story/a.md', 'docs/shot.png']) {
    const r = scratchBundle(['docs/factory.md', bad]);
    assert.notEqual(r.status, 0, bad);
    assert.match(r.stderr, /refused/, bad);
    assert.ok(!r.bundled, bad);
  }
});

test('parseWatermark with CRLF still rejects extra lines, extra CRs and a short SHA', () => {
  assert.equal(parseWatermark(`${SHA}\r\n`), SHA);
  assert.equal(parseWatermark(`${SHA}\r\n\r\n`), null);
  assert.equal(parseWatermark(`${SHA}\r\nextra`), null);
  assert.equal(parseWatermark(`${SHA}\r\r\n`), null);
  assert.equal(parseWatermark(`\r\n${SHA}`), null);
  assert.equal(parseWatermark(`${SHA.slice(0, 39)}\r\n`), null);
});
