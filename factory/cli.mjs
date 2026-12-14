#!/usr/bin/env node
// skid-factory CLI. Workflows call this; so can you, for dry runs.
//
//   node factory/cli.mjs route                         decide who wakes (reads GITHUB_EVENT_NAME/PATH)
//   node factory/cli.mjs run   --agent A --wake JSON   run the agent headless, write result.json
//   node factory/cli.mjs apply --agent A --wake JSON --result result.json [--dry-run]
//   node factory/cli.mjs bundle --wake JSON --result result.json --out branch.bundle   (agent job)
//   node factory/cli.mjs push   --wake JSON --result result.json --bundle branch.bundle (apply job)
//   node factory/cli.mjs dispatch --type build.failed --payload JSON
//   node factory/cli.mjs dispatch --type playtest.reported --file notes.txt --build <sha>
//   node factory/cli.mjs labels                        sync factory labels to the repository

import { readFileSync, writeFileSync, appendFileSync, mkdirSync, existsSync, copyFileSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { route, classifySender, ROSTER } from './lib/routes.mjs';
import { incomingHop, nextHop, marker, latestHop, parseMarkers } from './lib/hop.mjs';
import { validate } from './lib/validate.mjs';
import { planEffects, pushPlan } from './lib/effects.mjs';
import { buildPrompt } from './lib/prompts.mjs';
import { client, threadTexts, prFiles, execute, issueContext, linkedIssueNumber } from './lib/github.mjs';
import { LABELS, MAX_HOPS } from './lib/config.mjs';
import { LABEL_SPECS } from './lib/labels.mjs';
import { announceIfReady } from './lib/ready.mjs';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');

function args(argv) {
  const out = { _: [] };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a.startsWith('--')) {
      const k = a.slice(2);
      const v = argv[i + 1] && !argv[i + 1].startsWith('--') ? argv[++i] : true;
      out[k] = v;
    } else out._.push(a);
  }
  return out;
}

function setOutput(name, value) {
  const line = `${name}=${typeof value === 'string' ? value : JSON.stringify(value)}\n`;
  if (process.env.GITHUB_OUTPUT) appendFileSync(process.env.GITHUB_OUTPUT, line);
  else process.stdout.write(line);
}

function summary(md) {
  if (process.env.GITHUB_STEP_SUMMARY) appendFileSync(process.env.GITHUB_STEP_SUMMARY, `${md}\n`);
  console.error(md);
}

const readJson = (p) => JSON.parse(readFileSync(p, 'utf8'));
const parseWake = (a) => (typeof a.wake === 'string' ? JSON.parse(a.wake) : a.wake);

async function cmdRoute(a) {
  const event = a.event ?? process.env.GITHUB_EVENT_NAME;
  const payload = readJson(a.payload ?? process.env.GITHUB_EVENT_PATH);
  const offline = a.offline === true;
  const gh = offline ? null : client();

  const prNumber = payload.pull_request?.number;
  const files = event === 'pull_request' && gh ? await prFiles(gh, prNumber) : (a.files ? String(a.files).split(',') : []);
  const pr = event === 'repository_dispatch' && payload.action === 'review.changes' && gh && Number.isInteger(payload.client_payload?.pr)
    ? await prInfo(gh, payload.client_payload.pr) : undefined;
  const decision = route(event, payload, { files, pr });

  const threadNumber = payload.issue?.number ?? payload.pull_request?.number ?? payload.client_payload?.pr ?? payload.workflow_run?.pull_requests?.[0]?.number;

  if (decision.gateViolation) {
    summary(`Gate violation: ${decision.gateViolation}`);
    if (gh && threadNumber) {
      await execute(gh, [
        { op: 'removeLabel', issue: threadNumber, label: LABELS.specApproved },
        { op: 'addLabels', issue: threadNumber, labels: [LABELS.halted] },
        { op: 'comment', issue: threadNumber, body: `Factory halted: ${decision.gateViolation}.` },
      ]);
    }
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  if (!decision.wake.length) {
    summary(`No agent woken: ${decision.ignore}`);
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  const senderIsHuman = classifySender(payload.sender) === 'human';
  const dispatchHop = event === 'repository_dispatch' ? Number(payload.client_payload?.hop ?? 0) : undefined;
  const texts = !senderIsHuman && dispatchHop === undefined && threadNumber && gh ? await threadTexts(gh, threadNumber) : [];
  const hop = nextHop(incomingHop({ senderIsHuman, dispatchHop, threadTexts: texts }));

  if (hop === null) {
    const msg = `Factory halted: this chain has run ${MAX_HOPS} agent steps without a human. Remove \`${LABELS.halted}\` and act to restart it.`;
    summary(msg);
    if (gh && threadNumber) await execute(gh, [
      { op: 'addLabels', issue: threadNumber, labels: [LABELS.halted] },
      { op: 'comment', issue: threadNumber, body: `${msg}\n${marker(MAX_HOPS, 'factory')}` },
    ]);
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  const wake = decision.wake.map((w) => ({ ...w, hop, event: `${event}.${payload.action ?? ''}`.replace(/\.$/, '') }));
  summary(`Waking: ${wake.map((w) => `${w.agent} (${w.lane}, hop ${hop})`).join(', ')}`);
  setOutput('wake', wake);
  setOutput('count', String(wake.length));
  for (const lane of ['hosted', 'windows']) setOutput(lane, wake.filter((w) => w.lane === lane));
}

/** Who opened a PR (the first hop marker in its body names the agent), and its state. */
async function prInfo(gh, number) {
  try {
    const p = await gh.req('GET', `/repos/{repo}/pulls/${number}`);
    return {
      agent: parseMarkers(p.body ?? '')[0]?.agent ?? null,
      open: p.state === 'open',
      halted: (p.labels ?? []).some((l) => l.name === LABELS.halted),
      headRef: p.head?.ref,
      headSha: p.head?.sha,
      // Hop markers in a PR body can be forged; the head repository cannot.
      fork: !p.head?.repo?.full_name || p.head.repo.full_name !== p.base?.repo?.full_name,
    };
  } catch (e) { console.error(`could not read pull request #${number}: ${e.message}`); return undefined; }
}

/**
 * perf-sentinel's numbers come from the factory, not the agent: run the capture first and keep its
 * report as out/perf.json, which apply reads to set the status.
 */
function perfPreflight(outDir) {
  const latest = join(ROOT, 'Saved', 'Perf', 'latest.json');
  rmSync(latest, { force: true });
  const r = spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts', 'unreal', 'perf.ps1')], { cwd: ROOT, encoding: 'utf8', stdio: ['ignore', 'inherit', 'inherit'] });
  const dest = join(outDir, 'perf.json');
  if (existsSync(latest)) copyFileSync(latest, dest);
  else writeFileSync(dest, JSON.stringify({ status: 'failed', reason: r.error ? `perf.ps1 did not start: ${r.error.message}` : `perf.ps1 exited ${r.status} without a report` }));
  return readJson(dest);
}

async function cmdRun(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const schemaPath = join(ROOT, 'factory', 'schemas', `${agent}.json`);
  // Agents woken on an issue get it in the prompt, so reading their subject never hinges on a tool call.
  let context;
  if (w.subject?.type === 'issue' && a.offline !== true) {
    try { context = await issueContext(client(), w.subject.number, { related: agent === 'triage' }); }
    catch (e) { console.error(`could not fetch issue #${w.subject.number}; the agent will read it itself: ${e.message}`); }
  }
  // The code reviewer reviews against the spec: the brief and plan on the issue the PR implements,
  // as written by project members and the factory.
  let contextRole = 'subject';
  if (agent === 'code-reviewer' && w.subject?.type === 'pr' && a.offline !== true) {
    try {
      const gh = client();
      const pr = await gh.req('GET', `/repos/{repo}/pulls/${w.subject.number}`);
      const n = linkedIssueNumber(pr.body, pr.head?.ref);
      if (n) { context = await issueContext(gh, n); contextRole = 'spec'; }
    } catch (e) { console.error(`could not fetch the spec for PR #${w.subject.number}: ${e.message}`); }
  }
  // Windows-lane agents run on the workstation, and spec context is the project's word: only what
  // project members and the factory wrote.
  const projectOnly = ROSTER[agent]?.lane === 'windows' || contextRole === 'spec';
  const prompt = buildPrompt(agent, { subject: w.subject, hop: w.hop, event: w.event, data: w.data, context, projectOnly, contextRole });
  const claudeArgs = runArgs(agent, w, a, readFileSync(schemaPath, 'utf8'));
  const env = { ...process.env, SKID_FACTORY_AGENT: agent, SKID_FACTORY_HOP: String(w.hop) };
  const outFile = String(a.out ?? 'result.json');
  const outDir = dirname(outFile) || '.';
  mkdirSync(outDir, { recursive: true });
  if (agent === 'perf-sentinel') {
    const perf = perfPreflight(outDir);
    summary(`perf capture: ${perf.status}${perf.frame?.p95 != null ? ` (p95 ${perf.frame.p95} ms / ${perf.budget_ms} ms)` : ''}`);
  }
  // The prompt goes on stdin: a long issue thread would overflow one argument (Linux ~128 KB) or the
  // Windows command line (~32 K characters).
  const r = spawnSync(process.env.CLAUDE_BIN ?? 'claude', claudeArgs, { cwd: ROOT, env, input: prompt, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, shell: false });
  if (r.error) throw r.error;
  const { final } = finishRun(r, { schema: readJson(schemaPath), outFile, transcriptDir: String(a['transcript-dir'] ?? 'transcript') });
  summary(`${agent} finished (hop ${w.hop}); est. cost $${final.total_cost_usd ?? '?'}`);
}

/**
 * Arguments for a factory `claude -p` run. Runs skip permission checks: the owner chose this so that
 * agents are never stopped by an allowlist gap. What still holds: the job's GitHub token is read-only,
 * checkout keeps no push credentials, and only the separate apply job writes, after validating the
 * result and pushing nothing but factory/ branches. The prompt itself is passed on stdin.
 */
/**
 * Tokens of context before a run auto-compacts: 100k for haiku, 200k for every other model. The
 * current models default to a 1M window, which `claude -p` would let grow to about 367k before
 * compacting.
 */
export function compactWindow(model) {
  return /haiku/i.test(model) ? 100000 : 200000;
}

export function runArgs(agent, w, a, schema) {
  const model = a.model ?? w.model ?? ROSTER[agent].model;
  return [
    '-p',
    '--plugin-dir', join(ROOT, 'plugins', 'skid-factory'),
    '--agent', `skid-factory:${agent}`,
    '--model', model,
    '--autocompact', String(compactWindow(model)),
    '--effort', a.effort ?? w.effort ?? ROSTER[agent].effort,
    '--output-format', 'json',
    '--json-schema', schema,
    '--dangerously-skip-permissions',
    '--max-turns', String(a['max-turns'] ?? 60),
  ];
}

/**
 * Turn a finished `claude -p` process into result.json, or throw. Kept apart from the spawn so it
 * can be tested. The raw transcript can quote issue text and tool output, so it never goes in the
 * result artifact (kept 14 days on this public repo): on failure it is written to `transcriptDir`,
 * which the workflow uploads as its own artifact kept for 3 days. Permission denials go there too,
 * and their tool names to the log, so a denied tool is easy to spot.
 */
export function finishRun(r, { schema, outFile, transcriptDir }) {
  const keep = (extra = {}) => {
    mkdirSync(transcriptDir, { recursive: true });
    writeFileSync(join(transcriptDir, 'claude-output.json'), r.stdout ?? '');
    if (r.stderr) writeFileSync(join(transcriptDir, 'claude-stderr.txt'), r.stderr);
    for (const [name, value] of Object.entries(extra)) writeFileSync(join(transcriptDir, name), JSON.stringify(value, null, 2));
  };
  let output, final = {};
  try {
    output = JSON.parse(r.stdout);
    final = (Array.isArray(output) ? output.findLast((e) => e?.type === 'result') : output) ?? {};
  } catch { /* reported below */ }
  const denials = (final.permission_denials ?? []).map((d) => ({ tool: d.tool_name, input: JSON.stringify(d.tool_input ?? {}).slice(0, 300) }));
  if (denials.length) console.error(`permission denied: ${[...new Set(denials.map((d) => d.tool))].join(', ')}`);
  const extra = denials.length ? { 'denials.json': denials } : {};
  if (r.status !== 0) {
    keep(extra);
    throw new Error(`claude exited ${r.status}${r.stderr ? `: ${String(r.stderr).trim().slice(-500)}` : ''}`);
  }
  let result;
  try {
    if (output === undefined) throw new Error('claude printed no JSON');
    result = extractStructured(output);
  } catch (e) { keep(extra); throw e; }
  const errors = validate(schema, result);
  if (errors.length) { keep(extra); throw new Error(`agent output failed its schema:\n${errors.join('\n')}`); }
  if (denials.length) keep(extra);
  mkdirSync(dirname(outFile) || '.', { recursive: true });
  writeFileSync(outFile, JSON.stringify(result, null, 2));
  return { result, final, denials };
}

/**
 * Pull the schema-checked result out of `claude -p --output-format json`.
 * Newer CLIs print an array of events (the last `type: "result"` one carries the answer); older
 * ones print that result object alone. A JSON block in the prose is only a last resort.
 */
export function extractStructured(output) {
  const envelope = Array.isArray(output) ? output.findLast((e) => e?.type === 'result') ?? {} : output ?? {};
  if (envelope.structured_output && typeof envelope.structured_output === 'object') return envelope.structured_output;
  if (envelope.subtype && envelope.subtype !== 'success') {
    throw new Error(`agent run ended with ${envelope.subtype}${envelope.num_turns ? ` after ${envelope.num_turns} turns` : ''}`);
  }
  const text = String(envelope.result ?? '');
  const fenced = text.match(/```(?:json)?\s*([\s\S]*?)```/);
  try { return JSON.parse(fenced ? fenced[1] : text); } catch { throw new Error('agent returned no structured output'); }
}

async function cmdApply(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const result = readJson(a.result ?? 'result.json');
  const errors = validate(readJson(join(ROOT, 'factory', 'schemas', `${agent}.json`)), result);
  if (errors.length) throw new Error(`refusing to apply invalid output:\n${errors.join('\n')}`);
  const runUrl = process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : undefined;
  // perf.json is written by the factory before perf-sentinel runs; the agent cannot write it.
  const perfFile = join(dirname(String(a.result ?? 'result.json')) || '.', 'perf.json');
  const perf = agent === 'perf-sentinel' && existsSync(perfFile) ? readJson(perfFile) : undefined;
  const effects = planEffects(agent, result, { hop: w.hop, subject: w.subject, data: w.data, perf, runUrl, defaultBranch: a.base ?? 'main' });
  if (a['dry-run']) { console.log(JSON.stringify(effects, null, 2)); return; }
  const gh = client();
  await execute(gh, effects);
  summary(`Applied ${effects.length} effect(s) for ${agent}: ${effects.map((e) => e.op).join(', ')}`);
  // The agents that set a PR's factory statuses: after each, see whether the humans can take over.
  if (w.subject?.type === 'pr' && ['code-reviewer', 'originality-reviewer', 'perf-sentinel'].includes(agent)) {
    const ready = await announceIfReady(gh, w.subject.number, { execute });
    summary(ready.ready ? `#${w.subject.number} is ready for review; reviewers notified` : `#${w.subject.number} not announced: ${ready.reason}`);
  }
}

const git = (args, opts = {}) => {
  const r = spawnSync('git', ['-c', 'core.hooksPath=' + (process.platform === 'win32' ? 'NUL' : '/dev/null'), ...args], { cwd: ROOT, encoding: 'utf8', ...opts });
  if (r.status !== 0) throw new Error(`git ${args[0]} failed: ${r.stderr || r.stdout}`);
  return (r.stdout ?? '').trim();
};

/** Agent job: package the agent's commits (only what origin lacks) for the trusted apply job. */
function cmdBundle(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const result = readJson(a.result ?? 'result.json');
  const plan = pushPlan(agent, result, w.subject);
  const out = String(a.out ?? 'branch.bundle');
  if (!plan) { summary(`${agent}: nothing to push`); return; }
  const ahead = git(['rev-list', '--count', `refs/heads/${plan.local}`, '--not', '--remotes=origin']);
  if (ahead === '0') { summary(`${agent}: ${plan.local} has no new commits`); return; }
  git(['bundle', 'create', out, `refs/heads/${plan.local}`, '--not', '--remotes=origin']);
  summary(`${agent}: bundled ${ahead} commit(s) on ${plan.local} for ${plan.remote}`);
}

/**
 * Apply job (trusted checkout): push an agent's branch. The branch is recomputed here from the
 * agent's validated result, never taken from the agent's workspace.
 */
function cmdPush(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const result = readJson(a.result ?? 'result.json');
  const errors = validate(readJson(join(ROOT, 'factory', 'schemas', `${agent}.json`)), result);
  if (errors.length) throw new Error(`refusing to push for invalid output:\n${errors.join('\n')}`);
  const plan = pushPlan(agent, result, w.subject);
  if (!plan) { summary(`${agent}: no branch to push`); return; }
  const bundle = String(a.bundle ?? 'branch.bundle');
  git(['bundle', 'verify', bundle]);
  git(['fetch', '--no-tags', bundle, `refs/heads/${plan.local}:refs/factory-incoming/${plan.remote}`]);
  // Review fixes add to an existing branch, so they must fast-forward; a fresh branch may be replaced.
  const fastForwardOnly = plan.local === plan.remote && w.subject?.type === 'pr';
  git(['push', ...(fastForwardOnly ? [] : ['--force-with-lease']), 'origin', `refs/factory-incoming/${plan.remote}:refs/heads/${plan.remote}`]);
  summary(`${agent}: pushed ${plan.remote}`);
}

async function cmdDispatch(a) {
  const payload = typeof a.payload === 'string' ? JSON.parse(a.payload) : {};
  if (a.file) payload.notes = readFileSync(String(a.file), 'utf8').slice(0, 60000);
  if (a.build) payload.build = String(a.build);
  const gh = client();
  if (!Number.isInteger(payload.hop)) {
    // A CI failure on an agent's push continues that chain's hop count; a human's push starts at 0.
    const actor = a.actor ? { login: String(a.actor), type: String(a.actor).endsWith('[bot]') ? 'Bot' : 'User' } : null;
    if (a.thread && actor && classifySender(actor) !== 'human') payload.hop = latestHop(await threadTexts(gh, Number(a.thread)));
    else payload.hop = Number(process.env.SKID_FACTORY_HOP ?? 0);
  }
  await execute(gh, [{ op: 'dispatch', type: a.type, payload }]);
  summary(`Dispatched ${a.type} (hop ${payload.hop})`);
}

async function cmdLabels() {
  const gh = client();
  const existing = new Map((await gh.paged('/repos/{repo}/labels')).map((l) => [l.name, l]));
  for (const l of LABEL_SPECS) {
    const cur = existing.get(l.name);
    if (!cur) { await gh.req('POST', '/repos/{repo}/labels', l); console.log(`created ${l.name}`); }
    else if (cur.color !== l.color || (cur.description ?? '') !== l.description) {
      await gh.req('PATCH', `/repos/{repo}/labels/${encodeURIComponent(l.name)}`, { color: l.color, description: l.description });
      console.log(`updated ${l.name}`);
    }
  }
}

const COMMANDS = { route: cmdRoute, run: cmdRun, apply: cmdApply, bundle: cmdBundle, push: cmdPush, dispatch: cmdDispatch, labels: cmdLabels };

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const a = args(process.argv.slice(2));
  const cmd = COMMANDS[a._[0]];
  if (!cmd) { console.error(`usage: factory/cli.mjs <${Object.keys(COMMANDS).join('|')}>`); process.exit(64); }
  Promise.resolve(cmd(a)).catch((e) => { console.error(e.message); process.exit(1); });
}
