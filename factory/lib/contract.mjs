// The approved contract: the design brief, module plan and any `/amend` amendments an implementation is held to.
//
// When a human adds spec:approved, the route job pins the brief and plan comments by id and SHA-256, and the
// amendments a project member wrote as `/amend` comments, in a comment of its own. Every later run on that
// issue, or on a pull request that implements it (implementer, tests, review fixes, build fixes, code review),
// gets those comments in full, checked against the pin. If a pinned comment is gone or was edited after
// approval, the run stops with a reason instead of working from a contract nobody approved.

import { createHash } from 'node:crypto';
import { factoryBotLogin, AMEND_ROLES } from './config.mjs';

export const BRIEF_HEADING = /^## Design brief[ \t]*$/m;
export const PLAN_HEADING = /^## Module plan[ \t]*$/m;
export const AMEND_RE = /^\/amend(?:[ \t]|$)/;
export const WITHDRAW_RE = /^\/withdraw(?:[ \t]|$)/;
export const AMEND_MAX_COUNT = 10;
export const AMEND_MAX_CHARS = 8000;
export const AMENDMENTS_HEADING = /^## Amendments[ \t]*$/m;
const PIN_RE = /<!--\s*skid-factory:contract\s+brief=(\d+):([0-9a-f]{64})\s+plan=(?:(\d+):([0-9a-f]{64})|none)(?:\s+amend=(none|\d+:[0-9a-f]{64}(?:,\d+:[0-9a-f]{64})*))?\s*-->/;

const MEMBER_ROLES = new Set(['OWNER', 'MEMBER', 'COLLABORATOR']);
const projectVoice = (c, bot) => MEMBER_ROLES.has(c?.association) || c?.author === bot;

export const sha256 = (text) => createHash('sha256').update(String(text ?? ''), 'utf8').digest('hex');

/** First line of a comment, without a trailing carriage return (CRLF comments from web and API clients). */
const firstLine = (body) => String(body ?? '').split(/\r?\n/, 1)[0];

/** A bot's comment: the factory's own login, any `[bot]` login, or a GitHub account of type Bot. */
export const isBotComment = (c, bot = factoryBotLogin()) => c?.author === bot || c?.authorType === 'Bot' || /\[bot\]$/.test(c?.author ?? '');

/** The first line is exactly `/amend` (case-sensitive, nothing before it), optionally followed by text. */
export const isAmendment = (body) => AMEND_RE.test(firstLine(body));
export const isWithdrawn = (body) => WITHDRAW_RE.test(firstLine(body));

/** The requirement an amendment states: the rest of its first line, then the body below. '' when there is none. */
export function amendmentText(body) {
  const s = String(body ?? '');
  const head = firstLine(s).replace(/^\/amend/, '').trim();
  const rest = s.split(/\r?\n/).slice(1).join('\n').trim();
  return [head, rest].filter(Boolean).join('\n');
}

/**
 * Associations that mark a clear outsider. Association alone never grants authority; it only drops these before
 * the live permission check. Every other association (OWNER, MEMBER, COLLABORATOR, NONE, or one the App cannot
 * see for an org member) reaches the live check, which is the only authority.
 */
export const OUTSIDER_ROLES = new Set(['CONTRIBUTOR', 'FIRST_TIMER', 'FIRST_TIME_CONTRIBUTOR']);
export const isClearOutsider = (c) => OUTSIDER_ROLES.has(c?.association);

/**
 * Who may be asked for a live permission check: the author of a `/amend` or `/withdraw`, unless a bot or a clear
 * outsider. Bots and outsiders never reach GitHub.
 */
export const permissionCandidate = (c, bot = factoryBotLogin()) => Boolean(c?.author) && (isAmendment(c.body) || isWithdrawn(c.body)) && !isBotComment(c, bot) && !isClearOutsider(c);

/**
 * A canAmend answer: a live permission verdict `{ allowed, permission }`, or a plain boolean. A boolean names no
 * permission, so its reason says only `below triage`.
 */
const verdictOf = (v) => (typeof v === 'boolean' ? { allowed: v, permission: null } : { allowed: v?.allowed === true, permission: v?.permission ?? null });
const belowTriage = (permission) => (permission ? `below triage (permission: ${permission})` : 'below triage');

/**
 * The amendments on an issue, and why each other `/amend` is not one. Pure: the caller resolves `canAmend`
 * (a live permission lookup, fail closed) and passes it in.
 * @param context  issueContext() result: comments carry id, author, authorType, association, body
 * @param opts.canAmend  (comment) => boolean | { allowed, permission }; default false (fail closed). The
 *   object form is the live answer from resolveAmendPermissions; its permission names the reason.
 * @param opts.bot  the factory bot's login
 * @param opts.isPullRequest  a pull request thread: every `/amend` is ignored there
 * @returns {{ amendments: {id, author, sha256, body, text}[], ignored: {id, author, reason, notify, association?}[],
 *   withdrawn: {id, author}[], overLimit: string|null }}
 *   `ignored` reasons: bot, not a project member, below triage (permission: X), empty, on a pull request.
 *   `association` is set on the two reasons the association or permission decided (not a project member, below
 *   triage): the association the REST list showed, so a notice and the job summary can name it.
 *   A `/withdraw` counts from an author who is not a bot or a clear outsider and whose live permission allows it.
 *   `overLimit` names what is over the limit; nothing is truncated to fit.
 */
export function findAmendments(context, { canAmend = () => false, bot = factoryBotLogin(), isPullRequest = false } = {}) {
  const out = { amendments: [], ignored: [], withdrawn: [], overLimit: null };
  for (const c of context?.comments ?? []) {
    const body = String(c.body ?? '');
    const ignore = (reason, notify, gate = false) => out.ignored.push({ id: c.id, author: c.author, reason, notify, ...(gate ? { association: c.association ?? null } : {}) });
    if (isWithdrawn(body)) {
      if (!isBotComment(c, bot) && !isClearOutsider(c) && verdictOf(canAmend(c)).allowed) out.withdrawn.push({ id: c.id, author: c.author });
      continue;
    }
    if (!isAmendment(body)) continue;
    if (isPullRequest) { ignore('on a pull request', false); continue; }
    if (isBotComment(c, bot)) { ignore('bot', false); continue; }
    if (isClearOutsider(c)) { ignore('not a project member', true, true); continue; }
    const verdict = verdictOf(canAmend(c));
    if (!verdict.allowed) { ignore(belowTriage(verdict.permission), true, true); continue; }
    if (!amendmentText(body)) { ignore('empty', true); continue; }
    out.amendments.push({ id: c.id, author: c.author, sha256: sha256(body), body, text: amendmentText(body) });
  }
  const problems = [];
  if (out.amendments.length > AMEND_MAX_COUNT) problems.push(`the issue has ${out.amendments.length} amendments; the limit is ${AMEND_MAX_COUNT}`);
  for (const a of out.amendments) {
    if (a.body.length > AMEND_MAX_CHARS) problems.push(`amendment ${a.id} is ${a.body.length} characters; the limit is ${AMEND_MAX_CHARS}`);
  }
  out.overLimit = problems.length ? problems.join('; ') : null;
  return out;
}

/**
 * A one-line, defanged excerpt for a comment that quotes someone's text. Removes `<!--` and `-->` (repeatedly,
 * so none can be rebuilt from what is left), neutralises `@` so nothing pings, and collapses whitespace.
 */
export function defang(text, n = 80) {
  let s = String(text ?? '');
  while (/<!--|-->/.test(s)) s = s.replace(/<!--|-->/g, '');
  s = s.replace(/@/g, '@​').replace(/\s+/g, ' ').trim();
  return s.length > n ? `${s.slice(0, n - 1)}…` : s;
}

/** The comment ids listed under the brief's `## Amendments` section (any six-plus digit number under that heading). */
export function amendmentsListedIn(briefBody) {
  const text = String(briefBody ?? '');
  const m = AMENDMENTS_HEADING.exec(text);
  if (!m) return new Set();
  const rest = text.slice(m.index + m[0].length);
  const next = rest.search(/^#{1,2}\s/m);
  const section = next === -1 ? rest : rest.slice(0, next);
  return new Set([...section.matchAll(/\b\d{6,}\b/g)].map((x) => Number(x[0])));
}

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

/** The hidden marker the factory posts at approval. `amendments` are {id, sha256}. */
export function pinMarker({ brief, plan, amendments = [] }) {
  if (!brief?.id) throw new Error('cannot pin a contract without a brief');
  const amend = amendments.length ? amendments.map((a) => `${Number(a.id)}:${a.sha256}`).join(',') : 'none';
  return `<!-- skid-factory:contract brief=${brief.id}:${brief.sha256} plan=${plan?.id ? `${plan.id}:${plan.sha256}` : 'none'} amend=${amend} -->`;
}

/** Parses a pin. A marker without the amend field (approved before amendments existed) has no amendments. */
export function parsePin(text) {
  const m = PIN_RE.exec(String(text ?? ''));
  if (!m) return null;
  const amendments = m[5] && m[5] !== 'none'
    ? m[5].split(',').map((p) => { const [id, hash] = p.split(':'); return { id: Number(id), sha256: hash }; })
    : [];
  return { brief: { id: Number(m[1]), sha256: m[2] }, plan: m[3] ? { id: Number(m[3]), sha256: m[4] } : null, amendments };
}

/**
 * The latest pin on the issue, with the comment that carries it. Only the factory's own comments count:
 * anyone can type a marker.
 */
export function latestPinRecord(context, { bot = factoryBotLogin() } = {}) {
  for (const c of [...(context?.comments ?? [])].reverse()) {
    if (c.author !== bot) continue;
    const pin = parsePin(c.body);
    if (pin) return { pin, id: c.id, at: c.createdAt ?? null };
  }
  return null;
}

export function latestPin(context, opts = {}) {
  return latestPinRecord(context, opts)?.pin ?? null;
}

/**
 * The comment that pins a contract at approval: says what was approved, lists the amendments, and carries
 * the marker. Quoted text is defanged to one line, so it cannot forge a second marker or ping anyone.
 * @param opts.amendments accepted amendments (findAmendments), withdrawn/ignored as findAmendments returns them
 * @param opts.unlisted accepted amendment ids missing from the brief's `## Amendments` section
 */
export function pinComment(spec, approver, { amendments = [], withdrawn = [], ignored = [], unlisted = [] } = {}) {
  const ref = (p, what) => (p ? `- ${what}: comment ${p.id} (sha256 \`${p.sha256.slice(0, 12)}\`)` : `- ${what}: none`);
  const who = (c) => defang(c.author, 40);
  const section = (title, rows) => (rows.length ? [`**${title}:**`, ...rows].join('\n') : '');
  return [
    `**Contract pinned** at approval${approver ? ` by @${approver}` : ''}. Every factory run on this issue and its pull requests works from exactly these comments:`,
    ref(spec.brief, 'Design brief'),
    ref(spec.plan, 'Module plan'),
    section('Amendments pinned', amendments.map((a) => `- comment ${Number(a.id)} by ${who(a)} (sha256 \`${a.sha256.slice(0, 12)}\`): ${defang(a.text ?? a.body)}`)),
    section('Withdrawn (not part of the contract)', withdrawn.map((w) => `- comment ${Number(w.id)} by ${who(w)}`)),
    section('Ignored (not part of the contract)', ignored.map((i) => `- comment ${Number(i.id)} by ${who(i)}: ${defang(i.reason, 60)}`)),
    unlisted.length ? `**Not listed in the brief: ${unlisted.map(Number).join(', ')}.** The brief's \`## Amendments\` section should name each one and how it is met. Approval is not refused for this.` : '',
    'If either is edited, the factory stops instead of using it. To change the contract, edit it, then remove and re-add `spec:approved`.',
    pinMarker({ brief: spec.brief, plan: spec.plan, amendments }),
  ].filter(Boolean).join('\n\n');
}

/**
 * The contract a run works from.
 * - With a pin: the pinned comments and amendments, verified by hash. Missing or edited ones stop the run.
 * - Without one (a human's PR, or an issue approved before pinning existed): the newest brief and plan,
 *   unverified, so the agent still sees them whole. No amendments: nothing has authorised them.
 * `lateAmendments` counts `/amend` comments by someone other than the factory, posted after the pin and not in
 * it. It is only computed with a pin; the run says so, and changes nothing.
 * @param {{ requireBrief?: boolean, requirePlan?: boolean }} needs what this run cannot do without
 * @returns {{ ok: true, brief, plan, pinned: boolean, amendments: {id, sha256, body, author}[], lateAmendments: number } | { ok: false, reason: string }}
 */
export function resolveContract(context, { pin, bot = factoryBotLogin(), requireBrief = false, requirePlan = false } = {}) {
  const record = latestPinRecord(context, { bot });
  pin ??= record?.pin ?? null;
  const byId = new Map((context?.comments ?? []).map((c) => [Number(c.id), c]));
  let brief = null;
  let plan = null;
  let amendments = [];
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
    for (const a of pin.amendments ?? []) {
      const c = byId.get(Number(a.id));
      if (!c) return { ok: false, reason: `amendment ${a.id} is no longer on issue #${context?.number}` };
      if (sha256(c.body) !== a.sha256) return { ok: false, reason: `amendment ${a.id} was edited after approval; re-approve (remove and re-add spec:approved). If you meant to withdraw this amendment, remove and re-add \`spec:approved\`.` };
      amendments.push({ id: c.id, sha256: a.sha256, body: c.body, author: c.author });
    }
  } else {
    ({ brief, plan } = findSpec(context, { bot }));
  }
  if (requireBrief && !brief) return { ok: false, reason: `issue #${context?.number} has no design brief` };
  if (requirePlan && !plan) return { ok: false, reason: `issue #${context?.number} is a systems issue with no module plan` };
  let lateAmendments = 0;
  if (pin) {
    const pinned = new Set((pin.amendments ?? []).map((a) => Number(a.id)));
    lateAmendments = (context?.comments ?? []).filter((c) => isAmendment(c.body) && !isBotComment(c, bot) && !pinned.has(Number(c.id))
      && (!record?.at || !c.createdAt || c.createdAt > record.at)).length;
  }
  return { ok: true, brief, plan, pinned: Boolean(pin), amendments, lateAmendments };
}
