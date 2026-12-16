import { test } from 'node:test';
import assert from 'node:assert/strict';
import { lineReviewDetect } from '../factory/lib/line-review-gh.mjs';
import { reportTitle } from '../factory/lib/line-review.mjs';
import { LABELS } from '../factory/lib/config.mjs';

const NOW = Date.parse('2026-12-14T10:00:00Z');
const DATE = '2026-12-14';

// A read-only client with no history: no issues, no comments, no nits report, no pull requests.
const emptyGh = () => {
  const reads = [];
  return {
    reads,
    async req(method, path) {
      reads.push({ method, path });
      return [];
    },
    async paged(path) {
      reads.push({ method: 'PAGED', path });
      return [];
    },
  };
};

test('lineReviewDetect with no history says too little data, proposes nothing, and calls no model', async () => {
  const gh = emptyGh();
  const { result, report, citable, file } = await lineReviewDetect(gh, { now: NOW, date: DATE });
  assert.equal(result.enough, false);
  assert.equal(file.enough, false);
  assert.deepEqual(file.candidates, []);
  assert.deepEqual(file.cooling, []);
  assert.deepEqual(citable, []);
  assert.equal(file.model_calls, 0);
  assert.match(report, new RegExp(`^# ${reportTitle(DATE)}`));
  assert.match(report, /Too little data/);
});

test('lineReviewDetect only reads: every request is a GET or a paged read', async () => {
  const gh = emptyGh();
  await lineReviewDetect(gh, { now: NOW, date: DATE });
  assert.ok(gh.reads.length > 0);
  for (const r of gh.reads) assert.ok(r.method === 'GET' || r.method === 'PAGED', `unexpected ${r.method} ${r.path}`);
});

test('lineReviewDetect reads the nits report by its label and the recent line-review pull requests', async () => {
  const gh = emptyGh();
  await lineReviewDetect(gh, { now: NOW, date: DATE });
  assert.ok(gh.reads.some((r) => r.method === 'PAGED' && r.path.includes(`labels=${encodeURIComponent(LABELS.nits)}`)));
  assert.ok(gh.reads.some((r) => r.method === 'GET' && r.path.startsWith('/repos/{repo}/pulls?state=all')));
});

test('lineReviewDetect file carries the fields the apply step reads', async () => {
  const { file } = await lineReviewDetect(emptyGh(), { now: NOW, date: DATE });
  for (const key of ['date', 'enough', 'sample', 'candidates', 'watching', 'cooling', 'citable', 'report_markdown', 'model_calls']) {
    assert.ok(key in file, `file.${key}`);
  }
  assert.equal(file.date, DATE);
});
