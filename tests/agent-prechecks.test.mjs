// The implementers' pre-push checks (#179, WP4): before a commit that touches workflows or factory/, actionlint and npm test
// run and their results are recorded. A prompt rule, so these tests read the prompts and the output schemas.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const read = (p) => readFileSync(fileURLToPath(new URL(`../${p}`, import.meta.url)), 'utf8').replace(/\r\n/g, '\n');
const cpp = read('plugins/skid-factory/agents/cpp-implementer.md');
const fixer = read('plugins/skid-factory/agents/review-fixer.md');
const schema = (name) => JSON.parse(read(`factory/schemas/${name}.json`));

test('cpp-implementer runs actionlint and npm test before committing workflow or factory changes', () => {
  const para = cpp.slice(cpp.indexOf('**Pre-push checks'), cpp.indexOf('\n', cpp.indexOf('**Pre-push checks')));
  assert.ok(para, 'the pre-push paragraph is present');
  assert.match(para, /`\.github\/workflows\/`/);
  assert.match(para, /`factory\/`/);
  assert.match(para, /actionlint/);
  assert.match(para, /npm test/);
  assert.match(para, /before|Before you commit/);
});

test('a missing actionlint falls back to Docker and never passes silently', () => {
  assert.match(cpp, /docker run --rm -v "\$PWD:\/repo" -w \/repo rhysd\/actionlint:latest/);
  assert.match(cpp, /If neither is available, do not commit: return `blocked`/);
  assert.match(cpp, /Never report a check as passed that you did not run\./);
});

test('a failure the change introduces blocks the push; a finding main already has is listed, not fixed', () => {
  assert.match(cpp, /A finding your change introduces blocks the push/);
  assert.match(cpp, /A finding `main` already has is not yours to fix: list it in `tests_run` as pre-existing/);
});

test('cpp-implementer records both checks in tests_run, which its schema carries', () => {
  assert.match(cpp, /Record both checks in `tests_run`/);
  assert.ok(schema('cpp-implementer').properties.tests_run, 'cpp-implementer.json has tests_run');
});

test('review-fixer runs the same checks when its fix touches workflows or factory, and reports them in body_markdown', () => {
  assert.match(fixer, /\*\*Pre-push checks \(workflows and factory\)\.\*\*/);
  assert.match(fixer, /actionlint/);
  assert.match(fixer, /npm test/);
  assert.match(fixer, /Report both results in `body_markdown`/);
  assert.equal(schema('review-fixer').properties.tests_run, undefined, 'review-fixer has no tests_run, so the prompt uses body_markdown');
  assert.match(fixer, /Never report a check as passed that you did not run\./);
});
