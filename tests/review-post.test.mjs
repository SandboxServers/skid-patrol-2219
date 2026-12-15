import { test } from 'node:test';
import assert from 'node:assert/strict';
import { execute } from '../factory/lib/github.mjs';

// Fake gh client: `fail(call, n)` returns an Error to throw for the nth review POST.
function fake(fail) {
  const calls = [];
  return {
    calls,
    repo: 'o/r',
    async req(method, path, body) {
      calls.push({ method, path, body });
      const err = fail(body, calls.length);
      if (err) throw new Error(err);
      return {};
    },
  };
}
const review = (over = {}) => ({ op: 'review', pr: 5, commitId: 'abc', event: 'REQUEST_CHANGES', body: 'Body', comments: [], ...over });

test('review: success posts once with inline comments', async () => {
  const gh = fake(() => null);
  const c = [{ path: 'a.cpp', line: 3, body: 'leak' }];
  await execute(gh, [review({ comments: c })]);
  assert.equal(gh.calls.length, 1);
  assert.deepEqual(gh.calls[0].body.comments, c);
});

test('review: non-422 errors propagate without retry', async () => {
  const gh = fake(() => '500 boom');
  await assert.rejects(execute(gh, [review()]), /500/);
  assert.equal(gh.calls.length, 1);
});

test('review: 422 on inline comments folds them into the body', async () => {
  const gh = fake((b) => (b.comments ? '422 bad line' : null));
  await execute(gh, [review({ comments: [{ path: 'a.cpp', line: 3, body: 'leak' }] })]);
  assert.equal(gh.calls.length, 2);
  assert.equal(gh.calls[1].body.event, 'REQUEST_CHANGES');
  assert.match(gh.calls[1].body.body, /`a\.cpp:3` leak/);
});

test('review: REQUEST_CHANGES refused with no inline comments falls back to a COMMENT review', async () => {
  const gh = fake((b) => (b.event === 'REQUEST_CHANGES' ? '422 own PR' : null));
  await execute(gh, [review()]);
  assert.equal(gh.calls.length, 3);
  assert.equal(gh.calls[2].body.event, 'COMMENT');
  assert.match(gh.calls[2].body.body, /^\*\*Changes requested\.\*\*/);
  assert.match(gh.calls[2].body.body, /Body/);
});

test('review: refusal after folding comments still posts them in the COMMENT review', async () => {
  const gh = fake((b) => (b.event === 'REQUEST_CHANGES' ? '422 nope' : null));
  await execute(gh, [review({ comments: [{ path: 'b.cpp', line: 9, body: 'bug' }] })]);
  assert.equal(gh.calls.length, 3);
  const last = gh.calls[2].body;
  assert.equal(last.event, 'COMMENT');
  assert.match(last.body, /Changes requested/);
  assert.match(last.body, /`b\.cpp:9` bug/);
});

test('review: a COMMENT review that gets 422 throws rather than looping', async () => {
  const gh = fake(() => '422 nope');
  await assert.rejects(execute(gh, [review({ event: 'COMMENT' })]), /422/);
  assert.equal(gh.calls.length, 2);
});

test('review: a non-422 failure on the retry propagates', async () => {
  const gh = fake((b, n) => (n === 1 ? '422 x' : '500 y'));
  await assert.rejects(execute(gh, [review()]), /500/);
  assert.equal(gh.calls.length, 2);
});
