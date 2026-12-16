// Checkpoint capture rules and the contract restore decision (brief §4, amendment 7757627654).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  shouldPreserve, refusePath, scanSecrets, canonical, sealManifest, verifyManifest,
  pointerComment, restoreDecision, CHECKPOINT_MARKER, LIMITS, RETENTION_DAYS, KEEP_POINTERS,
} from '../factory/lib/checkpoint.mjs';

test('only implementers with commits ahead or a dirty tree keep a checkpoint', () => {
  assert.equal(shouldPreserve('cpp-implementer', { commitsAhead: 2 }), true);
  assert.equal(shouldPreserve('story-writer', { dirty: true }), true);
  assert.equal(shouldPreserve('cpp-implementer', {}), false, 'nothing to keep');
  assert.equal(shouldPreserve('triage', { commitsAhead: 3 }), false, 'not an implementer');
});

test('refusals: workflows, binaries, story data outside story-writer, escapes', () => {
  assert.match(refusePath('.github/workflows/factory.yml'), /workflow/);
  assert.match(refusePath('Content/Maps/Harbor.umap'), /editor/);
  assert.match(refusePath('Content/Characters/Rhea.UASSET'), /editor/);
  assert.match(refusePath('Content/Data/Story/missions.csv', 'cpp-implementer'), /story-writer/);
  assert.equal(refusePath('Content/Data/Story/missions.csv', 'story-writer'), null);
  assert.match(refusePath('../outside.txt'), /leaves/);
  assert.match(refusePath('/etc/passwd'), /leaves/);
  assert.match(refusePath('C:/x.txt'), /leaves/);
  assert.equal(refusePath('Source/SkidPatrolCore/Public/Foo.h'), null);
});

test('secret scan finds known token shapes and passes clean text', () => {
  assert.deepEqual(scanSecrets('token ghp_' + 'a'.repeat(36)), ['github token']);
  assert.deepEqual(scanSecrets('-----BEGIN RSA PRIVATE KEY-----'), ['private key block']);
  assert.deepEqual(scanSecrets('AKIA' + 'ABCDEFGHIJKLMNOP'), ['aws access key']);
  assert.deepEqual(scanSecrets('plain code and a comment'), []);
});

test('integrity: stable across key order, and any edit breaks it', () => {
  const a = sealManifest({ run: 'r1', pin: { brief: 'b:1', plan: 'none' }, base: 'abc' });
  const b = sealManifest({ base: 'abc', pin: { plan: 'none', brief: 'b:1' }, run: 'r1' });
  assert.equal(a.integrity, b.integrity);
  assert.equal(canonical({ z: 1, a: [2, { y: 1, x: 0 }] }), '{"a":[2,{"x":0,"y":1}],"z":1}');
  assert.equal(verifyManifest(a), true);
  assert.equal(verifyManifest({ ...a, base: 'def' }), false, 'tampered base');
  assert.equal(verifyManifest({ ...a, integrity: undefined }), false, 'unsealed');
});

test('pointer comment carries a marker that parses back to run, artifact and integrity', () => {
  const integrity = 'f'.repeat(64);
  const body = pointerComment({ runId: '123', artifact: 'factory-cpp-implementer-checkpoint', integrity, expires: '2027-01-15' });
  const m = body.match(CHECKPOINT_MARKER);
  assert.ok(m, 'marker present');
  assert.deepEqual([m[1], m[2], m[3]], ['123', 'factory-cpp-implementer-checkpoint', integrity]);
  assert.match(body, /confers no publication authority/);
});

test('limits and retention match the brief', () => {
  assert.equal(RETENTION_DAYS, 30);
  assert.equal(KEEP_POINTERS, 5);
  assert.equal(LIMITS.bundleCommits, 200);
  assert.equal(LIMITS.patchBytes, 512 * 1024);
});

// #85 fixture: a run committed part of the work, then a map-path amendment arrived.
function fixture(overrides = {}) {
  const manifest = sealManifest({
    run: '100',
    pin: { brief: 'aaa', plan: 'bbb', amend: ['7000:ccc'] },
    base: 'base1',
    commits: ['c1'],
  });
  return {
    manifest,
    current: {
      specApproved: true,
      briefSha: 'aaa',
      planSha: 'bbb',
      amend: ['7000:ccc'],
      bundleOk: true,
      changedAmendments: [],
      changedByTriagePlus: false,
      ...overrides,
    },
  };
}

test('outcome 1: identical pin resumes after validation', () => {
  const { manifest, current } = fixture();
  assert.deepEqual(restoreDecision({ manifest, current }).action, 'resume');
});

test('outcome 2: map-path amendment added by triage+ restores as a starting point only', () => {
  const { manifest, current } = fixture({
    amend: ['7000:ccc', '7757:ddd'],
    changedAmendments: ['7757:ddd'],
    changedByTriagePlus: true,
  });
  const d = restoreDecision({ manifest, current });
  assert.equal(d.action, 'restore-start');
  assert.deepEqual(d.changed, ['7757:ddd']);
});

test('outcome 2: an amendment from someone below triage is refused', () => {
  const { manifest, current } = fixture({
    amend: ['7000:ccc', '7757:ddd'],
    changedAmendments: ['7757:ddd'],
    changedByTriagePlus: false,
  });
  assert.equal(restoreDecision({ manifest, current }).action, 'refuse');
});

test('outcome 3: edited brief, missing approval, failing integrity or bundle all refuse', () => {
  const edited = fixture({ briefSha: 'zzz' });
  assert.equal(restoreDecision(edited).action, 'refuse');
  assert.match(restoreDecision(edited).reason, /brief or plan/);

  const unapproved = fixture({ specApproved: false });
  assert.equal(restoreDecision(unapproved).action, 'refuse');

  const { manifest, current } = fixture();
  assert.equal(restoreDecision({ manifest: { ...manifest, base: 'tampered' }, current }).action, 'refuse');
  assert.equal(restoreDecision({ manifest, current: { ...current, bundleOk: false } }).action, 'refuse');
});
