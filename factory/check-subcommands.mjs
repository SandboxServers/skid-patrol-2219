#!/usr/bin/env node
// Factory CI, on pull requests: a workflow that calls a factory/cli.mjs subcommand the default branch lacks must say so
// in the pull request description (`New CLI subcommands: <name>`). Reads the base's cli.mjs from git and parses it; the
// pull request's code is never run. This is a standalone script, not a cli.mjs subcommand, so it does not add to the
// table it checks.
//
//   node factory/check-subcommands.mjs --base <sha> --event <event.json> [--head HEAD]

import { readFileSync, existsSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { checkSubcommands } from './lib/subcommands.mjs';

function args(argv) {
  const out = {};
  for (let i = 0; i < argv.length; i++) {
    if (!argv[i].startsWith('--')) throw new Error(`unexpected argument: ${argv[i]}`);
    out[argv[i].slice(2)] = argv[++i];
  }
  return out;
}

function git(cwdArgs) {
  const r = spawnSync('git', cwdArgs, { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });
  return { status: r.status, stdout: r.stdout ?? '', stderr: r.stderr ?? '' };
}

/** The base's cli.mjs text, or null when the base has no cli.mjs. Throws when the base commit itself is not fetched. */
function baseCli(base) {
  if (git(['cat-file', '-e', `${base}^{commit}`]).status !== 0) throw new Error(`base commit ${base} is not in the checkout (fetch-depth 0 needed)`);
  if (git(['cat-file', '-e', `${base}:factory/cli.mjs`]).status !== 0) return null;
  return git(['show', `${base}:factory/cli.mjs`]).stdout;
}

/** The workflow files this pull request adds or changes, read from the checkout (the pull request's own copies). */
function changedWorkflows(base, head) {
  const r = git(['diff', '--name-only', '--diff-filter=AM', `${base}...${head}`, '--', '.github/workflows']);
  if (r.status !== 0) throw new Error(`git diff failed: ${r.stderr.trim()}`);
  return r.stdout.split('\n').map((f) => f.trim()).filter((f) => /\.ya?ml$/.test(f) && existsSync(f))
    .map((file) => ({ file, text: readFileSync(file, 'utf8') }));
}

function main() {
  const a = args(process.argv.slice(2));
  if (!a.base || !a.event) throw new Error('usage: node factory/check-subcommands.mjs --base <sha> --event <event.json> [--head HEAD]');
  const head = a.head ?? 'HEAD';
  const payload = JSON.parse(readFileSync(a.event, 'utf8'));
  const body = payload.pull_request?.body ?? '';
  const result = checkSubcommands({
    headSource: readFileSync('factory/cli.mjs', 'utf8'),
    baseSource: baseCli(a.base),
    workflows: changedWorkflows(a.base, head),
    body,
  });
  if (!result.ok) {
    console.error(result.message);
    process.exitCode = 1;
  } else {
    console.log(result.message);
  }
}

try { main(); } catch (e) { console.error(e.message); process.exitCode = 1; }
