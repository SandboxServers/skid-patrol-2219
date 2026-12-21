// Infrastructure failures: a broken runner, not a broken game or a broken agent.
//
// Pure: no GitHub, no filesystem, no shell. The preflight (scripts/setup/preflight.ps1) prints CHECK lines and a
// JSON summary; this module turns them, or a mid-run error text, into one named class with a recovery. The
// finalizer, the route for `infra.retry`, the scorecard and the workflows all read the same table from here.
//
// Nothing in this module wakes an agent or spends a model call. A class with no automatic recovery names a human.

import { win32, posix } from 'node:path';
import { sanitize } from './outcome.mjs';

/** Every class a preflight or a mid-run signature can produce. `unknown` is the fallback: it never retries. */
export const INFRA_CLASSES = Object.freeze([
  'workspace_corrupt', 'stale_process', 'port_conflict', 'lore_behind', 'disk_low', 'tooling_missing',
  'lore_sync_failed', 'manifest_invalid', 'unknown',
]);

/** A wake gets at most this many runner attempts in total: the first run, and one automatic retry. */
export const MAX_INFRA_ATTEMPTS = 2;

/**
 * The recovery table. `scope`: `slot` when the fault sits in one runner slot's checkout (a sibling slot on the same
 * host can take the retry); `host` when the fault is on the whole host or the shared install, so a sibling slot would
 * fail the same way and nothing is retried. `clean`: the workflow cleans the checkout on the same runner before the
 * retry. `retry`: one automatic retry on another slot is allowed (only ever for `scope: slot`). `human`: who acts when
 * no automatic recovery is possible.
 */
export const RECOVERY = Object.freeze({
  workspace_corrupt: { scope: 'slot', clean: true, retry: true, human: 'a human checks the named runner\'s checkout and disk; the factory already cleaned it once' },
  stale_process: { scope: 'host', clean: false, retry: false, human: 'a human stops the foreign editor or build process on the named host; the factory never stops a process it did not start' },
  port_conflict: { scope: 'host', clean: false, retry: false, human: 'a human frees the MCP port on the named host; sibling slots share the host\'s port range' },
  lore_behind: { scope: 'host', clean: false, retry: false, human: 'a human runs `lore sync` on the named host; the shared Lore workspace is behind for every slot' },
  disk_low: { scope: 'host', clean: false, retry: false, human: 'a human frees disk space on the named host; the same class would repeat on every slot' },
  tooling_missing: { scope: 'host', clean: false, retry: false, human: 'a human installs or fixes the named tool on the named host; the same class would repeat on every slot' },
  lore_sync_failed: { scope: 'host', clean: false, retry: false, human: 'a human runs the Lore sync on the named host; the shared workspace is what failed' },
  manifest_invalid: { scope: 'host', clean: false, retry: false, human: 'a human fixes lore-manifest.json on the work branch; the same manifest would fail on every runner' },
  unknown: { scope: 'host', clean: false, retry: false, human: 'a maintainer reads the preflight output in the run log' },
});

/** The workflow step that failed before the agent started, mapped to its class. Unmapped steps are `unknown`. */
export const STEP_CLASS = Object.freeze({
  lore: 'lore_sync_failed',
  manifest: 'manifest_invalid',
  validate: 'lore_behind',
  preflight: 'unknown',
});

/** Which preflight check reports which class. Stage 0 uses the same ids for the checks it repeats. */
export const CHECK_CLASS = Object.freeze({
  workspace: 'workspace_corrupt',
  git: 'workspace_corrupt',
  clock: 'workspace_corrupt',
  disk: 'disk_low',
  unreal_install: 'tooling_missing',
  tools: 'tooling_missing',
  stale_editor: 'stale_process',
  mcp_port: 'port_conflict',
  lore: 'lore_behind',
  lore_sync: 'lore_sync_failed',
  lore_cli: 'tooling_missing',
});

/** The factory's reason sentence per class: plain words, no paths, no logs. */
const REASON = Object.freeze({
  workspace_corrupt: 'the runner\'s checkout or workspace is damaged, so no model call was made.',
  stale_process: 'a process left over from an earlier run holds files in this checkout, so no model call was made.',
  port_conflict: 'the editor\'s MCP port is answered by an editor this run does not own, so no model call was made.',
  lore_behind: 'the runner\'s Lore workspace lacks revisions the manifest names, so no model call was made.',
  disk_low: 'the runner is short of free disk space, so no model call was made.',
  tooling_missing: 'a required tool is missing or too old on the runner, so no model call was made.',
  lore_sync_failed: 'the Lore sync for this runner failed before the agent started, so no model call was made.',
  manifest_invalid: 'the lore-manifest.json named by the work branch is missing or invalid, so no model call was made.',
  unknown: 'the runner failed a check the factory does not recognise, so no model call was made.',
});

/**
 * The text that recognises each real signature. Order matters: the first match wins. `check` names the preflight
 * check the signature belongs to, so a mid-run failure reads the same as a preflight failure.
 */
export const SIGNATURES = Object.freeze([
  { pattern: /fatal: not a git repository/i, check: 'git' },
  { pattern: /index\.lock['"]?:?\s*File exists|Unable to create .*index\.lock/i, check: 'git' },
  // A locked module DLL: the linker's LNK1104 ("cannot open file ... UnrealEditor-*.dll") or the copy's "being used by another process".
  { pattern: /LNK1104[^\n]*(?:UnrealEditor|UnrealBuildTool)[^\n]*\.dll|(?:UnrealEditor|UnrealBuildTool)[^\n]*\.dll[^\n]*(?:being used by another process|locked|access to the path .* is denied)/i, check: 'stale_editor' },
  { pattern: /(?:cannot bind|cannot validate)[^\n]*['"]?Since['"]?|Since\s*(?:is|=)?\s*['"]{2}/i, check: 'clock' },
  { pattern: /MCP port \d+ (?:is )?(?:answered|in use) by (?:another|a foreign|an unowned) editor/i, check: 'mcp_port' },
  // The Lore sync script names both revisions when it cannot reach the wanted one (#198): the sync failed, not the mirror.
  { pattern: /lore sync failed: wanted [^\s.]+ found [^\s.]+/i, check: 'lore_sync' },
  { pattern: /lore revision \S+ (?:is )?(?:missing|not found)/i, check: 'lore' },
  { pattern: /No space left on device|not enough space on the disk/i, check: 'disk' },
  { pattern: /(?:pwsh|node|git|claude)(?:\.exe)?: (?:command not found|not found)|is not recognized as (?:the name of )?a cmdlet/i, check: 'tools' },
]);

/**
 * The class and recovery for one check, with the reason and the next step as readers see them.
 * `midRun` marks a signature found at finalization (a push or apply step failed). No clean runs at finalization, so
 * a mid-run failure never claims `cleaned`: its recovery is `retried` when one retry is allowed, `human` otherwise.
 */
export function describeClass(cls, { check = null, runner = null, slot = null, host = null, infraAttempt = 1, pool = null, midRun = false, detail = null } = {}) {
  const c = INFRA_CLASSES.includes(cls) ? cls : 'unknown';
  const decision = retryDecision({ class: c, infraAttempt, host, slot, runner, pool });
  const recovery = midRun && decision.recovery === 'cleaned' ? 'retried' : decision.recovery;
  const where = check ? ` (check \`${sanitize(check, 40)}\`)` : '';
  return {
    class: c,
    scope: RECOVERY[c].scope,
    check: check ? sanitize(check, 40) : null,
    runner: runner ? sanitize(runner, 60) : null,
    host: host ? sanitize(host, 60) : null,
    slot: slot ? sanitize(slot, 40) : null,
    infra_attempt: infraAttempt,
    recovery,
    retry: decision.retry,
    exclude: decision.exclude,
    target_label: decision.target_label,
    mid_run: midRun === true,
    reason: `${REASON[c]}${where}`.trim(),
    next_step: decision.retry ? null : decision.next,
    // Only set for a sync failure: the two revisions, each 64 hex or `unknown`. Never raw log text.
    ...(detail ? { detail: { wanted: revisionOrUnknown(detail.wanted), found: revisionOrUnknown(detail.found) } } : {}),
  };
}

/** A revision as the sync reports it: 64 hex, or `unknown`. Anything else is dropped, so no log text reaches a comment. */
function revisionOrUnknown(v) {
  return typeof v === 'string' && /^[0-9a-f]{64}$/i.test(v) ? v.toLowerCase() : 'unknown';
}

/**
 * Parse preflight output: `CHECK <id> ok|fail|warn <detail>` lines and one JSON summary line. Tolerant: a line
 * that is neither is ignored, and a missing summary is reported as `summary: null`.
 */
export function parsePreflight(text = '') {
  const checks = [];
  let summary = null;
  for (const raw of String(text).split(/\r?\n/)) {
    const line = raw.trim();
    const m = /^CHECK\s+(\S+)\s+(ok|fail|warn)\b\s*(.*)$/.exec(line);
    if (m) { checks.push({ id: m[1], status: m[2], detail: m[3] ?? '' }); continue; }
    if (line.startsWith('{') && line.endsWith('}')) {
      try { const v = JSON.parse(line); if (v && typeof v === 'object' && 'ok' in v) summary = v; } catch { /* not ours */ }
    }
  }
  return { checks, summary };
}

/**
 * The runner's slot, resolved once per `infra` call (#93): the explicit --slot flag, then SKID_RUNNER_SLOT (which
 * register-runner.ps1 writes), then SKID_MCP_PORT - 8000 for a runner registered before that variable existed.
 * Returns null when none of them is set, so a build runner with no editor port has no slot.
 */
export function runnerSlot(flag, env = {}) {
  if ((typeof flag === 'string' || typeof flag === 'number') && String(flag) !== '') return String(flag);
  if (env.SKID_RUNNER_SLOT) return String(env.SKID_RUNNER_SLOT);
  const port = Number(env.SKID_MCP_PORT);
  if (Number.isInteger(port) && port >= 8000) return String(port - 8000);
  return null;
}

/**
 * Classify a preflight result. Returns null when every check passed (warnings do not block). A failed check maps to
 * its class; a run that printed no summary, or failed without a known check, is `unknown`.
 */
export function classifyPreflight(text, ctx = {}) {
  const { checks, summary } = parsePreflight(text);
  const failed = checks.filter((c) => c.status === 'fail');
  if (!failed.length && summary?.ok === true) return null;
  if (!failed.length) return describeClass('unknown', { ...ctx, check: 'preflight' });
  const first = failed[0];
  return describeClass(CHECK_CLASS[first.id] ?? 'unknown', { ...ctx, check: first.id });
}

/**
 * Classify a pre-agent step that failed with no agent-started marker (see STEP_CLASS). The class names the step, never
 * its log text, so the comment built from it carries no raw output. An unmapped step is `unknown`.
 */
export function classifyStep(step) {
  return Object.prototype.hasOwnProperty.call(STEP_CLASS, step) ? STEP_CLASS[step] : 'unknown';
}

/**
 * Classify an error text from a step that already started (a checkout, a compile, an apply). Returns null when no
 * infrastructure signature matches: such a failure keeps its game or agent outcome.
 */
export function classifyText(text, ctx = {}) {
  if (typeof text !== 'string' || !text) return null;
  for (const sig of SIGNATURES) {
    if (sig.pattern.test(text)) {
      const detail = sig.check === 'lore_sync' ? syncDetail(text) : null;
      return describeClass(CHECK_CLASS[sig.check] ?? 'unknown', { ...ctx, check: sig.check, detail });
    }
  }
  return null;
}

/**
 * The wanted and found revisions from a sync failure line (`lore sync failed: wanted <rev> found <rev>`), or null when
 * the text has none. Each value is 64 hex or `unknown` (the sync prints `unknown` when it could not read the workspace).
 */
export function syncDetail(text) {
  const m = /lore sync failed: wanted ([^\s.]+) found ([^\s.]+)/i.exec(String(text ?? ''));
  return m ? { wanted: revisionOrUnknown(m[1]), found: revisionOrUnknown(m[2]) } : null;
}

/** The runner label a sibling slot exposes, as the operator lists it in FACTORY_RUNNER_SLOTS. */
export const RUNNER_LABEL_RE = /^[A-Za-z0-9._-]{1,60}$/;

/**
 * Parse the FACTORY_RUNNER_SLOTS repo variable: a JSON array of `{ host, slot, label }`. Tolerant: anything that is
 * not such an array yields an empty pool, which means no sibling is known and a slot-level failure is not retried.
 * Entries without a usable slot or label are dropped; duplicates are removed.
 */
export function parseRunnerPool(input) {
  let list = input;
  if (typeof input === 'string') {
    if (!input.trim()) return [];
    try { list = JSON.parse(input); } catch { return []; }
  }
  if (!Array.isArray(list)) return [];
  const out = [];
  const seen = new Set();
  for (const e of list) {
    if (!e || typeof e !== 'object' || Array.isArray(e)) continue;
    const host = typeof e.host === 'string' && e.host.length > 0 && e.host.length <= 60 ? e.host : null;
    const slot = typeof e.slot === 'string' || typeof e.slot === 'number' ? String(e.slot) : null;
    const label = typeof e.label === 'string' && RUNNER_LABEL_RE.test(e.label) ? e.label : null;
    if (!slot || slot.length > 40 || !label) continue;
    const key = `${host ?? ''}\u0000${slot}\u0000${label}`;
    if (seen.has(key)) continue;
    seen.add(key);
    out.push({ host, slot, label });
  }
  return out;
}

/**
 * Should this infrastructure failure be retried once, on another runner slot? Only a `scope: slot` class can be
 * retried, and only to a pool entry that is not the failed {host, slot}. A host-level class never retries: a sibling
 * slot on the same host would fail the same way. With no eligible entry the retry is refused and the decision says so.
 * The retry never changes the hop or the fix round, and `MAX_INFRA_ATTEMPTS` bounds the chain.
 */
export function retryDecision({ class: cls, infraAttempt = 1, host = null, slot = null, runner = null, pool = null } = {}) {
  const rec = RECOVERY[cls] ?? RECOVERY.unknown;
  const excluded = { host: host ?? null, slot: slot ?? null };
  const none = (next) => ({ retry: false, recovery: 'human', exclude: excluded, target_label: null, next });
  if (!rec.retry || rec.scope !== 'slot') return none(rec.human);
  if (infraAttempt >= MAX_INFRA_ATTEMPTS) return none('the retry failed too; a human checks the runners before the next run');
  if (slot == null) return none('no eligible runner: this run did not record its slot, so no sibling slot can be chosen; a human checks the runner');
  // A pool entry is the failed slot when its slot matches and its host is the same (ignoring case, as typed by hand) or unknown on either side.
  const sameHost = (a, b) => String(a).toLowerCase() === String(b).toLowerCase();
  const isFailed = (e) => e.slot === String(slot) && (host == null || e.host == null || sameHost(e.host, host));
  const eligible = (Array.isArray(pool) ? pool : []).filter((e) => e && typeof e.label === 'string' && !isFailed(e));
  if (!eligible.length) {
    return none('no eligible runner: FACTORY_RUNNER_SLOTS lists no other slot for this class; a human adds a slot label or checks this runner');
  }
  return { retry: true, recovery: rec.clean ? 'cleaned' : 'retried', exclude: excluded, target_label: eligible[0].label, next: null };
}

/**
 * The path guard for a workspace clean. A target may be cleaned only when it is strictly inside the runner's work
 * root and does not touch the Lore workspace (equal to it, inside it, or containing it). Returns { ok, reason }.
 */
export function guardCleanPath(target, { workRoot, lore = null } = {}) {
  if (typeof target !== 'string' || !target) return { ok: false, reason: 'no target path' };
  if (typeof workRoot !== 'string' || !workRoot) return { ok: false, reason: 'no work root' };
  const win = /^[a-z]:[\\/]|\\/i.test(workRoot) || /^[a-z]:[\\/]/i.test(target);
  const p = win ? win32 : posix;
  // One path flavour for the whole comparison: the host's `resolve` would mix a Windows drive into POSIX paths.
  const norm = (s) => (win ? p.resolve(s).toLowerCase() : p.resolve(s));
  const t = norm(target);
  const root = norm(workRoot);
  const rel = p.relative(root, t);
  if (!rel || rel.startsWith('..') || (win ? /^[a-z]:/i.test(rel) : p.isAbsolute(rel))) {
    return { ok: false, reason: 'the target is not strictly inside the runner work root' };
  }
  if (lore) {
    const l = norm(lore);
    const toLore = p.relative(l, t);
    const loreInside = toLore === '' || (!toLore.startsWith('..') && !(win ? /^[a-z]:/i.test(toLore) : p.isAbsolute(toLore)));
    const loreContained = p.relative(t, l);
    const containsLore = loreContained === '' || (!loreContained.startsWith('..') && !(win ? /^[a-z]:/i.test(loreContained) : p.isAbsolute(loreContained)));
    if (loreInside || containsLore) return { ok: false, reason: 'the target overlaps the Lore workspace' };
  }
  return { ok: true, reason: 'inside the work root, clear of the Lore workspace' };
}

/**
 * Telemetry fields an infrastructure run adds to its ledger entry. A preflight failure never reached the model, so
 * its model calls and cost are zero. A mid-run failure happened after the model ran: `run` (the run.json the job wrote)
 * keeps its real model calls and cost, so the scorecard does not lose the spend.
 */
export function infraTelemetry(cls, { runner = null, slot = null, run = null } = {}) {
  const spent = cls.mid_run === true
    ? { model_calls: Number(run?.model_calls) || 0, cost_usd: Number(run?.cost_usd) || 0 }
    : { model_calls: 0, cost_usd: 0 };
  return {
    outcome: 'infrastructure_failed',
    infra: {
      class: cls.class, check: cls.check, runner: cls.runner ?? runner, slot: cls.slot ?? slot,
      recovery: cls.recovery, infra_attempt: cls.infra_attempt,
      ...(cls.detail ? { detail: cls.detail } : {}),
    },
    ...spent,
  };
}

/**
 * The runner fields every self-hosted run carries, healthy or not (#93): which runner and slot ran it and on which
 * attempt. `infra.class` is null for a healthy run, so runnerHealth counts it as a preflight that passed, and
 * `infra_attempt` 2 on a healthy run counts as a retry that landed.
 */
export function runnerStamp({ runner, slot = null, infraAttempt = 1, recovery = null } = {}) {
  const name = runner ? String(runner) : null;
  const slotId = slot == null || slot === '' ? null : String(slot);
  const attempt = Number.isInteger(infraAttempt) && infraAttempt > 0 ? infraAttempt : 1;
  // `cleaned` on a healthy run: the preflight failed, the guarded clean repaired the checkout, and the re-check passed
  // on this same runner, so the job went on without a retry (#93). Any other value is no recovery.
  const rec = recovery === 'cleaned' ? 'cleaned' : null;
  return {
    runner: name, slot: slotId, infra_attempt: attempt,
    infra: { class: null, check: null, runner: name, slot: slotId, recovery: rec, infra_attempt: attempt },
  };
}

/**
 * The per-runner health rows for the scorecard report. `runs` are ledger entries; an entry counts as a preflight
 * when it carries a runner. Sorted by runner name.
 */
export function runnerHealth(runs = []) {
  const rows = new Map();
  const row = (runner, slot) => {
    const key = `${runner}\u0000${slot ?? ''}`;
    if (!rows.has(key)) rows.set(key, { runner, slot: slot ?? null, preflights: 0, failures: {}, cleaned: 0, retries_landed: 0, time_lost_s: 0, last_healthy: null });
    return rows.get(key);
  };
  for (const r of Array.isArray(runs) ? runs : []) {
    const infra = r?.infra;
    const runner = infra?.runner ?? r?.runner;
    if (!runner) continue;
    const x = row(String(runner), infra?.slot ?? r?.slot ?? null);
    x.preflights += 1;
    if (r.outcome === 'infrastructure_failed' && infra) {
      x.failures[infra.class] = (x.failures[infra.class] ?? 0) + 1;
      x.time_lost_s += Number(r.wall_s) || 0;
      if (infra.recovery === 'cleaned') x.cleaned += 1;
    } else {
      // A healthy run that got there after a clean counts as a recovery that worked (#93).
      if (infra?.recovery === 'cleaned') x.cleaned += 1;
      if (infra?.infra_attempt === 2) x.retries_landed += 1;
      const at = typeof r.at === 'string' ? r.at : null;
      if (at && (!x.last_healthy || at > x.last_healthy)) x.last_healthy = at;
    }
  }
  return [...rows.values()]
    .map((x) => ({ ...x, time_lost_s: Math.round(x.time_lost_s) }))
    .sort((a, b) => (a.runner < b.runner ? -1 : a.runner > b.runner ? 1 : (a.slot ?? '') < (b.slot ?? '') ? -1 : 1));
}

/**
 * The one human-facing comment for an infrastructure failure. Plain words, the class, the reason and the next step.
 * It never carries raw log text: the reason comes from the table above.
 */
export function renderInfraComment({ agent, cls, retried = false }) {
  const who = agent ? `**${sanitize(agent, 60)}** ` : '';
  const head = `🛠 ${who}\`infrastructure_failed\`: ${cls.reason}`;
  const did = cls.recovery === 'cleaned' && retried
    ? 'The factory cleaned the checkout and queued one retry on another runner.'
    : cls.recovery === 'retried' && retried ? 'The factory queued one retry on another runner.' : '';
  const syncLine = cls.detail ? `The Lore sync wanted revision ${cls.detail.wanted} and found ${cls.detail.found}.` : '';
  const next = retried ? 'none unless the retry fails.' : (cls.next_step ?? RECOVERY[cls.class]?.human ?? 'a maintainer reads the run log.');
  return [head, syncLine, did, `**Next step:** ${next}`].filter(Boolean).join('\n\n');
}
