// The approved contract: the design brief and module plan an implementation is held to.
//
// When a human adds spec:approved, the route job pins the brief and plan comments by id and SHA-256 in
// a comment of its own. Every later run on that issue, or on a pull request that implements it
// (implementer, tests, review fixes, build fixes, code review), gets those comments in full, checked
// against the pin. If a pinned comment is gone or was edited after approval, the run stops with a
// reason instead of working from a contract nobody approved.

import { createHash } from 'node:crypto';
import { factoryBotLogin } from './config.mjs';

export const BRIEF_HEADING = /^## Design brief[ \t]*$/m;
export const PLAN_HEADING = /^## Module plan[ \t]*$/m;
const PIN_RE = /<!--\s*skid-factory:contract\s+brief=(\d+):([0-9a-f]{64})\s+plan=(?:(\d+):([0-9a-f]{64})|none)\s*-->/;

const MEMBER_ROLES = new Set(['OWNER', 'MEMBER', 'COLLABORATOR']);
const projectVoice = (c, bot) => MEMBER_ROLES.has(c?.association) || c?.author === bot;

export const sha256 = (text) => createHash('sha256').update(String(text ?? ''), 'utf8').digest('hex');

/**
 * The newest brief and plan on an issue: comments by the factory or a project member that carry the
 * `## Design brief` / `## Module plan` heading. Outside voices can never supply the contract.
 */
export function findSpec(context, { bot = factoryBotLogin() } = {}) {
  const comments = (context?.comments ?? []).filter((c) => projectVoice(c, bot));
  const newest = (re) => {
    const c = comments.findLast((m) => re.test(m.body ?? ''));
    return c ? { id: c.id, sha256: sha256(c.body), body: c.body, author: c.author } : null;
  };
  return { brief: newest(BRIEF_HEADING), plan: newest(PLAN_HEADING) };
}

/** The hidden marker the factory posts at approval. */
export function pinMarker({ brief, plan }) {
  if (!brief?.id) throw new Error('cannot pin a contract without a brief');
  return `<!-- skid-factory:contract brief=${brief.id}:${brief.sha256} plan=${plan?.id ? `${plan.id}:${plan.sha256}` : 'none'} -->`;
}

export function parsePin(text) {
  const m = PIN_RE.exec(String(text ?? ''));
  if (!m) return null;
  return { brief: { id: Number(m[1]), sha256: m[2] }, plan: m[3] ? { id: Number(m[3]), sha256: m[4] } : null };
}

/** The latest pin on the issue. Only the factory's own comments count: anyone can type a marker. */
export function latestPin(context, { bot = factoryBotLogin() } = {}) {
  for (const c of [...(context?.comments ?? [])].reverse()) {
    if (c.author !== bot) continue;
    const pin = parsePin(c.body);
    if (pin) return pin;
  }
  return null;
}

/** The comment that pins a contract at approval: says what was approved, and carries the marker. */
export function pinComment(spec, approver) {
  const ref = (p, what) => (p ? `- ${what}: comment ${p.id} (sha256 \`${p.sha256.slice(0, 12)}\`)` : `- ${what}: none`);
  return [
    `**Contract pinned** at approval${approver ? ` by @${approver}` : ''}. Every factory run on this issue and its pull requests works from exactly these comments:`,
    ref(spec.brief, 'Design brief'),
    ref(spec.plan, 'Module plan'),
    'If either is edited, the factory stops instead of using it. To change the contract, edit it, then remove and re-add `spec:approved`.',
    pinMarker(spec),
  ].join('\n\n');
}

/**
 * The contract a run works from.
 * - With a pin: the pinned comments, verified by hash. Missing or edited ones stop the run.
 * - Without one (a human's PR, or an issue approved before pinning existed): the newest brief and plan,
 *   unverified, so the agent still sees them whole.
 * @param {{ requireBrief?: boolean, requirePlan?: boolean }} needs what this run cannot do without
 * @returns {{ ok: true, brief, plan, pinned: boolean } | { ok: false, reason: string }}
 */
export function resolveContract(context, { pin, bot = factoryBotLogin(), requireBrief = false, requirePlan = false } = {}) {
  pin ??= latestPin(context, { bot });
  const byId = new Map((context?.comments ?? []).map((c) => [Number(c.id), c]));
  let brief = null;
  let plan = null;
  if (pin) {
    const take = (p, what) => {
      if (!p) return { part: null };
      const c = byId.get(Number(p.id));
      if (!c) return { error: `the ${what} pinned at approval (comment ${p.id}) is no longer on issue #${context?.number}` };
      if (sha256(c.body) !== p.sha256) return { error: `the ${what} (comment ${p.id}) was edited after approval; re-approve it (remove and re-add spec:approved) so the factory works from what a human approved` };
      return { part: { id: c.id, sha256: p.sha256, body: c.body, author: c.author } };
    };
    const b = take(pin.brief, 'design brief');
    if (b.error) return { ok: false, reason: b.error };
    const p = take(pin.plan, 'module plan');
    if (p.error) return { ok: false, reason: p.error };
    brief = b.part;
    plan = p.part;
  } else {
    ({ brief, plan } = findSpec(context, { bot }));
  }
  if (requireBrief && !brief) return { ok: false, reason: `issue #${context?.number} has no design brief` };
  if (requirePlan && !plan) return { ok: false, reason: `issue #${context?.number} is a systems issue with no module plan` };
  return { ok: true, brief, plan, pinned: Boolean(pin) };
}
