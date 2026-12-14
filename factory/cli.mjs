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

import { readFileSync, writeFileSync, appendFileSync, mkdirSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { route, classifySender, ROSTER } from './lib/routes.mjs';
import { incomingHop, nextHop, marker, latestHop } from './lib/hop.mjs';
import { validate } from './lib/validate.mjs';
import { planEffects, isFactoryBranch, pushTarget } from './lib/effects.mjs';
import { buildPrompt, TOOLS } from './lib/prompts.mjs';
import { client, threadTexts, prFiles, execute } from './lib/github.mjs';
import { LABELS, MAX_HOPS } from './lib/config.mjs';
import { LABEL_SPECS } from './lib/labels.mjs';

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
  const decision = route(event, payload, { files });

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

function cmdRun(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const schemaPath = join(ROOT, 'factory', 'schemas', `${agent}.json`);
  const prompt = buildPrompt(agent, { subject: w.subject, hop: w.hop, event: w.event, data: w.data });
  const claudeArgs = [
    '-p', prompt,
    '--plugin-dir', join(ROOT, 'plugins', 'skid-factory'),
    '--agent', `skid-factory:${agent}`,
    '--model', a.model ?? w.model ?? ROSTER[agent].model,
    '--effort', a.effort ?? w.effort ?? ROSTER[agent].effort,
    '--output-format', 'json',
    '--json-schema', readFileSync(schemaPath, 'utf8'),
    '--permission-mode', 'dontAsk',
    '--allowedTools', TOOLS[agent].join(','),
    '--max-turns', String(a['max-turns'] ?? 60),
  ];
  const env = { ...process.env, SKID_FACTORY_AGENT: agent, SKID_FACTORY_HOP: String(w.hop) };
  const r = spawnSync(process.env.CLAUDE_BIN ?? 'claude', claudeArgs, { cwd: ROOT, env, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, shell: false });
  if (r.error) throw r.error;
  if (r.status !== 0) {
    console.error(r.stderr);
    throw new Error(`claude exited ${r.status}`);
  }
  const outFile = a.out ?? 'result.json';
  mkdirSync(dirname(outFile) || '.', { recursive: true });
  // The raw transcript can quote issue text and tool output, and artifacts on this public repo
  // are readable, so keep it only when the run fails and it is needed for diagnosis.
  const keepTranscript = () => writeFileSync(join(dirname(outFile) || '.', 'claude-output.json'), r.stdout);
  let output, final, result;
  try {
    output = JSON.parse(r.stdout);
    final = (Array.isArray(output) ? output.findLast((e) => e?.type === 'result') : output) ?? {};
    result = extractStructured(output);
  } catch (e) { keepTranscript(); throw e; }
  const errors = validate(readJson(schemaPath), result);
  if (errors.length) { keepTranscript(); throw new Error(`agent output failed its schema:\n${errors.join('\n')}`); }
  writeFileSync(outFile, JSON.stringify(result, null, 2));
  summary(`${agent} finished (hop ${w.hop}); est. cost $${final.total_cost_usd ?? '?'}`);
}

/** claude -p --output-format json puts schema output in structured_output; fall back to a JSON block in result. */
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
  const effects = planEffects(agent, result, { hop: w.hop, subject: w.subject, data: w.data, runUrl, defaultBranch: a.base ?? 'main' });
  if (a['dry-run']) { console.log(JSON.stringify(effects, null, 2)); return; }
  await execute(client(), effects);
  summary(`Applied ${effects.length} effect(s) for ${agent}: ${effects.map((e) => e.op).join(', ')}`);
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
  const branch = pushTarget(agent, result, w.subject);
  const out = String(a.out ?? 'branch.bundle');
  if (!branch) { summary(`${agent}: nothing to push`); return; }
  const ahead = git(['rev-list', '--count', `refs/heads/${branch}`, '--not', '--remotes=origin']);
  if (ahead === '0') { summary(`${agent}: ${branch} has no new commits`); return; }
  git(['bundle', 'create', out, `refs/heads/${branch}`, '--not', '--remotes=origin']);
  summary(`${agent}: bundled ${ahead} commit(s) on ${branch}`);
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
  const branch = pushTarget(agent, result, w.subject);
  if (!branch) { summary(`${agent}: no branch to push`); return; }
  const bundle = String(a.bundle ?? 'branch.bundle');
  git(['bundle', 'verify', bundle]);
  git(['fetch', '--no-tags', bundle, `refs/heads/${branch}:refs/factory-incoming/${branch}`]);
  git(['push', '--force-with-lease', 'origin', `refs/factory-incoming/${branch}:refs/heads/${branch}`]);
  summary(`${agent}: pushed ${branch}`);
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
