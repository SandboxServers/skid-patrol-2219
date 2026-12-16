// Work packages: validation, rendering and markers for decomposed plans (#92, docs/factory.md#decomposition).
// Pure and deterministic: no model, no network. apply validates the architect's plan before posting it, route
// re-validates the pinned plan before it refuses or sends work to the decompose step, and decompose.mjs trusts
// nothing it did not validate here.

import { DECOMPOSITION, LABELS } from './config.mjs';

export const PACKAGE_ID_RE = /^WP[0-9]+$/;
const BLOCK_RE = /<!-- skid-factory:work-packages (\{[\s\S]*?\}) -->/g;
const CHILD_RE = /<!-- skid-factory:package parent=(\d+) id=(WP[0-9]+) plan=([0-9a-f]{64}|none) -->/;

/**
 * Neutralise HTML comment delimiters in model-written prose before it goes into a factory comment. A model's text
 * can then never open or close a hidden marker, so only the factory's own marker (appended last) is a real one.
 */
export function defangMarkers(text) {
  return String(text ?? '').replace(/<!--/g, '&lt;!--').replace(/-->/g, '--&gt;');
}

/**
 * Check a plan's execution data and work packages against the rules in section 2 of the brief.
 * Returns { ok, decomposed, failures: [{ rule, message }], order }. `order` is the package ids in a valid
 * dependency order (lowest id first among the ready ones), or [] when the plan is not decomposed or invalid.
 */
export function validatePlan(execution, packages) {
  const failures = [];
  const fail = (rule, message) => failures.push({ rule, message });
  const list = Array.isArray(packages) ? packages : [];
  const hasPackages = packages !== undefined && packages !== null && list.length > 0;

  if (!execution) {
    if (hasPackages) fail('execution-missing', 'work packages are present but the plan has no execution data');
    return done(failures, false, []);
  }

  const turns = execution.estimated_turns;
  const required = execution.decomposition_required === true;
  if (typeof turns === 'number' && turns > DECOMPOSITION.decomposeAboveTurns && !required) {
    fail('oversized-not-flagged', `estimated ${turns} turns is above ${DECOMPOSITION.decomposeAboveTurns}, so decomposition_required must be true`);
  }
  if (required) {
    if (list.length < DECOMPOSITION.minPackages || list.length > DECOMPOSITION.maxPackages) {
      fail('package-count', `decomposition_required needs ${DECOMPOSITION.minPackages}-${DECOMPOSITION.maxPackages} packages, found ${list.length}`);
    }
  } else if (hasPackages) {
    fail('packages-without-decomposition', 'work packages are present but decomposition_required is false');
  }
  if (!required) return done(failures, false, []);

  const ids = new Set();
  const titles = new Set();
  for (const [i, p] of list.entries()) {
    const at = `package ${i + 1}`;
    if (typeof p?.id !== 'string' || !PACKAGE_ID_RE.test(p.id)) {
      fail('id-format', `${at}: id must match ^WP[0-9]+$`);
    } else if (ids.has(p.id)) {
      fail('id-unique', `${p.id}: duplicate id`);
    } else {
      ids.add(p.id);
    }
    const title = typeof p?.title === 'string' ? p.title.trim() : '';
    if (!title) fail('title', `${p?.id ?? at}: title is empty`);
    else if (title.length > DECOMPOSITION.titleMax) fail('title', `${p.id}: title longer than ${DECOMPOSITION.titleMax}`);
    if (title && titles.has(title)) fail('title-unique', `${p.id}: title "${title}" is used by another package`);
    titles.add(title);
    const acc = Array.isArray(p?.acceptance) ? p.acceptance : [];
    if (acc.length < 1 || acc.length > DECOMPOSITION.acceptanceMax || acc.some((a) => typeof a !== 'string' || !a.trim() || a.length > DECOMPOSITION.acceptanceLineMax)) {
      fail('acceptance', `${p?.id ?? at}: needs 1-${DECOMPOSITION.acceptanceMax} acceptance lines of at most ${DECOMPOSITION.acceptanceLineMax} characters`);
    }
    if (!Number.isInteger(p?.estimated_turns) || p.estimated_turns < 1 || p.estimated_turns > DECOMPOSITION.packageMaxTurns) {
      fail('package-turns', `${p?.id ?? at}: estimated_turns must be 1-${DECOMPOSITION.packageMaxTurns}`);
    }
    if (typeof p?.scope !== 'string' || p.scope.length > DECOMPOSITION.scopeMax) {
      fail('scope', `${p?.id ?? at}: scope is missing or longer than ${DECOMPOSITION.scopeMax}`);
    }
  }

  const deps = new Map();
  for (const p of list) {
    const d = Array.isArray(p?.depends_on) ? p.depends_on : [];
    deps.set(p?.id, d);
    for (const dep of d) {
      if (dep === p?.id) fail('self-dependency', `${p.id}: depends on itself`);
      else if (!ids.has(dep)) fail('unknown-dependency', `${p?.id}: depends on ${dep}, which is not a package in this plan`);
    }
  }
  if (list.length && !list.some((p) => (deps.get(p?.id) ?? []).length === 0)) {
    fail('no-root', 'at least one package must have no dependencies');
  }
  // A cycle is reported even when another rule already failed, so the author sees every problem at once.
  // Only unknown or self dependencies make the graph unreadable, so only those skip the check.
  const wellFormed = !failures.some((f) => f.rule === 'unknown-dependency' || f.rule === 'self-dependency');
  const order = wellFormed ? topoOrder([...ids], deps) : [];
  if (wellFormed && order === null) fail('cycle', 'the dependency graph has a cycle');
  return done(failures, true, order ?? []);
}

function done(failures, decomposed, order) {
  return { ok: failures.length === 0, decomposed, failures, order: failures.length ? [] : order };
}

/** Kahn's algorithm, always taking the lowest-numbered ready package, so the order is stable. Null on a cycle. */
export function topoOrder(ids, deps) {
  const num = (id) => Number(id.slice(2));
  const left = new Map(ids.map((id) => [id, new Set(deps.get(id) ?? [])]));
  const out = [];
  while (left.size) {
    const ready = [...left.entries()].filter(([, d]) => d.size === 0).map(([id]) => id).sort((a, b) => num(a) - num(b));
    if (!ready.length) return null;
    const next = ready[0];
    out.push(next);
    left.delete(next);
    for (const d of left.values()) d.delete(next);
  }
  return out;
}

/** The plan's packages in the order the decompose step creates them. Empty for a plan that is not decomposed. */
export function orderedPackages(packages, order) {
  const byId = new Map((packages ?? []).map((p) => [p.id, p]));
  return (order ?? []).map((id) => byId.get(id)).filter(Boolean);
}

/** A markdown table of the packages, for the plan comment. Cells are escaped so titles cannot break the table. */
export function renderPackageTable(packages) {
  const cell = (s) => String(s ?? '').replace(/\|/g, '\\|').replace(/\r?\n/g, ' ');
  const rows = (packages ?? []).map((p) => `| ${cell(p.id)} | ${cell(p.title)} | ${cell((p.depends_on ?? []).join(', ') || '—')} | ${cell(p.estimated_turns)} | ${cell((p.acceptance ?? []).join(' ; '))} |`);
  return ['| Package | Title | Depends on | Turns | Acceptance |', '| --- | --- | --- | --- | --- |', ...rows].join('\n');
}

/** Hidden machine block for the plan comment. Escapes < and > so no value can close the comment early. */
export function workPackagesMarker({ execution, work_packages }) {
  const json = JSON.stringify({ execution, work_packages: work_packages ?? [] }).replace(/</g, '\\u003c').replace(/>/g, '\\u003e');
  return `<!-- skid-factory:work-packages ${json} -->`;
}

/**
 * Read the hidden block from a plan comment's body. Null when absent, unreadable, or more than one block is present:
 * a comment with two blocks is ambiguous, so it is refused rather than guessed at.
 */
export function parseWorkPackages(text) {
  const blocks = [...String(text ?? '').matchAll(BLOCK_RE)];
  if (blocks.length !== 1) return null;
  try {
    const v = JSON.parse(blocks[0][1]);
    return v && typeof v === 'object' ? { execution: v.execution, work_packages: Array.isArray(v.work_packages) ? v.work_packages : [] } : null;
  } catch {
    return null;
  }
}

/**
 * The work-packages block of a plan comment, with its author checked. Only the factory's bot may write the block.
 * Returns { block } (block is null when the comment has none), or { error } when the block is forged, ambiguous or unreadable.
 * @param comment { body, author } of the plan comment
 * @param bot the factory bot's login
 */
export function planBlockOf(comment, bot) {
  const body = String(comment?.body ?? '');
  const count = [...body.matchAll(BLOCK_RE)].length;
  if (count === 0) return { block: null };
  if (!bot || comment?.author !== bot) return { error: `the plan comment carries a work-packages block but was not written by the factory (author ${comment?.author ?? 'unknown'})` };
  if (count > 1) return { error: 'the plan comment has more than one work-packages block' };
  const block = parseWorkPackages(body);
  if (!block) return { error: 'the work-packages block in the plan comment is unreadable' };
  return { block };
}

/** Marker on each created child's body. */
export function packageMarker({ parent, id, plan }) {
  return `<!-- skid-factory:package parent=${parent} id=${id} plan=${plan ?? 'none'} -->`;
}

/** Parse a child's package marker. Null for an issue that is not a package. */
export function parsePackageMarker(text) {
  const m = CHILD_RE.exec(String(text ?? ''));
  return m ? { parent: Number(m[1]), id: m[2], plan: m[3] } : null;
}

/**
 * A child's package marker, read only from an issue the factory's bot created. A human who copies the marker text
 * into their own issue does not make it a package: null. Used by decompose (existing children), route and approval.
 */
export function packageMarkerOf(body, author, bot) {
  if (!bot || author !== bot) return null;
  return parsePackageMarker(body);
}

/**
 * Whether a plan comment's hidden block says the parent is decomposed. Only a block the factory's bot wrote counts
 * (planBlockOf). A plan that is decomposed but invalid still counts: its work lives in sub-issues, so it is never an
 * implementer's to start. The approval route refuses it with the reason; reconcile just leaves it alone.
 */
export function planIsDecomposed(comment, bot) {
  const { block } = planBlockOf(comment, bot);
  if (!block?.execution) return false;
  return validatePlan(block.execution, block.work_packages).decomposed === true;
}

/**
 * The one rule for whether an approved issue may start work (#176). The approval route, the reconcile planner and the
 * live check on a reconcile dispatch all call it, so they cannot drift apart. Pure: no network, no clock.
 *
 * - A decomposed parent (the factory:decomposed label, or planDecomposed) is never eligible: its work is in sub-issues.
 * - Any other issue is eligible unless it is a work package (packageMarker, already read as bot-authored only).
 * - A work package is eligible only when its blockers were read and none is open. A failed or missing read fails
 *   closed. `error` is set when the read itself failed.
 *
 * @param {object} p
 * @param {string[]} [p.labels] the issue's label names
 * @param {object|null} [p.packageMarker] the parsed marker of a bot-authored child, or null
 * @param {{ open: number[] } | { error: string } | undefined} [p.blockers] native blockers read for a work package
 * @param {boolean} [p.planDecomposed] whether the pinned plan's bot-written block validates as decomposed
 * @returns {{ ok: true } | { ok: false, kind: 'decomposed-parent' | 'blocked' | 'blockers-unreadable', reason: string, open?: number[], error?: string }}
 */
export function approvalEligibility({ labels = [], packageMarker = null, blockers, planDecomposed = false } = {}) {
  if (planDecomposed === true || (labels ?? []).includes(LABELS.decomposed)) {
    return { ok: false, kind: 'decomposed-parent', reason: `is a decomposed parent (${LABELS.decomposed}): its work is in sub-issues` };
  }
  if (!packageMarker) return { ok: true };
  if (blockers?.error) {
    return { ok: false, kind: 'blockers-unreadable', reason: `has blockers that could not be read (${blockers.error})`, error: String(blockers.error) };
  }
  if (!blockers || !Array.isArray(blockers.open)) {
    return { ok: false, kind: 'blockers-unreadable', reason: 'has blockers not read' };
  }
  if (blockers.open.length) {
    return { ok: false, kind: 'blocked', reason: `blocked by ${blockers.open.map((n) => `#${n}`).join(', ')} (open)`, open: blockers.open };
  }
  return { ok: true };
}
