// Bot-only commits that change no checked file skip the heavy CI jobs (#179, WP3.2). Anything unknown counts as code.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { scopeDecision, parseAuthors, isFactoryIdentity, reachesCi } from '../factory/lib/scope.mjs';

const FACTORY = { name: 'skid-factory', email: 'skid-factory@users.noreply.github.com' };
const HUMAN = { name: 'Cadacious', email: 'someone@example.com' };
const SOURCE_PR = ['Source/SkidPatrolCore/Public/Thing.h'];
const DOCS_PR = ['docs/factory.md'];

test('a factory-only commit to a file no check reads skips both heavy jobs', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: ['.gitignore'], commitAuthors: [FACTORY] });
  assert.equal(d.runtime, false);
  assert.equal(d.harness, false);
});

test('a factory-only commit that touches Source runs the heavy jobs', () => {
  const d = scopeDecision({ prFiles: SOURCE_PR, commitFiles: SOURCE_PR, commitAuthors: [FACTORY] });
  assert.equal(d.runtime, true);
  assert.equal(d.harness, true);
});

test('a factory-only docs commit still runs the harness: docs/ is a harness path (tests read it), so the rule is literal', () => {
  const d = scopeDecision({ prFiles: DOCS_PR, commitFiles: ['docs/factory.md'], commitAuthors: [FACTORY] });
  assert.equal(d.harness, true);
});

test('a factory-only commit that changes story data still runs the heavy jobs (story:validate reads it)', () => {
  const d = scopeDecision({ prFiles: ['Content/Data/Story/missions.csv'], commitFiles: ['Content/Data/Story/missions.csv'], commitAuthors: [FACTORY] });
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
});
