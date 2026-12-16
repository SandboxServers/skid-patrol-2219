import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, mkdirSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { createHash } from 'node:crypto';
import { route, ROSTER, EDITOR_AGENTS, RUNNER_LABELS } from '../factory/lib/routes.mjs';
import { nextHop, incomingHop } from '../factory/lib/hop.mjs';
import { STATUS, EVIDENCE, VERIFY_PATHS, LABELS, VERIFY_ENABLED } from '../factory/lib/config.mjs';
import {
  evidenceMarker, verifySkipReason, verifyGreen, parseCriteria, validateCapture, sameSimState,
  evidenceBody, evidenceDescription, flaggedLines, verifyStatusOk, assetName, isFollowUpBranch, EVIDENCE_REMOVED_NOTE,
  placeEvidenceComment, findEvidenceComment, evidencePrefix,
} from '../factory/lib/verify.mjs';
import { gifInfo, sniffKind, fileProblem, vetEvidence } from '../factory/lib/evidence.mjs';
import { publishEvidence, captureFiles, cleanupEvidence, cleanupOnClose } from '../factory/lib/evidence-gh.mjs';
import { requestVerifyIfGreen } from '../factory/lib/verify-gh.mjs';
import { planEffects } from '../factory/lib/effects.mjs';
import { readyPlan, verifyLine } from '../factory/lib/ready.mjs';
import { validate } from '../factory/lib/validate.mjs';
import { applyVerify, closeHooks } from '../factory/cli.mjs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const SHA = 'abcdef1234567890abcdef1234567890abcdef12';
const NEW = '1111111111112222222222223333333333334444';
const sha12 = (s) => s.slice(0, 12);

// ---------- routing ----------
const live = (over = {}) => ({ agent: 'cpp-implementer', open: true, halted: false, headRef: 'factory/issue-3', headSha: SHA, fork: false, autofix: false, noAutofix: false, ...over });
const dispatch = (over = {}) => ({ action: 'verify.requested', client_payload: { pr: 9, head_ref: 'factory/issue-3', head_sha: SHA, hop: 2, round: 0, ...over } });
const routeVerify = (payloadOver = {}, ctx = {}) => route('repository_dispatch', dispatch(payloadOver), { pr: live(), files: ['Source/Skid.cpp'], pinned: true, env: {}, verifyEnabled: true, ...ctx });

test('verify runs on an editor runner, one at a time, never on the perf runner', () => {
  assert.equal(ROSTER.verify.lane, 'windows');
  assert.ok(EDITOR_AGENTS.has('verify'));
  const [w] = routeVerify().wake;
  assert.equal(w.agent, 'verify');
  assert.deepEqual(w.runs_on, RUNNER_LABELS.editor);
  assert.ok(!w.runs_on.includes('unreal'), 'the perf runner is never used for verify');
  assert.equal(w.skip, undefined);
});

test('verify on a pinned factory PR with code changes is captured, not skipped', () => {
  const [w] = routeVerify().wake;
  assert.equal(w.lane, 'windows');
  assert.equal(w.skipCapture, undefined);
  assert.deepEqual(w.subject, { type: 'pr', number: 9, headRef: 'factory/issue-3', headSha: SHA });
});

test('verify skips docs, story, harness, chore and unpinned changes on the hosted lane, with the reason', () => {
  const cases = [
    [{ files: ['docs/factory.md'] }, 'docs only'],
    [{ files: ['Content/Data/Story/Scenes.csv'] }, 'story only'],
    [{ files: ['factory/lib/routes.mjs', 'tests/x.test.mjs'] }, 'harness only'],
    [{ files: ['scripts/unreal/build.ps1'] }, 'chore, no runtime change'],
    [{ files: ['README.md', 'Config/DefaultGame.ini'], pinned: true }, null],
    [{ files: ['Source/a.cpp'], pinned: false }, 'no acceptance criteria to capture'],
  ];
  for (const [ctx, reason] of cases) {
    const r = routeVerify({}, { files: ctx.files, pinned: ctx.pinned ?? true }).wake[0];
    if (reason === null) { assert.equal(r.skip, undefined, JSON.stringify(ctx)); continue; }
    assert.equal(r.skip, reason, JSON.stringify(ctx));
    assert.equal(r.lane, 'hosted');
    assert.equal(r.skipCapture, true);
    assert.equal(r.runs_on, undefined);
  }
});

test('verify is refused for a stale head, a closed, halted or forked PR, and a non-factory branch', () => {
  assert.match(routeVerify({ head_sha: NEW }).ignore, /stale/);
  assert.match(route('repository_dispatch', dispatch(), { pr: live({ open: false }), files: [], env: {}, verifyEnabled: true }).ignore, /closed/);
  assert.match(route('repository_dispatch', dispatch(), { pr: live({ halted: true }), files: [], env: {}, verifyEnabled: true }).ignore, /halted/);
  assert.match(route('repository_dispatch', dispatch(), { pr: live({ fork: true }), files: [], env: {}, verifyEnabled: true }).ignore, /fork/);
  const human = route('repository_dispatch', dispatch({ head_ref: 'feat/mine' }), { pr: live({ headRef: 'feat/mine' }), files: ['Source/a.cpp'], env: {}, verifyEnabled: true });
  assert.match(human.ignore, /not a factory branch or opted in/);
  assert.equal(human.wake.length, 0);
  // An opted-in human branch is captured too, once its checks are green.
  const optedIn = route('repository_dispatch', dispatch({ head_ref: 'feat/mine' }), { pr: live({ headRef: 'feat/mine', autofix: true }), files: ['Source/a.cpp'], pinned: true, env: {}, verifyEnabled: true });
  assert.equal(optedIn.wake[0].agent, 'verify');
});

test('verify counts as one hop and the chain stops at the fifth', () => {
  assert.equal(nextHop(incomingHop({ senderIsHuman: false, dispatchHop: 2 })), 3);
  assert.equal(nextHop(incomingHop({ senderIsHuman: false, dispatchHop: 5 })), null);
});

test('the skip rules name their reason, and a follow-up PR is never captured', () => {
  assert.equal(verifySkipReason({ files: ['docs/a.md'], branch: 'factory/issue-1', pinned: true }), 'docs only');
  assert.equal(verifySkipReason({ files: ['Source/a.cpp'], branch: 'factory/pr-4-tests', pinned: true }), 'factory follow-up PR');
  assert.equal(isFollowUpBranch('factory/pr-4-fix'), true);
  assert.equal(isFollowUpBranch('factory/issue-4'), false);
  // An unknown file list counts as capturable, as perf does.
  assert.equal(verifySkipReason({ files: [], branch: 'factory/issue-3', pinned: true }), null);
});

test('the evidence release tag never matches the release wake (v*), and capture covers game paths only', () => {
  assert.equal(EVIDENCE.release, 'factory-evidence');
  assert.ok(!/^v/.test(EVIDENCE.release));
  assert.ok(VERIFY_PATHS.some((re) => re.test('Source/SkidPatrolSkid/Private/Skid.cpp')));
  assert.ok(!VERIFY_PATHS.some((re) => re.test('Content/Data/Story/Scenes.csv')));
});

// ---------- the gate ----------
test('green means reviewers, perf, CI and tests are done on this commit; originality only for story changes', () => {
  const ok = (context) => ({ context, state: 'success' });
  const ci = { conclusion: 'success' };
  const all = [ok(STATUS.codeReview), ok(STATUS.perf)];
  assert.equal(verifyGreen({ statuses: all, files: ['Source/a.cpp'], ci, hasTests: true }).green, true);
  const noTests = verifyGreen({ statuses: all, files: ['Source/a.cpp'], ci, hasTests: false });
  assert.equal(noTests.green, false);
  assert.match(noTests.waiting.join(' '), /test-engineer/);
  const story = verifyGreen({ statuses: all, files: ['Content/Data/Story/Scenes.csv'], ci, hasTests: true });
  assert.match(story.waiting.join(' '), /factory\/originality \(not set\)/);
  assert.match(verifyGreen({ statuses: [ok(STATUS.codeReview), { context: STATUS.perf, state: 'pending' }], files: [], ci, hasTests: true }).waiting.join(' '), /perf \(pending\)/);
  assert.match(verifyGreen({ statuses: all, files: [], ci: { conclusion: 'failure' }, hasTests: true }).waiting.join(' '), /Factory CI \(failure\)/);
});

test('verifyStatusOk accepts success and a stated "No evidence", never a plain error or pending', () => {
  assert.equal(verifyStatusOk('success', 'Evidence: 2 matched'), true);
  assert.equal(verifyStatusOk('error', 'No evidence: Unreal MCP is not available'), true);
  assert.equal(verifyStatusOk('error', 'capture crashed'), false);
  assert.equal(verifyStatusOk('pending', 'Waiting for the capture to start'), false);
  assert.equal(verifyStatusOk(undefined), false);
});

// ---------- the criteria and the capture contract ----------
test('acceptance criteria are the top-level items under the heading; nested bullets are detail', () => {
  const brief = [
    '## Design brief', '', '### Acceptance criteria', '- [ ] The skid docks', '  - [ ] nested detail', '- [x] Boost drifts left', '', '### Open questions', '- [ ] not a criterion',
  ].join('\n');
  assert.deepEqual(parseCriteria(brief), ['The skid docks', 'Boost drifts left']);
  assert.deepEqual(parseCriteria('no criteria here'), []);
});

const goodCapture = () => ({
  map: '/Game/Maps/E1M01', seed: 7, fixed_fps: 60, resolution: '1280x720',
  inputs: [{ frame: 10, action: 'thrust', value: 1 }],
  shots: [{ name: 'dock-start', at_frame: 0, criterion: 'The skid docks' }, { name: 'dock-done', at_event: 'docked', criterion: 'The skid docks' }],
  clips: [{ name: 'boost', from_frame: 0, to_frame: 240, criterion: 'Boost drifts left' }],
});

test('the capture request must follow the contract: 60 fps, 720p, exactly one trigger per shot, bounded clips', () => {
  assert.deepEqual(validateCapture(goodCapture()), []);
  assert.ok(validateCapture({ ...goodCapture(), fixed_fps: 30 }).some((e) => /fixed_fps/.test(e)));
  assert.ok(validateCapture({ ...goodCapture(), resolution: '1920x1080' }).some((e) => /resolution/.test(e)));
  const both = goodCapture(); both.shots[0].at_event = 'x';
  assert.ok(validateCapture(both).some((e) => /exactly one/.test(e)));
  assert.ok(validateCapture({ ...goodCapture(), map: '/Engine/Maps/Empty' }).some((e) => /map/.test(e)));
  const long = goodCapture(); long.clips[0].to_frame = 600;
  assert.ok(validateCapture(long).some((e) => /longer than 8 seconds/.test(e)));
  const dup = goodCapture(); dup.clips[0].name = 'dock-start';
  assert.ok(validateCapture(dup).some((e) => /used twice/.test(e)));
  assert.ok(validateCapture({ ...goodCapture(), shots: [] }).length > 0);
  assert.ok(validateCapture({ ...goodCapture(), inputs: Array.from({ length: 2001 }, () => ({ frame: 1, action: 'a' })) }).length > 0);
});

test('two runs of one capture are the same run when every shot hash matches', () => {
  assert.deepEqual(sameSimState([{ shot: 'a', hash: '1' }], [{ shot: 'a', hash: '1' }]), { same: true, differing: [] });
  assert.deepEqual(sameSimState([{ shot: 'a', hash: '1' }], [{ shot: 'a', hash: '2' }]), { same: false, differing: ['a'] });
  assert.equal(sameSimState([], []).same, false);
});

test('the verify result schema accepts a capture and refuses a status it does not know', () => {
  const schema = JSON.parse(readFileSync(new URL('../factory/schemas/verify.json', import.meta.url), 'utf8'));
  const captured = { status: 'captured', map: '/Game/Maps/E1M01', seed: 7, summary_markdown: 'ok', criteria: [{ criterion: 'The skid docks', verdict: 'matched', shows: 'docked', shots: ['dock-start'] }], sim_state: [{ shot: 'dock-start', hash: 'ab' }] };
  assert.deepEqual(validate(schema, captured), []);
  assert.ok(validate(schema, { ...captured, status: 'done' }).length > 0);
  assert.ok(validate(schema, { ...captured, criteria: [{ criterion: 'x', verdict: 'maybe', shows: '' }] }).length > 0);
  assert.ok(validate(schema, { ...captured, criteria: [{ criterion: 'x', verdict: 'matched', shows: '', shots: ['../etc'] }] }).length > 0);
});

// ---------- the comment and status ----------
const result = {
  status: 'captured', map: '/Game/Maps/E1M01', seed: 7, summary_markdown: 'Docking shown in two shots.',
  criteria: [
    { criterion: 'The skid docks', verdict: 'matched', shows: 'the skid stops on the dock', shots: ['dock-start'] },
    { criterion: 'Boost drifts left', verdict: 'not_matched', shows: 'the skid drifts right', reason: 'mirrored input', shots: ['boost'] },
    { criterion: 'Reset works', verdict: 'not_capturable', shows: '', reason: 'a test count, not on screen' },
  ],
  sim_state: [{ shot: 'dock-start', hash: 'ab'.repeat(32) }],
};

test('the evidence comment lists each criterion, groups the images, and flags what did not match', () => {
  const body = evidenceBody({ result, uploaded: [{ stem: 'dock-start', url: 'https://dl/a.png', criterion: 'The skid docks' }], dropped: [{ name: 'big.gif', reason: 'GIF is over 6 MB' }], sha: SHA, briefCriteria: [] });
  assert.match(body, /## Evidence for `abcdef123456`/);
  assert.match(body, /- ✅ The skid docks — the skid stops on the dock/);
  assert.match(body, /- ⚠️ Boost drifts left — the skid drifts right \(did not match: mirrored input\)/);
  assert.match(body, /- ➖ Reset works — not capturable: a test count, not on screen/);
  assert.match(body, /!\[dock-start\]\(https:\/\/dl\/a\.png\)/);
  assert.match(body, /`big\.gif` \(GIF is over 6 MB\)/);
  assert.match(body, /Evidence supplements the tests; it does not replace them\./);
  assert.deepEqual(flaggedLines(body), ['⚠️ Boost drifts left — the skid drifts right (did not match: mirrored input)']);
});

test('a brief criterion the capture did not report is said so, not left out', () => {
  const body = evidenceBody({ result: { ...result, criteria: [] }, uploaded: [], dropped: [], sha: SHA, briefCriteria: ['Lights come on'] });
  assert.match(body, /- ➖ Lights come on — not capturable: the capture script reported nothing/);
  assert.match(body, /_No images were published/);
});

test('the status line counts verdicts, dropped files, and missing brief criteria', () => {
  assert.equal(evidenceDescription(result.criteria, 0, 0), 'Evidence: 1 matched, 1 not matched, 1 not capturable');
  assert.equal(evidenceDescription(result.criteria, 2, 1), 'Evidence: 1 matched, 1 not matched, 2 not capturable; 2 dropped');
  assert.ok(evidenceDescription(result.criteria, 0, 0).length <= 140);
});

test('the effects: a capture comments then sets success; a skip sets success; no evidence sets an error that says so', () => {
  const subject = { type: 'pr', number: 9, headSha: SHA };
  const cap = planEffects('verify', result, { hop: 3, subject, evidence: { uploaded: [], dropped: [] }, briefCriteria: [], briefMissing: 0 });
  assert.deepEqual(cap.map((e) => e.op), ['comment', 'status']);
  assert.ok(cap[0].body.includes(evidenceMarker(9, SHA)));
  assert.equal(cap[1].state, 'success');
  assert.equal(cap[1].context, STATUS.verify);
  assert.match(cap[1].description, /^Evidence: 1 matched, 1 not matched/);

  const skip = planEffects('verify', { status: 'skipped', summary_markdown: 'x' }, { hop: 2, subject, skip: 'docs only' });
  assert.deepEqual(skip.map((e) => [e.op, e.state, e.description]), [['status', 'success', 'Skipped: docs only']]);

  const none = planEffects('verify', { status: 'no-evidence', reason: 'Unreal MCP is not available', summary_markdown: 'x' }, { hop: 2, subject });
  const st = none.find((e) => e.op === 'status');
  assert.equal(st.state, 'error');
  assert.match(st.description, /^No evidence: Unreal MCP is not available/);
  assert.equal(verifyStatusOk(st.state, st.description), true);
  // A model that reports "skipped" without the route's skip is still an error, not a pass.
  const modelSkip = planEffects('verify', { status: 'skipped', summary_markdown: 'x', reason: 'why' }, { hop: 2, subject });
  assert.equal(modelSkip.find((e) => e.op === 'status').state, 'error');
});

// ---------- the ready gate ----------
test('ready: a "No evidence" verify still pings, and the ping links the evidence and bolds what to check', () => {
  const pr = { number: 9, state: 'open', draft: false, head: { ref: 'factory/issue-3', sha: SHA }, labels: [] };
  const ci = { conclusion: 'success', html_url: 'https://ci/1' };
  const base = { pr, files: ['Source/a.cpp'], comments: [], reviewers: ['Cadacious'], ci, verifyOn: true };
  const ok = (context, description = 'ok') => ({ context, state: 'success', description });
  const statuses = [ok(STATUS.codeReview), ok(STATUS.perf)];
  assert.match(readyPlan({ ...base, statuses }).reason, /factory\/verify \(not set\)/);
  assert.match(readyPlan({ ...base, statuses: [...statuses, { context: STATUS.verify, state: 'pending', description: 'Waiting for the capture to start' }] }).reason, /factory\/verify \(pending\)/);
  const none = readyPlan({ ...base, statuses: [...statuses, { context: STATUS.verify, state: 'error', description: 'No evidence: Unreal MCP is not available' }] });
  assert.equal(none.ready, true);
  assert.match(none.effects[1].body, /\*\*No evidence: Unreal MCP is not available\*\*/);

  const flagged = readyPlan({
    ...base, statuses: [...statuses, ok(STATUS.verify, 'Evidence: 1 matched, 2 not matched, 0 not capturable')],
    evidence: { url: 'https://github.com/x/y/issues/9#issuecomment-1', flagged: ['⚠️ Boost drifts left — drifts right'] },
  });
  assert.equal(flagged.ready, true);
  const body = flagged.effects[1].body;
  assert.match(body, /\*\*Evidence: 1 matched, 2 not matched, 0 not capturable\*\*/);
  assert.match(body, /\[screenshots and GIFs\]\(https:\/\/github\.com\/x\/y\/issues\/9#issuecomment-1\)/);
  assert.match(body, /\*\*Look at these before merging\*\*/);
  assert.match(body, /- \*\*⚠️ Boost drifts left — drifts right\*\*/);
  // The label is always bold; only a concern (No evidence, or a non-zero "not matched") bolds the description.
  assert.equal(verifyLine({ description: 'Evidence: 3 matched, 0 not matched, 0 not capturable' }).includes('**Evidence'), false);
  assert.equal(verifyLine({ description: 'Evidence: 3 matched, 1 not matched, 0 not capturable' }).includes('**Evidence: 3 matched, 1 not matched'), true);
});

// ---------- evidence files ----------
const png = (extra = 0) => Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), Buffer.alloc(24 + extra)]);

/** A GIF with the given frame delays (in hundredths of a second) and width. */
function gif({ width = 320, delays = [10, 10] } = {}) {
  const parts = [Buffer.from('GIF89a', 'latin1'), Buffer.from([width & 0xff, width >> 8, 2, 0, 0, 0, 0])];
  for (const d of delays) {
    parts.push(Buffer.from([0x21, 0xf9, 0x04, 0x00, d & 0xff, d >> 8, 0x00, 0x00]));
    parts.push(Buffer.from([0x2c, 0, 0, 0, 0, width & 0xff, width >> 8, 2, 0, 0x00, 0x02, 0x02, 0x44, 0x01, 0x00]));
  }
  parts.push(Buffer.from([0x3b]));
  return Buffer.concat(parts);
}

test('a GIF is read for its width, length and fastest frame, and a bad one is refused', () => {
  const g = gifInfo(gif({ width: 640, delays: [10, 10, 10] }));
  assert.equal(g.ok, true);
  assert.equal(g.width, 640);
  assert.equal(g.frames, 3);
  assert.equal(g.seconds, 0.3);
  assert.equal(g.fastestMs, 100);
  assert.equal(gifInfo(gif({ delays: [0] })).fastestMs, 100, 'a zero delay shows at 100 ms, as browsers do');
  assert.equal(gifInfo(Buffer.from('GIF89a')).ok, false);
  assert.equal(gifInfo(gif().subarray(0, 40)).ok, false, 'a truncated GIF is refused');
  assert.equal(sniffKind(png()), 'png');
  assert.equal(sniffKind(gif()), 'gif');
  assert.equal(sniffKind(Buffer.from('hello')), null);
});

test('the limits on a GIF: width, length, frame rate and size', () => {
  assert.equal(fileProblem(gif({ delays: [10, 10] }), 'gif'), null);
  assert.match(fileProblem(gif({ width: 800, delays: [10] }), 'gif'), /wider than 640/);
  assert.match(fileProblem(gif({ delays: Array.from({ length: 90 }, () => 10) }), 'gif'), /longer than 8 s/);
  assert.match(fileProblem(gif({ delays: [4, 4] }), 'gif'), /faster than 12 fps/);
  assert.match(fileProblem(png(EVIDENCE.pngBytes), 'png'), /PNG is over/);
});

test('vetting names and drops: a wrong type, a bad name, a count over the limit', () => {
  const pr = 9;
  const out = vetEvidence([
    { file: 'dock-start.png', bytes: png(), meta: { criterion: 'The skid docks' } },
    { file: 'liar.gif', bytes: png() },
    { file: 'Bad Name.png', bytes: png() },
    { file: 'notes.txt', bytes: png() },
    { file: 'boost.gif', bytes: gif({ delays: [10, 10] }) },
  ], { pr, sha: SHA });
  assert.deepEqual(out.accepted.map((a) => a.name), [`pr-9-${sha12(SHA)}-dock-start.png`, `pr-9-${sha12(SHA)}-boost.gif`]);
  const reasons = Object.fromEntries(out.dropped.map((d) => [d.name, d.reason]));
  assert.match(reasons['liar.gif'], /its bytes are a PNG, not GIF/);
  assert.match(reasons['Bad Name.png'], /\[a-z0-9-\]/);
  assert.match(reasons['notes.txt'], /must end in .png or .gif/);
  const many = Array.from({ length: EVIDENCE.perPrFiles + 1 }, (_, i) => ({ file: `s${i}.png`, bytes: png() }));
  const capped = vetEvidence(many, { pr, sha: SHA });
  assert.equal(capped.accepted.length, EVIDENCE.perPrFiles);
  assert.match(capped.dropped[0].reason, /8-file limit/);
  assert.equal(assetName(9, SHA, 'x', 'png'), `pr-9-${sha12(SHA)}-x.png`);
});

// ---------- the release (fake GitHub) ----------
function fakeRelease({ release = true, comments = [] } = {}) {
  const gh = {
    release: release ? { id: 5, upload_url: 'https://uploads.example/assets{?name,label}' } : null,
    assets: [], comments, calls: [], nextId: 100,
    async req(method, path, body) {
      gh.calls.push(`${method} ${path}`);
      if (method === 'GET' && /\/releases\/tags\/factory-evidence$/.test(path)) {
        if (!gh.release) throw new Error(`${method} ${path} -> 404: Not Found`);
        return { id: gh.release.id, upload_url: gh.release.upload_url };
      }
      if (method === 'POST' && path === '/repos/{repo}/releases') { gh.release = { id: 5, upload_url: 'https://uploads.example/assets{?name,label}' }; return { id: 5, upload_url: gh.release.upload_url }; }
      let m;
      if (method === 'DELETE' && (m = /\/releases\/assets\/(\d+)$/.exec(path))) { gh.assets = gh.assets.filter((a) => a.id !== Number(m[1])); return null; }
      if (method === 'PATCH' && (m = /\/issues\/comments\/(\d+)$/.exec(path))) { const c = gh.comments.find((x) => x.id === Number(m[1])); c.body = body.body; return c; }
      throw new Error(`req ${method} ${path}`);
    },
    async paged(path) {
      if (/\/releases\/5\/assets$/.test(path)) return gh.assets.map((a) => ({ ...a }));
      if (/\/issues\/\d+\/comments$/.test(path)) return gh.comments.map((c) => ({ ...c }));
      throw new Error(`paged ${path}`);
    },
    async upload(uploadUrl, name, bytes, contentType) {
      if (!uploadUrl.startsWith('https://uploads.example/assets')) throw new Error('bad upload url');
      const a = { id: gh.nextId++, name, size: bytes.length, content_type: contentType, browser_download_url: `https://github.com/x/y/releases/download/factory-evidence/${name}` };
      gh.assets.push(a);
      return a;
    },
  };
  return gh;
}

test('publish: uploads the vetted files, replaces the same name, and prunes this PR\'s older heads only', async () => {
  const gh = fakeRelease();
  gh.assets.push({ id: 1, name: `pr-9-${'0'.repeat(12)}-old.png` }, { id: 2, name: 'pr-10-aaaaaaaaaaaa-keep.png' });
  const first = await publishEvidence(gh, { pr: 9, sha: SHA, files: [{ file: 'dock-start.png', bytes: png(), meta: { criterion: 'The skid docks', shot: 'dock-start' } }] });
  assert.equal(first.uploaded.length, 1);
  assert.equal(first.uploaded[0].url.startsWith('https://github.com/'), true);
  assert.equal(gh.assets.some((a) => a.id === 1), false, 'the older head of PR 9 is pruned');
  assert.equal(gh.assets.some((a) => a.name === 'pr-10-aaaaaaaaaaaa-keep.png'), true, 'another PR is untouched');
  // Publishing the same head again replaces its file rather than duplicating it.
  await publishEvidence(gh, { pr: 9, sha: SHA, files: [{ file: 'dock-start.png', bytes: png(), meta: {} }] });
  assert.equal(gh.assets.filter((a) => a.name === `pr-9-${sha12(SHA)}-dock-start.png`).length, 1);
  assert.equal(gh.calls.some((c) => c.startsWith('POST /repos/{repo}/releases')), false, 'the release exists, so none is created');
});

test('publish: a file that fails vetting is dropped and named, and a pre-dropped file is carried through', async () => {
  const gh = fakeRelease({ release: false });
  const r = await publishEvidence(gh, { pr: 9, sha: SHA, files: [{ file: 'ok.png', bytes: png() }, { file: 'bad.gif', bytes: png() }], preDropped: [{ name: 'gone.png', reason: 'not a file in the capture folder' }] });
  assert.equal(r.uploaded.length, 1);
  assert.deepEqual(r.dropped.map((d) => d.name), ['gone.png', 'bad.gif']);
  assert.ok(gh.calls.includes('POST /repos/{repo}/releases'), 'the rolling release is created on first use');
});

test('captureFiles reads the manifest and refuses a file whose hash does not match', () => {
  const dir = mkdtempSync(join(tmpdir(), 'verify-'));
  mkdirSync(join(dir, 'verify'));
  const good = png();
  writeFileSync(join(dir, 'verify', 'start.png'), good);
  writeFileSync(join(dir, 'verify', 'tampered.png'), good);
  const manifest = { files: [
    { file: 'start.png', sha256: createHash('sha256').update(good).digest('hex'), criterion: 'The skid docks', shot: 'start' },
    { file: 'tampered.png', sha256: '0'.repeat(64), criterion: 'x', shot: 'tampered' },
    { file: '../escape.png', sha256: '0'.repeat(64) },
    { file: 'missing.png' },
  ] };
  writeFileSync(join(dir, 'verify', 'manifest.json'), JSON.stringify(manifest));
  const cf = captureFiles(dir);
  assert.deepEqual(cf.files.map((f) => f.file), ['start.png']);
  assert.equal(cf.files[0].meta.criterion, 'The skid docks');
  assert.deepEqual(cf.preDropped.map((d) => [d.name, d.reason]), [
    ['tampered.png', 'its hash does not match the manifest'],
    ['../escape.png', 'not a file in the capture folder'],
    ['missing.png', 'not a file in the capture folder'],
  ]);
  assert.match(captureFiles(join(dir, 'nothing')).problem, /no manifest/);
});

test('cleanup on close deletes only this PR\'s assets and notes the removal once on its evidence comment', async () => {
  const comments = [{ id: 7, body: `Evidence\n${evidenceMarker(9, SHA)}` }, { id: 8, body: 'unrelated' }];
  const gh = fakeRelease({ comments });
  gh.assets.push({ id: 1, name: `pr-9-${sha12(SHA)}-a.png` }, { id: 2, name: 'pr-10-bbbbbbbbbbbb-b.png' });
  const out = await cleanupEvidence(gh, 9);
  assert.deepEqual(out, { removed: 1, failed: 0 });
  assert.deepEqual(gh.assets.map((a) => a.name), ['pr-10-bbbbbbbbbbbb-b.png']);
  assert.ok(comments[0].body.includes(EVIDENCE_REMOVED_NOTE));
  assert.equal(comments[1].body, 'unrelated');
  await cleanupEvidence(gh, 9);
  assert.equal(comments[0].body.split(EVIDENCE_REMOVED_NOTE).length, 2, 'the note is added once');
});

test('cleanup tolerates a failed delete: it is counted, not thrown', async () => {
  const gh = fakeRelease();
  gh.assets.push({ id: 1, name: `pr-9-${sha12(SHA)}-a.png` });
  const realReq = gh.req;
  gh.req = async (method, path, body) => { if (method === 'DELETE') throw new Error('DELETE x -> 502: bad gateway'); return realReq(method, path, body); };
  const errs = console.error; console.error = () => {};
  try { assert.deepEqual(await cleanupEvidence(gh, 9), { removed: 0, failed: 1 }); }
  finally { console.error = errs; }
  assert.equal(gh.assets.length, 1);
});

test('closing a pull request without evidence is a quiet no-op; other events do nothing', async () => {
  const gh = fakeRelease({ release: false });
  assert.equal(await cleanupOnClose(gh, 'pull_request', { action: 'synchronize', pull_request: { number: 9 } }), null);
  assert.equal(await cleanupOnClose(gh, 'issues', { action: 'closed', issue: { number: 9 } }), null);
  const r = await cleanupOnClose(gh, 'pull_request', { action: 'closed', pull_request: { number: 9 } });
  assert.deepEqual(r, { removed: 0, failed: 0 });
});

// ---------- the request from apply (fake GitHub reads, captured writes) ----------
function fakeRequest({ statuses = [], files = ['Source/a.cpp'], comments = [], runs = [], pr = {} } = {}) {
  const base = { number: 9, state: 'open', draft: false, head: { ref: 'factory/issue-3', sha: SHA, repo: { full_name: 'o/r' } }, base: { repo: { full_name: 'o/r' } }, labels: [], user: { login: 'bot' }, ...pr };
  return {
    async req(method, path) {
      if (/\/pulls\/9$/.test(path)) return base;
      if (/\/commits\/.+\/status$/.test(path)) return { statuses };
      if (/\/actions\/runs\?/.test(path)) return { workflow_runs: runs };
      throw new Error(`req ${method} ${path}`);
    },
    async paged(path) {
      if (/\/files$/.test(path)) return files.map((f) => ({ filename: f }));
      if (/\/comments$/.test(path)) return comments.map((c) => ({ body: c }));
      throw new Error(`paged ${path}`);
    },
  };
}
const greenRuns = [{ name: 'Factory CI', conclusion: 'success', created_at: '2026-12-14T00:00:00Z' }];
const greenStatuses = [{ context: STATUS.codeReview, state: 'success' }, { context: STATUS.perf, state: 'success' }];
const withTests = ['<!-- skid-factory:hop=1 agent=test-engineer -->'];

test('apply asks for verify once everything is green, with a pending status and one dispatch', async () => {
  const sent = [];
  const execute = async (_gh, effects) => { sent.push(...effects); };
  const r = await requestVerifyIfGreen(fakeRequest({ statuses: greenStatuses, runs: greenRuns, comments: withTests }), 9, { hop: 2, round: 0, execute, runUrl: 'https://run', enabled: true });
  assert.equal(r.requested, true);
  assert.deepEqual(sent.map((e) => e.op), ['status', 'dispatch']);
  assert.equal(sent[0].state, 'pending');
  assert.equal(sent[0].sha, SHA);
  assert.deepEqual(sent[1].payload, { pr: 9, head_ref: 'factory/issue-3', head_sha: SHA, hop: 2, round: 0 });
  assert.equal(sent[1].type, 'verify.requested');
});

test('apply does not ask for verify while a check is open, or once verify has already run on the commit', async () => {
  const sent = [];
  const execute = async (_gh, effects) => { sent.push(...effects); };
  const waiting = await requestVerifyIfGreen(fakeRequest({ statuses: [greenStatuses[0]], runs: greenRuns, comments: withTests }), 9, { hop: 2, execute, enabled: true });
  assert.equal(waiting.requested, false);
  assert.match(waiting.reason, /factory\/perf \(not set\)/);
  const done = await requestVerifyIfGreen(fakeRequest({ statuses: [...greenStatuses, { context: STATUS.verify, state: 'success' }], runs: greenRuns, comments: withTests }), 9, { hop: 2, execute, enabled: true });
  assert.equal(done.requested, false);
  assert.match(done.reason, /already set/);
  assert.equal(sent.length, 0);
});

test('apply does not ask for verify on a halted, draft or non-factory pull request', async () => {
  const execute = async () => { throw new Error('must not send'); };
  const args = { statuses: greenStatuses, runs: greenRuns, comments: withTests };
  assert.match((await requestVerifyIfGreen(fakeRequest({ ...args, pr: { draft: true } }), 9, { hop: 2, execute, enabled: true })).reason, /draft/);
  assert.match((await requestVerifyIfGreen(fakeRequest({ ...args, pr: { labels: [{ name: LABELS.halted }] } }), 9, { hop: 2, execute, enabled: true })).reason, /halted/);
  assert.match((await requestVerifyIfGreen(fakeRequest({ ...args, pr: { head: { ref: 'feat/x', sha: SHA, repo: { full_name: 'o/r' } } } }), 9, { hop: 2, execute, enabled: true })).reason, /not a factory branch/);
});

test('a follow-up PR is green without tests of its own', async () => {
  const sent = [];
  const execute = async (_gh, effects) => { sent.push(...effects); };
  const r = await requestVerifyIfGreen(fakeRequest({ statuses: greenStatuses, runs: greenRuns, comments: [], pr: { head: { ref: 'factory/pr-4-tests', sha: SHA, repo: { full_name: 'o/r' } } } }), 9, { hop: 2, execute, enabled: true });
  assert.equal(r.requested, true);
});

test('the route refuses verify without a pull request', () => {
  assert.match(route('repository_dispatch', { action: 'verify.requested', client_payload: {} }, { env: {}, verifyEnabled: true }).ignore, /without a pull request/);
});

// ---------- verify off (verifyEnabled: false) leaves the route and the request alone ----------
test('verify off: the route and the request leave it alone', async () => {
  assert.equal(VERIFY_ENABLED, true, 'verify is on in this build (#86)');
  const off = route('repository_dispatch', dispatch(), { pr: live(), files: ['Source/Skid.cpp'], pinned: true, env: {}, verifyEnabled: false });
  assert.match(off.ignore, /off/);
  assert.equal(off.wake.length, 0);
  // With the gate closed, not one GitHub read or write happens.
  const unread = { req: async () => { throw new Error('must not read GitHub'); }, paged: async () => { throw new Error('must not read GitHub'); } };
  const execute = async () => { throw new Error('must not send'); };
  const r = await requestVerifyIfGreen(unread, 9, { hop: 2, execute, enabled: false });
  assert.equal(r.requested, false);
  assert.match(r.reason, /off/);
});

const readyBase = () => ({
  pr: { number: 9, state: 'open', draft: false, head: { ref: 'factory/issue-3', sha: SHA }, labels: [] },
  files: ['Source/a.cpp'], comments: [], reviewers: ['Cadacious'], ci: { conclusion: 'success', html_url: 'https://ci/1' },
});
const okStatus = (context, description = 'ok') => ({ context, state: 'success', description });

test('ready with verify off: the verify status is not required, and the ping has no verify line', () => {
  const plan = readyPlan({ ...readyBase(), verifyOn: false, statuses: [okStatus(STATUS.codeReview), okStatus(STATUS.perf)] });
  assert.equal(plan.ready, true);
  const ping = plan.effects.find((e) => e.op === 'comment');
  assert.doesNotMatch(ping.body, /factory\/verify|\*\*Evidence/);
});

test('ready with verify on: a verify status that says why it skipped is accepted', () => {
  const plan = readyPlan({ ...readyBase(), verifyOn: true, statuses: [okStatus(STATUS.codeReview), okStatus(STATUS.perf), okStatus(STATUS.verify, 'Skipped: docs only')] });
  assert.equal(plan.ready, true);
});

// ---------- the skip wakes, through the real CLI (offline: no GitHub, no model, no capture driver) ----------
const skipWake = (files, over = {}, pr = live()) => route('repository_dispatch', dispatch(over), { pr, files, pinned: true, env: {}, verifyEnabled: true }).wake[0];

test('a factory follow-up PR is skipped as a follow-up, on the hosted lane', () => {
  const w = skipWake(['Source/a.cpp'], { head_ref: 'factory/pr-4-tests' }, live({ headRef: 'factory/pr-4-tests' }));
  assert.equal(w.skip, 'factory follow-up PR');
  assert.equal(w.lane, 'hosted');
  assert.equal(w.skipCapture, true);
  assert.equal(w.runs_on, undefined);
});

test('a verify skipped by the route is recorded by the CLI as skipped: no model call, no capture driver', () => {
  const cli = fileURLToPath(new URL('../factory/cli.mjs', import.meta.url));
  const dir = mkdtempSync(join(tmpdir(), 'verify-skip-'));
  const wakes = {
    docs: skipWake(['docs/factory.md']),
    chore: skipWake(['scripts/unreal/build.ps1']),
    followUp: skipWake(['Source/a.cpp'], { head_ref: 'factory/pr-4-tests' }, live({ headRef: 'factory/pr-4-tests' })),
  };
  for (const [name, w] of Object.entries(wakes)) {
    assert.ok(w.skip, name);
    const out = join(dir, name, 'result.json');
    const r = spawnSync(process.execPath, [cli, 'run', '--offline', '--wake', JSON.stringify(w), '--out', out], { encoding: 'utf8' });
    assert.equal(r.status, 0, `${name}: ${r.stderr}`);
    assert.equal(JSON.parse(readFileSync(out, 'utf8')).status, 'skipped', name);
    const run = JSON.parse(readFileSync(join(dirname(out), 'run.json'), 'utf8'));
    assert.equal(run.outcome, 'result', name);
    assert.equal(run.model_calls, 0, name);
    assert.doesNotMatch(`${r.stdout}${r.stderr}`, /capture\.ps1|claude/, name);
  }
});

// ---------- one evidence comment per PR ----------
test('one evidence comment per PR: a head finds the existing one, and the start comment goes once its result lives there', () => {
  const comments = [{ id: 1, body: 'no marker' }, { id: 2, body: evidenceMarker(9, SHA) }, { id: 3, body: evidenceMarker(10, SHA) }];
  assert.equal(findEvidenceComment(comments, 9).id, 2);
  assert.equal(findEvidenceComment([{ id: 4, body: evidenceMarker(10, SHA) }], 9), null);
  assert.ok(evidencePrefix(9).includes('pr=9'));

  const planned = [{ op: 'comment', issue: 9, body: 'new evidence' }, { op: 'status', context: STATUS.verify, state: 'success', description: 'x' }];
  const edited = placeEvidenceComment(planned, { startId: 70, existingId: 50, number: 9, agent: 'verify', runUrl: 'https://run' });
  assert.deepEqual(edited.map((e) => [e.op, e.id ?? null]), [['updateComment', 70], ['deleteComment', 70], ['updateComment', 50], ['status', null]]);
  assert.equal(edited[2].body, 'new evidence');
  assert.match(edited[0].body, /updated the evidence comment/);

  // With no evidence comment yet, the start comment becomes it: nothing is deleted.
  const first = placeEvidenceComment(planned, { startId: 70, existingId: null, number: 9, agent: 'verify' });
  assert.deepEqual(first.map((e) => e.op), ['updateComment', 'status']);
  assert.equal(first[0].body, 'new evidence');

  // The start comment is the evidence comment already: edited once, not deleted.
  const same = placeEvidenceComment(planned, { startId: 50, existingId: 50, number: 9 });
  assert.equal(same.some((e) => e.op === 'deleteComment'), false);
});

// ---------- applyVerify against a fake GitHub (reads and writes captured) ----------
const sha256 = (b) => createHash('sha256').update(b).digest('hex');

function fakeApply({ comments = [], statuses = [], release = true, files = ['Source/a.cpp'] } = {}) {
  const gh = fakeRelease({ release, comments });
  const baseReq = gh.req;
  const basePaged = gh.paged;
  gh.repo = 'o/r';
  gh.head = SHA;
  gh.statuses = statuses;
  gh.gql = async () => ({ repository: { pullRequest: { reviewThreads: { nodes: [], pageInfo: { hasNextPage: false } } } } });
  const seen = (method, path) => gh.calls.push(`${method} ${path}`);
  gh.paged = async (path) => {
    if (/\/pulls\/9\/files$/.test(path)) { seen('GET', path); return files.map((f) => ({ filename: f })); }
    return basePaged(path);
  };
  gh.req = async (method, path, body) => {
    let m;
    if (method === 'GET' && /\/pulls\/9$/.test(path)) {
      seen(method, path);
      return { number: 9, state: 'open', draft: false, body: '', head: { ref: 'factory/issue-3', sha: gh.head, repo: { full_name: 'o/r' } }, base: { repo: { full_name: 'o/r' } }, labels: [], user: { login: 'bot' } };
    }
    if (method === 'GET' && /\/issues\/3$/.test(path)) { seen(method, path); return { number: 3, title: 'Brief', body: '', user: { login: 'bot' }, labels: [] }; }
    if (method === 'GET' && /\/commits\/.+\/status$/.test(path)) { seen(method, path); return { statuses: gh.statuses }; }
    if (method === 'GET' && /\/actions\/runs\?/.test(path)) { seen(method, path); return { workflow_runs: [] }; }
    if (method === 'POST' && /\/statuses\//.test(path)) {
      seen(method, path);
      gh.statuses.push({ context: body.context, state: body.state, description: body.description });
      return {};
    }
    if (method === 'DELETE' && /\/labels\//.test(path)) { seen(method, path); return null; }
    if (method === 'DELETE' && (m = /\/issues\/comments\/(\d+)$/.exec(path))) {
      seen(method, path);
      const i = gh.comments.findIndex((c) => c.id === Number(m[1]));
      if (i >= 0) gh.comments.splice(i, 1);
      return null;
    }
    return baseReq(method, path, body);
  };
  return gh;
}

/** An output folder with two good captures and two the vetting must refuse: a hash mismatch and a path escape. */
function captureDir() {
  const dir = mkdtempSync(join(tmpdir(), 'verify-apply-'));
  mkdirSync(join(dir, 'verify'));
  writeFileSync(join(dir, 'verify', 'dock-start.png'), png(1));
  writeFileSync(join(dir, 'verify', 'boost.png'), png(2));
  writeFileSync(join(dir, 'verify', 'tampered.png'), png(3));
  writeFileSync(join(dir, 'verify', 'manifest.json'), JSON.stringify({ files: [
    { file: 'dock-start.png', sha256: sha256(png(1)), criterion: 'The skid docks', shot: 'dock-start' },
    { file: 'boost.png', sha256: sha256(png(2)), criterion: 'Boost drifts left', shot: 'boost' },
    { file: 'tampered.png', sha256: '0'.repeat(64), criterion: 'Reset works', shot: 'tampered' },
    { file: '../escape.png', sha256: '0'.repeat(64) },
  ] }));
  return dir;
}

const startComment = (id) => ({ id, body: '**verify** started', user: { login: 'bot' } });
const subjectOf = (headSha) => ({ type: 'pr', number: 9, headRef: 'factory/issue-3', headSha });
const applyRun = (gh, w, res, dir) => applyVerify({ w, result: res, outDir: dir, ctxBase: { hop: 3, round: 0, subject: w.subject }, runUrl: 'https://run', dry: false, gh });

test('a first capture turns the start comment into the evidence comment, publishes two images, and sets the status', async () => {
  const gh = fakeApply({ comments: [startComment(50)] });
  await applyRun(gh, { agent: 'verify', start: 50, subject: subjectOf(SHA) }, result, captureDir());
  assert.equal(gh.comments.length, 1);
  const body = gh.comments[0].body;
  assert.equal(gh.comments[0].id, 50, 'the start comment is the one that carries the result');
  assert.ok(body.includes(evidenceMarker(9, SHA)));
  assert.match(body, /skid-factory:hop=3 agent=verify/);
  assert.equal(body.split('![').length - 1, 2, 'one image per uploaded file');
  assert.match(body, /^- ✅ The skid docks/m);
  assert.match(body, /^- ⚠️ Boost drifts left/m);
  assert.match(body, /^- ➖ Reset works/m);
  assert.equal(gh.assets.length, 2);
  const status = gh.statuses.find((s) => s.context === STATUS.verify);
  assert.equal(status.state, 'success');
  assert.equal(status.description, 'Evidence: 1 matched, 1 not matched, 1 not capturable; 2 dropped');
  assert.ok(gh.calls.includes('GET /repos/{repo}/issues/3'), 'the brief is read for its criteria');
});

test('a new head edits the same evidence comment in place, removes the start comment, and drops the old head\'s images', async () => {
  const gh = fakeApply({ comments: [startComment(50)] });
  const dir = captureDir();
  await applyRun(gh, { agent: 'verify', start: 50, subject: subjectOf(SHA) }, result, dir);
  gh.head = NEW;
  gh.comments.push(startComment(70));
  await applyRun(gh, { agent: 'verify', start: 70, subject: subjectOf(NEW) }, result, dir);
  assert.equal(gh.comments.length, 1, 'one evidence comment; the second run\'s start comment is gone');
  assert.equal(gh.comments[0].id, 50, 'the evidence comment is edited, not replaced');
  assert.ok(gh.comments[0].body.includes(evidenceMarker(9, NEW)));
  assert.equal(gh.comments[0].body.includes(evidenceMarker(9, SHA)), false);
  assert.ok(gh.calls.includes('DELETE /repos/{repo}/issues/comments/70'));
  assert.equal(gh.assets.some((a) => a.name.includes(sha12(SHA))), false, 'the old head\'s images are removed');
  assert.equal(gh.assets.filter((a) => a.name.includes(sha12(NEW))).length, 2);
});

test('a head that moved while verify ran drops the result: the start comment says so, and nothing else is posted', async () => {
  const gh = fakeApply({ comments: [startComment(50)] });
  gh.head = NEW;
  await applyRun(gh, { agent: 'verify', start: 50, subject: subjectOf(SHA) }, result, captureDir());
  assert.match(gh.comments[0].body, /result dropped: pull request #9 moved/);
  assert.equal(gh.statuses.length, 0);
  assert.equal(gh.comments.some((c) => c.body.includes('skid-factory:evidence')), false);
  assert.equal(gh.assets.length, 0);
});

test('a skipped verify sets the status to Skipped with its reason and never touches the release', async () => {
  const gh = fakeApply({ comments: [startComment(50)] });
  await applyRun(gh, { agent: 'verify', start: 50, subject: subjectOf(SHA), skip: 'docs only' }, { status: 'skipped', reason: 'docs only', summary_markdown: 'Not captured: docs only.' }, captureDir());
  assert.deepEqual(gh.statuses.map((s) => [s.context, s.state, s.description]), [[STATUS.verify, 'success', 'Skipped: docs only']]);
  assert.equal(gh.calls.some((c) => /releases/.test(c)), false);
  assert.equal(gh.comments.some((c) => c.body.includes('skid-factory:evidence')), false);
});

test('no evidence sets an error status that says why, with no images and no evidence comment', async () => {
  const gh = fakeApply({ comments: [startComment(50)] });
  await applyRun(gh, { agent: 'verify', start: 50, subject: subjectOf(SHA) }, { status: 'no-evidence', reason: 'Unreal MCP is not available', summary_markdown: 'Nothing was captured.' }, captureDir());
  const st = gh.statuses.find((s) => s.context === STATUS.verify);
  assert.equal(st.state, 'error');
  assert.match(st.description, /^No evidence: Unreal MCP is not available/);
  assert.equal(gh.assets.length, 0);
  assert.equal(gh.comments.some((c) => c.body.includes('skid-factory:evidence')), false);
});

// ---------- close hooks, through the same function cmdRoute calls ----------
test('closing a pull request deletes only its evidence images and notes it once; a push and a missing client do nothing', async () => {
  const comments = [{ id: 7, body: `Evidence\n${evidenceMarker(9, SHA)}` }];
  const gh = fakeRelease({ comments });
  gh.assets.push({ id: 1, name: `pr-9-${sha12(SHA)}-a.png` }, { id: 2, name: 'pr-10-bbbbbbbbbbbb-b.png' });
  const errs = console.error; console.error = () => {};
  try {
    await closeHooks(gh, 'pull_request', { action: 'synchronize', pull_request: { number: 9 } });
    assert.equal(gh.assets.length, 2, 'a push leaves the images alone');
    await closeHooks(null, 'pull_request', { action: 'closed', pull_request: { number: 9 } });
    await closeHooks(gh, 'pull_request', { action: 'closed', pull_request: { number: 9 } });
  } finally { console.error = errs; }
  assert.deepEqual(gh.assets.map((a) => a.name), ['pr-10-bbbbbbbbbbbb-b.png']);
  assert.equal(comments[0].body.split(EVIDENCE_REMOVED_NOTE).length, 2, 'the removal is noted once');
});

test('the CLI closes a pull request through closeHooks, after routing', () => {
  const src = readFileSync(new URL('../factory/cli.mjs', import.meta.url), 'utf8');
  assert.ok(src.includes('await closeHooks(gh, event, payload);'));
});
