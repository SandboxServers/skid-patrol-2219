// Every repository_dispatch type the factory sends or routes must be listed in factory.yml's
// `repository_dispatch.types`. GitHub starts the Factory workflow only for listed types, so a missing one
// is a silent drop: the dispatch succeeds, no run starts, and route never sees it.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';

const root = new URL('../', import.meta.url);
const read = (rel) => readFileSync(new URL(rel, root), 'utf8');

const factoryYml = read('.github/workflows/factory.yml');

/** The types listed under the Factory workflow's repository_dispatch trigger. */
function listedTypes() {
  const m = /\n  repository_dispatch:\n    types: \[([^\]]*)\]/.exec(factoryYml);
  assert.ok(m, 'factory.yml declares repository_dispatch types');
  return m[1].split(',').map((t) => t.trim()).filter(Boolean);
}

/** The dispatch actions route() handles: literal `payload.action === '…'` checks in its repository_dispatch branch. */
function routedActions() {
  const routes = read('factory/lib/routes.mjs');
  const start = routes.indexOf("if (event === 'repository_dispatch') {");
  const end = routes.indexOf("if (event === 'workflow_run') {", start);
  assert.ok(start > 0 && end > start, 'routes.mjs has a repository_dispatch branch');
  const branch = routes.slice(start, end);
  const actions = new Set([...branch.matchAll(/payload\.action === '([a-z.]+)'/g)].map((m) => m[1]));
  assert.ok(actions.size >= 5, `found the routed dispatch actions (${[...actions].join(', ')})`);
  return actions;
}

/**
 * The dispatch types the CLI names in its own lists (for example the pull-request lookup). Dispatch types always
 * contain a dot (`build.failed`); the pull_request actions in the same lists (`closed`, `unlabeled`) do not.
 */
function cliActions() {
  const cli = read('factory/cli.mjs');
  const lists = [...cli.matchAll(/\[((?:\s*'[a-z.]+',?)+)\s*\]\.includes\(payload\.action\)/g)];
  return new Set(lists.flatMap((m) => [...m[1].matchAll(/'([a-z.]+)'/g)].map((x) => x[1])).filter((a) => a.includes('.')));
}

/** Every `dispatch --type <t>` a workflow sends. */
function dispatchedTypes() {
  const dir = new URL('.github/workflows/', root);
  const types = new Set();
  for (const f of readdirSync(dir)) {
    if (!/\.ya?ml$/.test(f)) continue;
    for (const m of read(`.github/workflows/${f}`).matchAll(/dispatch --type ([a-z.]+)/g)) types.add(m[1]);
  }
  return types;
}

test('factory.yml lists unreal.reported, the type report-unreal sends', () => {
  assert.ok(dispatchedTypes().has('unreal.reported'), 'factory-ci.yml dispatches unreal.reported');
  assert.ok(listedTypes().includes('unreal.reported'));
});

test('every dispatch action route() handles is listed in factory.yml', () => {
  const listed = new Set(listedTypes());
  const missing = [...routedActions()].filter((a) => !listed.has(a));
  assert.deepEqual(missing, [], 'routed but not listed in repository_dispatch.types');
});

test('every dispatch action the CLI names is listed in factory.yml', () => {
  const listed = new Set(listedTypes());
  const missing = [...cliActions()].filter((a) => !listed.has(a));
  assert.deepEqual(missing, [], 'named by cli.mjs but not listed in repository_dispatch.types');
});

test('every --type a workflow dispatches is listed in factory.yml', () => {
  const sent = dispatchedTypes();
  assert.ok(sent.size >= 3, `found the dispatched types (${[...sent].join(', ')})`);
  const listed = new Set(listedTypes());
  const missing = [...sent].filter((t) => !listed.has(t));
  assert.deepEqual(missing, [], 'dispatched by a workflow but not listed in repository_dispatch.types');
});
