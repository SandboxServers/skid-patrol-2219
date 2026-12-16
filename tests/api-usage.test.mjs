import test from 'node:test';
import assert from 'node:assert/strict';
import { shapeOf, apiUsage, client } from '../factory/lib/github.mjs';

test('shapeOf folds ids, shas and the host so calls group by route', () => {
  assert.equal(shapeOf('GET', '/repos/o/r/issues/73/comments?per_page=100&page=2'), 'GET /repos/o/r/issues/{n}/comments');
  assert.equal(shapeOf('GET', 'https://api.github.com/repos/o/r/commits/' + 'a'.repeat(40) + '/status'), 'GET /repos/o/r/commits/{sha}/status');
});

test('client counts each request by shape and keeps the rate headers', async () => {
  const real = globalThis.fetch;
  globalThis.fetch = async () => ({ ok: true, status: 200, headers: new Map([['x-ratelimit-remaining', '4000'], ['x-ratelimit-limit', '5000']]), text: async () => '{}' });
  try {
    const gh = client({ token: 't', repo: 'o/r', api: 'http://x' });
    await gh.req('GET', '/repos/{repo}/issues/1');
    await gh.req('GET', '/repos/{repo}/issues/2');
    const u = apiUsage();
    assert.equal(u.calls['GET /repos/{repo}/issues/{n}'], 2);
    assert.equal(u.remaining, 4000);
    assert.equal(u.limit, 5000);
  } finally { globalThis.fetch = real; }
});
