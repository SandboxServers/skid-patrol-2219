// Bot-only commits that change no checked file skip the heavy CI jobs (#179, WP3.2). Anything unknown counts as code.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { scopeDecision, parseAuthors, isFactoryIdentity, reachesCi, previousCiPassed, onlyFactoryNoCodeCommits } from '../factory/lib/scope.mjs';

const FACTORY = { name: 'skid-factory', email: 'skid-factory@users.noreply.github.com' };
const HUMAN = { name: 'Cadacious', email: 'someone@example.com' };
const SOURCE_PR = ['Source/SkidPatrolCore/Public/Thing.h'];
const DOCS_PR = ['docs/factory.md'];
const HEAD = 'b'.repeat(40);
const PREV = 'a'.repeat(40);
// The Actions API body for the previous head's Factory CI runs (newest first), as `gh api .../runs?head_sha=` returns it.
const run = (over) => ({ event: 'pull_request', head_sha: PREV, status: 'completed', conclusion: 'success', created_at: '2026-12-16T20:00:00Z', ...over });
const runs = (...rs) => ({ total_count: rs.length, workflow_runs: rs });

test('a factory-only commit to a file no check reads skips both heavy jobs when the previous head passed', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY], previousCi: true });
  assert.equal(d.runtime, false);
  assert.equal(d.harness, false);
});

test('the same factory-only commit runs the checks when the previous head\'s Factory CI did not pass (#208 review)', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY], previousCi: false });
  assert.equal(d.harness, true);
  assert.equal(d.runtime, true);
});

test('without a previous-head result nothing is skipped: previousCi defaults to false', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY] });
  assert.equal(d.harness, true);
});

test('previousCiPassed: only a completed, successful Factory CI pull_request run for that exact head passes', () => {
  assert.equal(previousCiPassed(runs(run({})), PREV), true);
});

test('previousCiPassed: a cancelled previous run (superseded by a newer push) does not pass, so the checks run', () => {
  const body = runs(run({ conclusion: 'cancelled' }));
  assert.equal(previousCiPassed(body, PREV), false);
  assert.equal(scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY], previousCi: previousCiPassed(body, PREV) }).harness, true);
});

test('previousCiPassed: a failed previous run does not pass, so the checks run', () => {
  const body = runs(run({ conclusion: 'failure' }));
  assert.equal(previousCiPassed(body, PREV), false);
  assert.equal(scopeDecision({ prFiles: DOCS_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY], previousCi: previousCiPassed(body, PREV) }).harness, true);
});

test('previousCiPassed: a previous run still queued or in progress does not pass', () => {
  assert.equal(previousCiPassed(runs(run({ status: 'in_progress', conclusion: null })), PREV), false);
  assert.equal(previousCiPassed(runs(run({ status: 'queued', conclusion: null })), PREV), false);
});

test('previousCiPassed: no run for the previous head, or only runs for other heads or events, does not pass', () => {
  assert.equal(previousCiPassed(runs(), PREV), false);
  assert.equal(previousCiPassed(runs(run({ head_sha: HEAD })), PREV), false);
  assert.equal(previousCiPassed(runs(run({ event: 'workflow_dispatch' })), PREV), false);
});

test('previousCiPassed: the newest run for the head decides; an older success does not carry over a later cancel', () => {
  const body = runs(
    run({ conclusion: 'cancelled', created_at: '2026-12-16T20:05:00Z' }),
    run({ conclusion: 'success', created_at: '2026-12-16T20:00:00Z' }),
  );
  assert.equal(previousCiPassed(body, PREV), false);
  // The API lists newest first, but the decision does not depend on that order.
  const reversed = runs(
    run({ conclusion: 'success', created_at: '2026-12-16T20:00:00Z' }),
    run({ conclusion: 'cancelled', created_at: '2026-12-16T20:05:00Z' }),
  );
  assert.equal(previousCiPassed(reversed, PREV), false);
});

test('previousCiPassed: an unreadable or malformed body does not pass', () => {
  assert.equal(previousCiPassed(null, PREV), false);
  assert.equal(previousCiPassed({}, PREV), false);
  assert.equal(previousCiPassed({ workflow_runs: 'nope' }, PREV), false);
  assert.equal(previousCiPassed(runs(run({})), ''), false);
});

test('onlyFactoryNoCodeCommits is the candidate test: bot-only, no checked file, and a readable range', () => {
  assert.equal(onlyFactoryNoCodeCommits({ commitFiles: ['.gitignore'], commitAuthors: [FACTORY] }), true);
  assert.equal(onlyFactoryNoCodeCommits({ commitFiles: ['factory/cli.mjs'], commitAuthors: [FACTORY] }), false);
  assert.equal(onlyFactoryNoCodeCommits({ commitFiles: ['.gitignore'], commitAuthors: [FACTORY, HUMAN] }), false);
  assert.equal(onlyFactoryNoCodeCommits({ commitFiles: null, commitAuthors: [FACTORY] }), false);
});

test('a factory-only commit that touches Source runs the heavy jobs', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: SOURCE_PR, commitAuthors: [FACTORY], previousCi: true });
  assert.equal(d.runtime, true);
  assert.equal(d.harness, true);
});

test('a factory-only docs commit still runs the harness: docs/ is a harness path (tests read it), so the rule is literal', () => {
  const d = scopeDecision({ prFiles: DOCS_PR, commitFiles: ['docs/factory.md'], commitAuthors: [FACTORY] });
  assert.equal(d.harness, true);
});

test('a factory-only commit that changes story data still runs the heavy jobs (story:validate reads it)', () => {
  const d = scopeDecision({ prFiles: ['Content/Data/Story/missions.csv'], commitFiles: ['Content/Data/Story/missions.csv'], commitAuthors: [FACTORY], previousCi: true });
  assert.equal(d.harness, true);
  assert.equal(d.runtime, true);
});

test('a factory-only commit that changes a factory file runs the harness', () => {
  const d = scopeDecision({ prFiles: DOCS_PR, commitFiles: ['factory/cli.mjs'], commitAuthors: [FACTORY] });
  assert.equal(d.harness, true);
});

test('a human commit is never bot-only, even when its change is docs', () => {
  const d = scopeDecision({ prFiles: DOCS_PR, commitFiles: ['docs/factory.md'], commitAuthors: [HUMAN] });
  assert.equal(d.harness, true);
});

test('a mix of factory and human commits is not bot-only', () => {
  const d = scopeDecision({ prFiles: DOCS_PR, commitFiles: ['docs/factory.md'], commitAuthors: [FACTORY, HUMAN] });
  assert.equal(d.harness, true);
});

test('an unknown previous head (no commits or files read) counts as code', () => {
  assert.equal(scopeDecision({ prFiles: SOURCE_PR }).harness, true);
  assert.equal(scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['docs/x.md'], commitAuthors: null }).harness, true);
  assert.equal(scopeDecision({ prFiles: SOURCE_PR, commitFiles: null, commitAuthors: [FACTORY] }).harness, true);
});

test('an empty commit diff counts as code', () => {
  assert.equal(scopeDecision({ prFiles: DOCS_PR, commitFiles: [], commitAuthors: [FACTORY] }).harness, true);
});

test('no commits in the range counts as code', () => {
  assert.equal(scopeDecision({ prFiles: DOCS_PR, commitFiles: ['docs/x.md'], commitAuthors: [] }).harness, true);
});

test('an empty PR diff keeps runtime on, as before', () => {
  const d = scopeDecision({ prFiles: [], commitFiles: null, commitAuthors: null });
  assert.equal(d.runtime, true);
  assert.equal(d.harness, true);
});

test('the factory identity is the skid-factory git name or address, not any bot', () => {
  assert.equal(isFactoryIdentity('skid-factory', ''), true);
  assert.equal(isFactoryIdentity('', 'skid-factory@users.noreply.github.com'), true);
  assert.equal(isFactoryIdentity('dependabot[bot]', 'noreply@github.com'), false);
  assert.equal(isFactoryIdentity('Cadacious', 'x@example.com'), false);
});

test('reachesCi covers the harness, the game and Content, and nothing else', () => {
  assert.equal(reachesCi('docs/factory.md'), true);
  assert.equal(reachesCi('.github/workflows/factory.yml'), true);
  assert.equal(reachesCi('Source/A.cpp'), true);
  assert.equal(reachesCi('Content/Maps/E1M01.umap'), true);
  assert.equal(reachesCi('Content/Data/Story/x.csv'), true);
  assert.equal(reachesCi('README.txt'), false);
});

test('parseAuthors reads git log name and address lines', () => {
  assert.deepEqual(parseAuthors('skid-factory\tskid-factory@users.noreply.github.com\nCadacious\tx@example.com\n'), [
    { name: 'skid-factory', email: 'skid-factory@users.noreply.github.com' },
    { name: 'Cadacious', email: 'x@example.com' },
  ]);
  assert.deepEqual(parseAuthors(''), []);
});

test('factory-ci.yml gates harness on the scope output and never skips it when scope failed', () => {
  const text = readFileSync(fileURLToPath(new URL('../.github/workflows/factory-ci.yml', import.meta.url)), 'utf8').replace(/\r\n/g, '\n');
  const harness = text.slice(text.indexOf('\n  harness:\n'), text.indexOf('\n  scope:\n'));
  assert.match(harness, /needs: scope/);
  assert.match(harness, /if: \$\{\{ !cancelled\(\) && !\(needs\.scope\.result == 'success' && needs\.scope\.outputs\.harness == 'false'\) \}\}/);
  // !cancelled(), not always(): a superseded run must stop, not run the hosted checks (reviewer, #208).
  assert.doesNotMatch(harness, /always\(\)/);
  assert.match(text, /harness: \$\{\{ steps\.scope\.outputs\.harness \}\}/);
  assert.match(text, /--previous "\$PREVIOUS"/);
  assert.match(text, /PREVIOUS: \$\{\{ github\.event\.action == 'synchronize' && github\.event\.before \|\| '' \}\}/);
  // The scope job reads the previous head's Factory CI result, so it needs actions: read and a token for gh api.
  const scope = text.slice(text.indexOf('\n  scope:\n'), text.indexOf('\n  subcommands:\n'));
  assert.match(scope, /permissions:\n      contents: read\n      actions: read\n/);
  assert.match(scope, /GH_TOKEN: \$\{\{ github\.token \}\}/);
});
