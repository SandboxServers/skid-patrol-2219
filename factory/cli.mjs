#!/usr/bin/env node
// skid-factory CLI. Workflows call this; so can you, for dry runs.
//
//   node factory/cli.mjs route                         decide who wakes (reads GITHUB_EVENT_NAME/PATH)
//   node factory/cli.mjs run   --agent A --wake JSON   run the agent headless, write result.json
//   node factory/cli.mjs apply --agent A --wake JSON --result result.json [--dry-run]
//   node factory/cli.mjs bundle --wake JSON --result result.json --out branch.bundle   (agent job)
//   node factory/cli.mjs checkpoint --wake JSON --result result.json --out out/checkpoint --ended OUTCOME   (agent job, #91: best effort)
//   node factory/cli.mjs checkpoint-resolve --wake JSON [--artifacts DIR] [--out out]   (apply job, #91: GET only; writes out/checkpoint-resolution.json)
//   node factory/cli.mjs checkpoint-pointer --wake JSON [--out out/checkpoint]          (apply job, #91: posts the bot pointer; best effort)
//   node factory/cli.mjs push   --wake JSON --result result.json --bundle branch.bundle (apply job)
//   node factory/cli.mjs finalize --out out            record a run's outcome (always runs, last)
//   node factory/cli.mjs ready --wake <json>            announce a PR is ready (its own job, serialized per PR)
//   node factory/cli.mjs republish --run ID [--agent A] [--out out] [--resume] [--dry-run]   human-only re-publish of a preserved run
//   node factory/cli.mjs dispatch --type build.failed --payload JSON
//   node factory/cli.mjs decompose --issue N [--dry-run]   create and link the sub-issues of an approved decomposed plan (apply lane)
//   node factory/cli.mjs dispatch --type playtest.reported --file notes.txt --build <sha>
//   node factory/cli.mjs reconcile --mode scan|write [--dir out/reconcile]   find stuck work; write repairs (factory-reconcile.yml)
//   node factory/cli.mjs labels                        sync factory labels to the repository
//   node factory/cli.mjs --commands                    print the subcommand names, one per line (the finalize step asks the default branch's copy)

import { readFileSync, writeFileSync, appendFileSync, mkdirSync, existsSync, copyFileSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, join, resolve } from 'node:path';
import { createHash } from 'node:crypto';
import { candidates, escapeBlock, extractPaths } from './lib/escape.mjs';
import { diagnosesOf } from './lib/fingerprint.mjs';
import { dependencyState, latestDependencyRecord, clearDependencyEffects, setDependencyEffects, probeLore, staleNote, unrealStatusFor } from './lib/dependency.mjs';
import { route, classifySender, ROSTER, kindsOf, amendNotice, amendMarker, projectOnlyFor, resumeBranchOf } from './lib/routes.mjs';
import { resumeCheck } from './lib/resume-check-gh.mjs';
import { incomingHop, nextHop, marker, latestHop, latestRound, parseMarkers } from './lib/hop.mjs';
import { validate, stripUnknown, readyErrors } from './lib/validate.mjs';
import { planEffects, pushPlan, pushMode, stopEffects, perfStatus, perfReport, IMPLEMENTERS, readyOffEffect, docsDuplicateEffects, escapeCheckFor } from './lib/effects.mjs';
import { findNitsIssue, readNits, fixedIds, settleNits } from './lib/nits.mjs';
import { findingCounts, findingClass, judgeFindings, CLASS_VERSION } from './lib/policy.mjs';
import { buildPrompt } from './lib/prompts.mjs';
import { captureFiles, publishEvidence, cleanupOnClose } from './lib/evidence-gh.mjs';
import { requestVerifyIfGreen, specForPr, evidenceCommentOf } from './lib/verify-gh.mjs';
import { validateCapture, placeEvidenceComment, parseCriteria } from './lib/verify.mjs';
import { checkCaptureManifest, compareRuns, calibrate } from './lib/capture.mjs';

import { client, threadTexts, prFiles, prFileShas, execute, issueContext, linkedIssueNumber, note, readThreads, resolveAmendPermissions, openDocsPrs } from './lib/github.mjs';
import { REVIEW_AGENTS, threadEvents } from './lib/threads.mjs';
import { readSnapshot } from './lib/reconcile-gh.mjs';
import { nextWatermark, reconcile, renderTracking, scanNote, trackingSignature, watermarkDue } from './lib/reconcile.mjs';
import { findSpec, findAmendments, amendmentsListedIn, latestPinRecord, pinComment, pinMarker, parsePin, samePin, resolveContract, supersedesOf } from './lib/contract.mjs';
import { LABELS, MAX_HOPS, MAX_FIX_ROUNDS, PERF_PATHS, VERIFY_ENABLED, autofixOn, factoryBotLogin, DOCS_WATERMARK, DOCS_BRANCH, DOCS_FIRST_RUN_DAYS, INCREMENTAL_REVIEW_ENABLED } from './lib/config.mjs';
import { docsPathViolations, watermarkProblem, parseWatermark } from './lib/docs.mjs';
import { LABEL_SPECS } from './lib/labels.mjs';
import { announceIfReady } from './lib/ready.mjs';
import { gatherMergeOnly, ORIGINALITY_TOUCHED } from './lib/merge-only-gh.mjs';
import { recordRun, finalizeCard, finalizeOnClose, collect } from './lib/scorecard-gh.mjs';
import { REVIEW_MODES } from './lib/scorecard.mjs';
import { unattributedIn } from './lib/workflow-cost-gh.mjs';
import { queuedFor, droppedFields, appliedFields, modulesOf, finishedUnattended } from './lib/recording.mjs';
import { loadPath, readLoad, reportOutputs, writeReportFiles, ignoredIn, appendSummary } from './lib/report-files.mjs';
import { scopeDecision, parseAuthors, onlyFactoryNoCodeCommits, previousCiPassed } from './lib/scope.mjs';
import { finalizeRun } from './lib/finalize.mjs';
import { decompose, blockersOf } from './lib/decompose.mjs';
import { packageMarkerOf, planIsDecomposed } from './lib/packages.mjs';
import { wakeRecord, pinsRecord, baseRecord, failureRecord, runEndRecord } from './lib/recorded.mjs';
import { captureCheckpoint, committedRunMetadata } from './lib/checkpoint-capture.mjs';
import { gitDeps } from './lib/checkpoint-resolve.mjs';
import { resolveForSubject, postPointer, ghRunDownload, chosenFromResolution } from './lib/checkpoint-gh.mjs';
import { restoreCheckpoint } from './lib/checkpoint-restore.mjs';
import { hostname, tmpdir } from 'node:os';
import { reviewRoundPlan, reviewRecordWrite } from './lib/review-wiring.mjs';
import { auditDispatch, auditRoundFields, auditSampleOf, compareAudit, parseAuditRate, reviewerEscalation, roundFindings } from './lib/review-round.mjs';
import { startBody, useStartComment, finishedBody } from './lib/progress.mjs';
import { permissionDenied, sanitize } from './lib/outcome.mjs';
import { classifyPreflight, classifyText, describeClass, runnerSlot } from './lib/infra.mjs';
import { runDoctor } from './lib/doctor.mjs';
import { manifestProblem } from './lib/manifest-schema.mjs';
import { republishedMarker, alreadyRepublished, runRefusal, workflowRefusal, workflowsAllowed, republishedTelemetry, REPUBLISH_STALE_MS, republishState, parseRepublishing, claimedBody, republishEffectTag, resumeRefusal } from './lib/republish.mjs';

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

// The PR a dispatch wakes an agent on. build-doctor needs the file list too (it picks hosted or Windows from it),
// so build.failed counts as well as review.changes.
export function dispatchPrNumber(event, payload) {
  if (event === 'repository_dispatch' && payload.action === 'factory.reconcile') {
    const s = payload.client_payload?.subject;
    return s?.type === 'pr' && Number.isInteger(s.number) ? s.number : undefined;
  }
  const pr = payload.client_payload?.pr;
  return event === 'repository_dispatch' && ['review.changes', 'review.rerun', 'review.audit', 'build.failed', 'verify.requested', 'dependency.cleared', 'unreal.reported'].includes(payload.action) && Number.isInteger(pr) ? pr : undefined;
}

/**
 * The pull request an infra.retry re-runs: the subject of the wake it carries. routes.mjs checks that PR against the
 * live pull request (livePrRefusal), so the route job reads it live too. Undefined when the wake is not about a PR.
 */
export function infraRetryPr(p) {
  const s = p?.wake?.subject;
  const n = Number(s?.number);
  return s?.type === 'pr' && Number.isInteger(n) && n > 0 ? n : undefined;
}

/**
 * What a closed issue or pull request sets off, in the route job: its final scorecard, and (for a pull request)
 * the loss of its evidence images. No agent is woken, and neither hook can fail the route.
 */
export async function closeHooks(gh, event, payload) {
  if (!gh) return;
  await finalizeOnClose(gh, event, payload);
  await cleanupOnClose(gh, event, payload).catch((e) => console.error(`evidence cleanup: ${e.message}`));
}

const DAY_MS = 24 * 60 * 60 * 1000;
const notFound = (e) => / -> 404:/.test(e.message);

/** Does routing need the docs batch's facts: a schedule, a dispatch that is not a republish, or a pull request merged to the default branch. */
function needsDocsFacts(event, payload) {
  if (event === 'schedule') return true;
  if (event === 'workflow_dispatch') return !payload?.inputs?.republish_run;
  if (event === 'pull_request') {
    const pr = payload.pull_request;
    return payload.action === 'closed' && pr?.merged === true && pr?.base?.ref === (payload.repository?.default_branch ?? 'main');
  }
  return false;
}

/** A small text file's content at a ref (the watermark, the milestone), or null when the file is not there at that ref. */
async function fileAt(gh, path, ref) {
  try {
    const f = await gh.req('GET', `/repos/{repo}/contents/${path}?ref=${ref}`);
    if (f?.encoding !== 'base64' || typeof f.content !== 'string') throw new Error(`${path} at ${ref.slice(0, 12)} has no readable content`);
    return Buffer.from(f.content, 'base64').toString('utf8');
  } catch (e) {
    if (notFound(e)) return null;
    throw e;
  }
}

/** The milestone id recorded at a ref, or null. */
async function milestoneAt(gh, ref) {
  const text = await fileAt(gh, 'factory/milestone.json', ref);
  if (text == null) return null;
  const id = JSON.parse(text).id;
  return typeof id === 'string' && id ? id : null;
}

/**
 * The number of the open pull request from factory/docs, null when there is none, undefined when it cannot be read.
 * Every docs lookup goes through openDocsPrs, so the batch and its checks read the same thing.
 */
export async function openDocsPrNumber(gh) {
  try {
    const [open] = await openDocsPrs(gh);
    return open?.number ?? null;
  } catch (e) {
    console.error(`docs pull request not read: ${sanitize(e.message)}`);
    return undefined;
  }
}

/**
 * Why the docs batch must not push, or null. A push replaces factory/docs, which is the branch of the open docs
 * pull request, so it is refused while one is open, and whenever the open pull request cannot be read.
 */
export async function docsPushRefusal(gh) {
  const n = await openDocsPrNumber(gh);
  if (n === undefined) return `the open ${DOCS_BRANCH} pull request could not be read; not pushing`;
  if (n !== null) return `pull request #${n} from ${DOCS_BRANCH} is open, so its branch is not replaced; no new docs pull request`;
  return null;
}

/** A dry run's `--open-docs-pr`: a number, `none` for no open docs pull request, or undefined (the plan then refuses). */
function dryOpenDocsPr(v) {
  if (v === 'none') return null;
  const n = Number(v);
  return typeof v === 'string' && Number.isInteger(n) && n > 0 ? n : undefined;
}

/**
 * The facts the docs batch decides on (`ctx.docs`, see docsDecision in routes.mjs), read from GitHub and never written:
 * the main SHA; the watermark, and whether main contains it; the code and docs pull requests merged to main since it;
 * the milestone at each end; any open factory/docs pull request. With no reachable watermark the window is the first
 * run's 14 days, and the milestone at the watermark is unknown. A read that fails returns `{ unreadable }`, which wakes nothing.
 */
export async function docsFacts(gh, now = new Date()) {
  try {
    const head = (await gh.req('GET', '/repos/{repo}/commits/main')).sha;
    const watermarkText = await fileAt(gh, DOCS_WATERMARK, 'main');
    const sha = parseWatermark(watermarkText);
    let reachable = false;
    let wmDate = null;
    let watermarkSetAt = null;
    let milestoneAtWatermark;
    if (sha) {
      const cmp = await gh.req('GET', `/repos/{repo}/compare/${sha}...${head}`).catch((e) => { if (notFound(e)) return null; throw e; });
      reachable = cmp != null && (cmp.status === 'ahead' || cmp.status === 'identical');
      const last = await gh.req('GET', `/repos/{repo}/commits?sha=main&path=${DOCS_WATERMARK}&per_page=1`);
      watermarkSetAt = last[0]?.commit?.committer?.date ?? null;
      if (reachable) {
        wmDate = (await gh.req('GET', `/repos/{repo}/commits/${sha}`)).commit?.committer?.date ?? null;
        if (!wmDate) throw new Error('the watermark commit has no date');
        milestoneAtWatermark = await milestoneAt(gh, sha);
      }
    }
    // Pull requests come newest-updated first: once one was last updated before the window opens, the rest were too.
    const cutoff = reachable ? Date.parse(wmDate) : now.getTime() - DOCS_FIRST_RUN_DAYS * DAY_MS;
    const mergedPrs = [];
    for (let page = 1; page <= 10; page++) {
      const batch = await gh.req('GET', `/repos/{repo}/pulls?state=closed&base=main&sort=updated&direction=desc&per_page=100&page=${page}`);
      let pastWindow = false;
      for (const p of batch) {
        if (Date.parse(p.updated_at) < cutoff) { pastWindow = true; break; }
        const t = Date.parse(p.merged_at);
        if (Number.isFinite(t) && t > cutoff) mergedPrs.push({ number: p.number, mergedAt: p.merged_at, mergeCommitSha: p.merge_commit_sha, files: await prFiles(gh, p.number) });
      }
      if (pastWindow || batch.length < 100) break;
    }
    return {
      head,
      watermarkText,
      reachable,
      watermarkSetAt,
      milestoneAtWatermark,
      milestoneAtHead: await milestoneAt(gh, 'main'),
      mergedPrs,
      openDocsPr: await openDocsPrNumber(gh),
      now,
    };
  } catch (e) {
    return { unreadable: e.message };
  }
}

function runUrlOf() {
  return process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL ?? 'https://github.com'}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : undefined;
}

/** A pull request's body as GitHub has it now, and the issue it links to (#118). Unreadable means undefined: the closing line is left alone. */
async function readLivePr(gh, number) {
  try {
    const pr = await gh.req('GET', `/repos/{repo}/pulls/${number}`);
    const issue = linkedIssueNumber(pr.body, pr.head?.ref);
    return Number.isInteger(issue) ? { body: pr.body ?? '', issue } : undefined;
  } catch (err) {
    note(`could not read PR #${number} to check its closing line: ${err.message}`);
    return undefined;
  }
}

// Live reads for a PR's external dependency and its earlier diagnoses. Only factory-signed comments count.
async function prDependencyContext(gh, number) {
  const issue = await gh.req('GET', `/repos/{repo}/issues/${number}`);
  const bot = factoryBotLogin();
  const comments = (await gh.paged(`/repos/{repo}/issues/${number}/comments`)).map((c) => ({ id: c.id, author: c.user?.login, authorType: c.user?.type, body: c.body ?? '' }));
  const diagnoses = diagnosesOf(comments, bot);
  // The newest bot record is read even when the label is gone: a person who removed the label still needs it cleared.
  const record = latestDependencyRecord(comments, { bot });
  return { dependency: dependencyState({ labels: issue.labels ?? [], comments, bot }), record, diagnoses, changedShas: await prFileShas(gh, number) };
}

// One "Same failure" comment per fingerprint, edited in place with the count of repeats.
async function sameFailureComment(gh, issue, sf) {
  const bot = factoryBotLogin();
  const tag = `<!-- skid-factory:same-failure fp=${sf.fingerprint} -->`;
  const existing = (await gh.paged(`/repos/{repo}/issues/${issue}/comments`)).find((c) => c.user?.login === bot && (c.body ?? '').includes(tag));
  const seen = existing ? Number((existing.body.match(/seen (\d+) times/) ?? [0, 1])[1]) + 1 : 2;
  const link = `https://github.com/${process.env.GITHUB_REPOSITORY ?? ''}/issues/${issue}#issuecomment-${sf.diagnosis.commentId}`;
  const body = `Same failure as [the earlier diagnosis](${link}) (seen ${seen} times, latest at ${String(sf.head ?? '').slice(0, 12)}). No build doctor run: nothing that matters has changed.\n\n${tag}`;
  summary(`Same failure as diagnosis ${sf.diagnosis.commentId} on #${issue}; no build doctor run.`);
  await execute(gh, [existing ? { op: 'updateComment', id: existing.id, body } : { op: 'comment', issue, body }]);
}

export async function cmdRoute(a, { gh: given } = {}) {
  const event = a.event ?? process.env.GITHUB_EVENT_NAME;
  const payload = readJson(a.payload ?? process.env.GITHUB_EVENT_PATH);
  const offline = a.offline === true;
  const gh = offline ? null : (given ?? client());

  // An issue comment is never a model call. It is checked for an amendment and answered here, if at all.
  if (event === 'issue_comment') {
    await routeComment(gh, payload, route(event, payload, {}));
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  const prNumber = payload.pull_request?.number;
  const filesPr = prNumber ?? (event === 'workflow_run' ? payload.workflow_run?.pull_requests?.[0]?.number : undefined);
  const dispatchPr = dispatchPrNumber(event, payload);
  const files = ['pull_request', 'workflow_run', 'repository_dispatch'].includes(event) && gh && (filesPr ?? dispatchPr) ? await prFiles(gh, filesPr ?? dispatchPr) : (a.files ? String(a.files).split(',') : []);
  // Dispatches that wake an agent on a PR are checked against the live PR (fork, open, halted, head).
  const livePr = event === 'repository_dispatch' && payload.action === 'factory.reconcile' ? dispatchPrNumber(event, payload)
    : event === 'repository_dispatch' && payload.action === 'infra.retry' ? infraRetryPr(payload.client_payload)
    : event === 'repository_dispatch' && ['review.changes', 'review.rerun', 'review.audit', 'build.failed', 'verify.requested', 'dependency.cleared', 'unreal.reported'].includes(payload.action) && Number.isInteger(payload.client_payload?.pr) ? payload.client_payload.pr : undefined;
  const pr = gh && livePr !== undefined ? await prInfo(gh, livePr) : undefined;
  // A repair that wakes an implementer on an issue is checked against the live issue before it wakes anyone.
  const liveIssue = event === 'repository_dispatch' && payload.action === 'factory.reconcile' && payload.client_payload?.subject?.type === 'issue'
    ? Number(payload.client_payload.subject.number) : undefined;
  const issue = gh && Number.isInteger(liveIssue) ? await issueInfo(gh, liveIssue) : undefined;
  // verify is skipped for docs-only or story-only changes, and for pull requests that close no pinned issue.
  const pinned = event === 'repository_dispatch' && payload.action === 'verify.requested' && gh && Number.isInteger(payload.client_payload?.pr)
    ? (await specForPr(gh, payload.client_payload.pr).catch((e) => { console.error(`could not read the contract of #${payload.client_payload.pr}: ${e.message}`); return { pinned: false }; })).pinned : undefined;
  // Approval needs the contract it approves: find the brief, plan and amendments now, pin them below.
  const approving = event === 'issues' && payload.action === 'labeled' && payload.label?.name === LABELS.specApproved && classifySender(payload.sender) === 'human';
  const approvalCtx = approving && gh ? await issueContext(gh, payload.issue.number) : null;
  const spec = approvalCtx ? findSpec(approvalCtx) : undefined;
  const amend = approvalCtx ? await amendmentsFor(gh, approvalCtx) : undefined;
  // A work package from a decomposed plan (#92) is refused while a native blocker is open. Read live, failing closed.
  const childOfPlan = approvalCtx && packageMarkerOf(approvalCtx.body, approvalCtx.author, factoryBotLogin());
  const blockers = childOfPlan && gh ? await blockersOf(gh, payload.issue.number) : undefined;
  await closeHooks(gh, event, payload);
  if (gh) await settleSweep(gh, event, payload);
  // A sweep works the open items of the bulk-fix issue; read them now so routing can split them by area.
  const nits = (event === 'schedule' || event === 'workflow_dispatch') && gh ? await openNits(gh) : undefined;
  // The docs batch's facts are read only when a docs decision can follow (see needsDocsFacts); offline, none are read.
  const docs = gh && needsDocsFacts(event, payload) ? await docsFacts(gh) : undefined;
  // A PR's dependency and earlier diagnoses are read live only where a route can act on them.
  const depPr = event === 'pull_request' && ['unlabeled', 'closed'].includes(payload.action) ? prNumber
    : (event === 'repository_dispatch' && ['build.failed', 'dependency.cleared'].includes(payload.action) ? dispatchPr : undefined);
  const depCtx = depPr && gh ? await prDependencyContext(gh, depPr) : {};
  // A push that only merges the base into a PR: its facts are read live here, and route decides (merge-only.mjs).
  const mergeOnly = event === 'pull_request' && payload.action === 'synchronize' && gh && payload.pull_request
    ? await gatherMergeOnly(gh, { number: prNumber, pr: payload.pull_request, before: payload.before, after: payload.pull_request.head?.sha, baseSha: payload.pull_request.base?.sha, touchesOriginality: ORIGINALITY_TOUCHED(files) })
    : undefined;
  let decision = route(event, payload, { files, pr, issue, spec, pinned, amend, nits, docs, mergeOnly, blockers, ...depCtx });
  // A carried review is written to the new head before anyone is told there is nothing to do. If the write fails,
  // the reviewers run instead: the check fails closed.
  if (decision.carry && gh) {
    const c = decision.carry;
    try {
      await execute(gh, c.statuses.map((s) => ({ op: 'status', sha: c.sha, pr: c.pr, context: s.context, state: s.state, description: s.description, targetUrl: runUrlOf(), holdOnThreads: true })));
    } catch (err) {
      console.error(`carried statuses on #${c.pr} failed, reviewers run instead: ${err.message}`);
      decision = route(event, payload, { files, pr, issue, spec, pinned, amend, nits, docs, ...depCtx, mergeOnly: { error: `the carried statuses could not be written (${err.message})` } });
    }
  }
  if (decision.reviewNote) summary(decision.reviewNote);
  // A new head, a closed PR or a failed CI run: the PR is no longer ready for review until the ready check says so again.
  if (decision.readyOff && gh) {
    try { await execute(gh, [readyOffEffect(decision.readyOff.pr)]); } catch (err) { console.error(`could not remove ${LABELS.ready} from #${decision.readyOff.pr}: ${err.message}`); }
  }

  const threadNumber = payload.issue?.number ?? payload.pull_request?.number ?? payload.client_payload?.pr ?? payload.workflow_run?.pull_requests?.[0]?.number;
  if (decision.clearDependency && gh) {
    const d = decision.clearDependency;
    // The live wait when the label is still on; otherwise the newest bot record (a label removed by a person).
    const rec = depCtx.record;
    const state = depCtx.dependency?.set ? depCtx.dependency : { set: false, generic: false, kind: rec?.kind ?? 'lore', waitingFor: rec?.waiting_for ?? '', whoActs: rec?.who_acts ?? '', assets: rec?.assets ?? [], revision: rec?.revision ?? null, commentId: rec?.status === 'waiting' ? rec.commentId : null, head: rec?.head ?? null, setAt: rec?.set_at ?? null };
    // A person's removal leaves factory/unreal pending until a Factory CI run on this commit reports. A probe clear
    // needs no re-run: the run that probed it runs the integrated checks and reports them itself.
    const note = d.pendingDescription
      ? `Dependency cleared: ${d.reason}. Re-run Factory CI on this commit to run the integrated checks; \`factory/unreal\` stays pending until it does.`
      : `Dependency cleared: ${d.reason}. The integrated checks ran in the Factory CI run that found it clear.`;
    await execute(gh, clearDependencyEffects({ issue: d.issue, state, note, headSha: d.headSha, runUrl: runUrlOf(), pendingDescription: d.pendingDescription ?? null }));
  }
  if (decision.unrealStatus && gh) {
    const fx = unrealStatusFor({ ...decision.unrealStatus, runUrl: runUrlOf() });
    if (fx) await execute(gh, [fx]);
  }
  if (decision.sameFailure && gh && threadNumber) await sameFailureComment(gh, threadNumber, decision.sameFailure);

  if (decision.gateViolation) {
    summary(`Gate violation: ${decision.gateViolation}`);
    if (gh && threadNumber) {
      await execute(gh, [
        { op: 'removeLabel', issue: threadNumber, label: LABELS.specApproved },
        { op: 'addLabels', issue: threadNumber, labels: [LABELS.halted] },
        readyOffEffect(threadNumber),
        { op: 'comment', issue: threadNumber, body: `Factory halted: ${decision.gateViolation}.` },
      ]);
    }
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  if (decision.roundsExhausted) {
    const msg = `Factory halted: this pull request has used its ${MAX_FIX_ROUNDS} fix rounds. A person should look at the remaining review comments, then remove \`${LABELS.halted}\` to allow more.`;
    summary(msg);
    if (gh && threadNumber) await execute(gh, [
      { op: 'addLabels', issue: threadNumber, labels: [LABELS.halted] },
      readyOffEffect(threadNumber),
      { op: 'comment', issue: threadNumber, body: `${msg}\n${marker(MAX_HOPS, 'factory', MAX_FIX_ROUNDS)}` },
    ]);
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  // A decomposed approval wakes no agent but still pins the contract (below) and hands the issue to the decompose step.
  if (!decision.wake.length && !decision.decompose) {
    summary(`No agent woken: ${decision.ignore}`);
    // A refusal a human caused and needs to fix (an approval the factory cannot act on) is said on the thread.
    if (decision.notice && gh && threadNumber) await execute(gh, [{ op: 'comment', issue: threadNumber, body: decision.notice }]);
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  const senderIsHuman = classifySender(payload.sender) === 'human';
  const dispatchHop = event === 'repository_dispatch' ? Number(payload.client_payload?.hop ?? 0) : undefined;
  const texts = !senderIsHuman && dispatchHop === undefined && threadNumber && gh ? await threadTexts(gh, threadNumber) : [];
  // A blocking review starts a fix round: the round count goes up and the hop count restarts at 1, so a
  // PR is capped at MAX_FIX_ROUNDS rounds rather than at five steps in all.
  const isFix = event === 'repository_dispatch' && payload.action === 'review.changes';
  // A reconcile repair carries the hop and round its item's markers gave it (reconcile.mjs); route checks them.
  const isReconcile = event === 'repository_dispatch' && payload.action === 'factory.reconcile';
  const rawRound = event === 'repository_dispatch' ? Number(payload.client_payload?.round ?? 0) : undefined;
  // A malformed round (NaN, negative, fractional) counts as 0 rather than poisoning the cap.
  const dispatchRound = rawRound === undefined ? undefined : Number.isInteger(rawRound) && rawRound >= 0 ? rawRound : 0;
  const inRound = senderIsHuman ? 0 : dispatchRound ?? (threadNumber && gh ? latestRound(texts.length ? texts : await threadTexts(gh, threadNumber)) : 0);
  // An infra.retry keeps the hop and round of the run it retries (routes.mjs validated them): it spends neither.
  const isInfraRetry = event === 'repository_dispatch' && payload.action === 'infra.retry';
  const retryWake = isInfraRetry ? payload.client_payload?.wake ?? {} : null;
  const round = isReconcile ? Number(payload.client_payload?.round) : isFix ? inRound + 1 : isInfraRetry ? Number(retryWake.round ?? 0) : inRound;
  const hop = isReconcile ? Number(payload.client_payload?.hop) : isFix ? 1 : isInfraRetry ? Number(retryWake.hop) : nextHop(incomingHop({ senderIsHuman, dispatchHop, threadTexts: texts }));

  if (hop === null) {
    const msg = `Factory halted: this chain has run ${MAX_HOPS} agent steps without a human. Remove \`${LABELS.halted}\` and act to restart it.`;
    summary(msg);
    if (gh && threadNumber) await execute(gh, [
      { op: 'addLabels', issue: threadNumber, labels: [LABELS.halted] },
      readyOffEffect(threadNumber),
      { op: 'comment', issue: threadNumber, body: `${msg}\n${marker(MAX_HOPS, 'factory', round)}` },
    ]);
    setOutput('wake', []);
    setOutput('count', '0');
    return;
  }

  let wake = decision.wake.map((w) => ({ ...w, hop, round, event: `${event}.${payload.action ?? ''}`.replace(/\.$/, '') }));
  // Re-approval after a block is the retry: the blocker label goes now that the run is dispatched. A run that blocks again sets it again.
  if (decision.clearBlocker && gh) {
    try { await execute(gh, [{ op: 'removeLabel', issue: decision.clearBlocker.issue, label: LABELS.blocker }]); } catch (err) { console.error(`could not clear ${LABELS.blocker} on #${decision.clearBlocker.issue}: ${err.message}`); }
  }
  if (approving && spec?.brief) {
    // Pin what the human approved, amendments included. Later runs on this issue and its PRs verify against this comment.
    const bot = factoryBotLogin();
    const contract = {
      brief: { id: spec.brief.id, sha256: spec.brief.sha256 },
      plan: spec.plan ? { id: spec.plan.id, sha256: spec.plan.sha256 } : null,
      amendments: amend.amendments.map(({ id, sha256 }) => ({ id, sha256 })),
    };
    const listed = amendmentsListedIn(spec.brief.body);
    const unlisted = amend.amendments.map((x) => x.id).filter((id) => !listed.has(id));
    for (const a of amend.amendments) summary(`Amendment ${a.id} by ${a.author} accepted (REST-list association: ${restAssociation(approvalCtx, a.id)}).`);
    for (const i of amend.ignored) summary(`Amendment ${i.id} by ${i.author} ignored: ${i.reason} (REST-list association: ${i.association ?? restAssociation(approvalCtx, i.id)}).`);
    for (const w of amend.withdrawn) summary(`Amendment ${w.id} by ${w.author} withdrawn.`);
    for (const s of amend.effective.superseded) summary(`Comment ${s.target}${s.item ? ` item ${s.item}` : ''} superseded by amendment ${s.by}.`);
    for (const n of amend.effective.noop) summary(`Amendment ${n.by} listed, no effect: ${n.reason}.`);
    const pinBody = pinComment(spec, payload.sender?.login, { amendments: amend.amendments, withdrawn: amend.withdrawn, ignored: amend.ignored, unlisted, superseded: amend.effective.superseded, noop: amend.effective.noop });
    const pinMark = pinMarker({ brief: spec.brief, plan: spec.plan, amendments: contract.amendments });
    const notes = amend.ignored
      .map((i) => amendNotice({ issue: threadNumber, commentId: i.id, allowed: false, reason: i.reason, association: i.association, alreadyPosted: noticePosted(approvalCtx, bot, 'ignored', i.id) }))
      .filter(Boolean);
    // A re-approval whose hashes the newest pin already records posts no second pin (#149). The notices and the wake do not depend on it.
    const skip = samePin(latestPinRecord(approvalCtx, { bot })?.pin ?? null, parsePin(pinMark));
    if (gh) {
      await postPinOnce(gh, { issue: threadNumber, body: pinBody, marker: pinMark, skip, after: latestPinRecord(approvalCtx, { bot })?.id ?? 0, bot });
      if (notes.length) await execute(gh, notes);
    }
    wake = wake.map((w) => ({ ...w, contract }));
  }
  // Say so on the thread now; apply edits this same comment with the outcome. Not for steps that call no model.
  if (gh) {
    const url = process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : undefined;
    for (const w of wake) {
      if (!Number.isInteger(w.subject?.number) || w.skipCapture === true || w.quiet === true) continue;
      try { w.start = (await gh.req('POST', `/repos/{repo}/issues/${w.subject.number}/comments`, { body: startBody({ ...w, model: w.model ?? ROSTER[w.agent]?.model, effort: w.effort ?? ROSTER[w.agent]?.effort, lane: w.lane ?? ROSTER[w.agent]?.lane }, url) })).id; } catch (e) { console.error(`start comment not posted: ${e.message}`); }
    }
  }
  summary(`Waking: ${wake.map((w) => `${w.agent} (${w.lane}, hop ${hop})`).join(', ')}`);
  // A Windows-lane wake on a factory branch carries `resume: <branch>` (#199): the resume check runs before the agent
  // and the agent checks out the branch after it. `resume` lists those wakes for the resume-check job.
  const routed = wake.map((w) => (resumeBranchOf(w) ? { ...w, resume: resumeBranchOf(w) } : w));
  setOutput('wake', routed);
  setOutput('count', String(wake.length));
  for (const lane of ['hosted', 'windows']) setOutput(lane, routed.filter((w) => w.lane === lane));
  setOutput('resume', routed.filter((w) => w.resume).map((w) => ({ agent: w.agent, branch: w.resume })));
  setOutput('ready', wake.filter((w) => w.subject?.type === 'pr' && READY_AGENTS.has(w.agent)));
  setOutput('decompose', decision.decompose ? String(decision.decompose.issue) : '');
  if (decision.decompose) summary(`Decomposing #${decision.decompose.issue} into ${decision.decompose.count} sub-issues (no agent)`);
}

/** `decompose --issue N [--dry-run]`: create and link the sub-issues of an approved, decomposed plan (apply lane only). */
async function cmdDecompose(a) {
  const issue = Number(a.issue);
  if (!Number.isInteger(issue) || issue < 1) throw new Error('decompose needs --issue <n>');
  const dryRun = Boolean(a['dry-run']);
  const res = await decompose(client(), { issue, dryRun });
  for (const x of res.actions) summary(`${dryRun ? 'would ' : ''}${x}`);
  for (const f of res.failures) console.error(`decompose link failed (fell back to text where possible): ${f}`);
  if (!res.ok) { console.error(`decompose refused on #${issue}: ${res.refused}`); process.exitCode = 1; return; }
  console.error(`decompose #${issue}: ${res.children.length} work package(s)${dryRun ? ' (dry run, nothing written)' : ''}`);
}

/** The open items of the bulk-fix issue, for the nit-sweeper's routing; undefined when there is no issue yet. */
async function openNits(gh) {
  const issue = await findNitsIssue(gh);
  if (!issue) return undefined;
  return { number: issue.number, open: readNits(issue.body).items.filter((i) => !i.checked) };
}

/** The number of the bulk-fix issue, or undefined. A read that fails must not fail the review that asked. */
async function nitsNumber(gh) {
  try { return (await findNitsIssue(gh))?.number; } catch (e) { console.error(`bulk-fix issue not read: ${e.message}`); return undefined; }
}

/**
 * A merged nit-sweeper pull request ticks the items it fixed on the bulk-fix issue. The branch must be
 * this repository's own, since a fork's pull request body is not ours to trust.
 */
async function settleSweep(gh, event, payload) {
  const pr = payload.pull_request;
  if (event !== 'pull_request' || payload.action !== 'closed' || !pr?.merged || !/^factory\/nits-/.test(pr.head?.ref ?? '')) return;
  if (pr.head?.repo?.full_name !== payload.repository?.full_name) return;
  const keys = fixedIds(pr.body);
  if (!keys.length) return;
  try {
    const r = await settleNits(gh, keys, pr.number);
    summary(r ? `ticked ${keys.length} item(s) on the bulk-fix issue #${r.number}` : 'no bulk-fix issue to tick');
  } catch (e) { console.error(`nits not ticked: ${e.message}`); }
}

/**
 * The amendments on an issue, each checked against its author's live permission (fail closed). The one
 * place that decides who may amend, used at approval, on a new comment and before spec runs.
 */
export async function amendmentsFor(gh, ctx) {
  const perms = await resolveAmendPermissions(gh, ctx.comments);
  return findAmendments(ctx, { canAmend: (c) => perms.get(c.author) ?? { allowed: false, permission: 'unknown' }, bot: factoryBotLogin() });
}

/** The association the REST list shows for a comment (what the App token saw), or 'none' when it is not listed. */
const restAssociation = (ctx, id) => (ctx?.comments ?? []).find((c) => c.id === id)?.association ?? 'none';

/** Whether the factory already left this kind of notice for this comment (each is posted once). */
const noticePosted = (ctx, bot, kind, id) => (ctx?.comments ?? []).some((c) => c.author === bot && String(c.body ?? '').includes(amendMarker(kind, id)));

/**
 * Posts the contract pin, at most once per pinned hash set (#149). `skip` is the pre-check: the newest bot pin already
 * records these hashes. Two approvals can both pass the pre-check before either post lands, so after posting this
 * re-reads the thread: among the bot's pins carrying this marker and newer than `after` (the newest pin seen before posting) the lowest comment id stays, and a loser deletes
 * only its own. A failed delete is logged and leaves the duplicate in place; it does not fail the job.
 */
export async function postPinOnce(gh, { issue, body, marker, skip = false, after = 0, bot = factoryBotLogin() }) {
  if (skip) { summary(`Contract already pinned on #${issue} for these hashes; no second pin posted.`); return null; }
  const post = { op: 'comment', issue, body };
  await execute(gh, [post]);
  const mine = post.result?.id;
  if (mine === undefined) return null;
  let fresh;
  try { fresh = await gh.paged(`/repos/{repo}/issues/${issue}/comments`); }
  catch (err) { note(`pin on #${issue}: re-read failed, the pin is kept: ${err.message}`); return mine; }
  const ids = fresh
    // Only pins newer than the newest one seen before posting count: an older pin for the same hashes (A, then B, then A
    // again) is history, not a concurrent duplicate, and must not make the new pin delete itself.
    .filter((c) => c.user?.login === bot && Number(c.id) > Number(after) && String(c.body ?? '').includes(marker))
    .map((c) => Number(c.id))
    .sort((a, b) => a - b);
  if (!ids.length || ids[0] === Number(mine)) return mine;
  try {
    await gh.req('DELETE', `/repos/{repo}/issues/comments/${mine}`);
    summary(`Duplicate contract pin ${mine} on #${issue} deleted; ${ids[0]} stays.`);
    return ids[0];
  } catch (err) {
    note(`duplicate contract pin ${mine} on #${issue} not deleted: ${err.message}`);
    return mine;
  }
}

/**
 * A new `/amend` on an issue. Posts at most one notice: that it is not pinned (the factory keeps working from
 * the pin), or why it was ignored. It wakes no agent and adds no label.
 */
export async function routeComment(gh, payload, decision) {
  const amend = decision.amend;
  const number = payload.issue?.number;
  if (!amend) { summary(`No agent woken: ${decision.ignore}`); return; }
  const who = `comment ${amend.commentId} by ${amend.author}`;
  // Both views of the association, so a reader can see whether they differ (the cause of a dropped owner `/amend`).
  const payloadAssoc = amend.association ?? 'none';
  if (amend.kind === 'ignored') { summary(`Amendment ${who} ignored: ${amend.reason} (payload association: ${payloadAssoc}).`); return; }
  if (!gh || !Number.isInteger(number)) { summary(`Amendment ${who} not checked: no GitHub access (payload association: ${payloadAssoc}).`); return; }
  const bot = factoryBotLogin();
  const ctx = await issueContext(gh, number);
  const found = await amendmentsFor(gh, ctx);
  const accepted = found.amendments.some((x) => x.id === amend.commentId);
  const ign = found.ignored.find((x) => x.id === amend.commentId);
  const seen = `REST-list association: ${restAssociation(ctx, amend.commentId)}; payload association: ${payloadAssoc}`;
  if (!accepted && !ign) { summary(`Amendment ${who} is not on the issue; nothing to say (${seen}).`); return; }
  const pin = latestPinRecord(ctx, { bot });
  // The new comment's own supersedes lines: the stale notice says they take effect only on re-approval.
  const own = (ctx.comments ?? []).find((c) => c.id === amend.commentId);
  const supersedes = own ? supersedesOf(own.body).filter((s) => s.target != null) : [];
  const note = amendNotice({
    issue: number, commentId: amend.commentId, pin: pin?.pin ?? null, pinCommentId: pin?.id, pinAt: pin?.at,
    allowed: accepted, reason: ign?.reason, association: ign?.association ?? restAssociation(ctx, amend.commentId),
    alreadyPosted: noticePosted(ctx, bot, accepted ? 'stale' : 'ignored', amend.commentId), supersedes,
  });
  if (note) await execute(gh, [note]);
  const outcome = note ? 'notice posted' : `nothing to post (${accepted ? 'accepted' : ign.reason})`;
  summary(`Amendment ${who} checked (${seen}): ${accepted ? 'accepted' : `ignored: ${ign.reason}`}; ${outcome}.`);
}

/**
 * The live state a reconcile repair on an issue is checked against: open, halted, approved, who last set
 * spec:approved (a human or a bot), and whether an open pull request already closes it. Undefined when it
 * cannot be read, which refuses the repair.
 */
async function issueInfo(gh, number) {
  try {
    const i = await gh.req('GET', `/repos/{repo}/issues/${number}`);
    if (i.pull_request) return { pull: true };
    const labels = (i.labels ?? []).map((l) => l.name);
    const events = await gh.paged(`/repos/{repo}/issues/${number}/events`);
    const approval = events.filter((e) => e.event === 'labeled' && e.label?.name === LABELS.specApproved).pop();
    const prs = await gh.paged('/repos/{repo}/pulls?state=open');
    // The shared eligibility rule (#176) needs what the approval route sees: the labels, the bot's package marker, the
    // live blockers of a work package, and whether the pinned plan is decomposed. The comments are read only when approved.
    const bot = factoryBotLogin();
    const pkg = packageMarkerOf(i.body, i.user?.login, bot);
    let planDecomposed = false;
    if (labels.includes(LABELS.specApproved)) {
      const comments = await gh.paged(`/repos/{repo}/issues/${number}/comments`);
      const spec = findSpec({ comments: comments.map((c) => ({ id: c.id, author: c.user?.login, authorType: c.user?.type, association: c.author_association, body: c.body ?? '' })) }, { bot });
      planDecomposed = planIsDecomposed(spec.plan, bot);
    }
    return {
      open: i.state === 'open',
      halted: labels.includes(LABELS.halted),
      approved: labels.includes(LABELS.specApproved),
      approvedBy: approval ? (classifySender(approval.actor) === 'human' ? 'human' : (approval.actor?.login ?? null)) : null,
      openPr: prs.some((p) => linkedIssueNumber(p.body, p.head?.ref) === number),
      labels,
      package: pkg,
      planDecomposed,
      blockers: pkg ? await blockersOf(gh, number) : undefined,
    };
  } catch (e) { console.error(`could not read issue #${number}: ${e.message}`); return undefined; }
}

/** Who opened a PR (the first hop marker in its body names the agent), and its state. */
async function prInfo(gh, number) {
  try {
    const p = await gh.req('GET', `/repos/{repo}/pulls/${number}`);
    return {
      agent: parseMarkers(p.body ?? '')[0]?.agent ?? null,
      open: p.state === 'open',
      halted: (p.labels ?? []).some((l) => l.name === LABELS.halted),
      autofix: autofixOn({ labels: (p.labels ?? []).map((l) => l.name), author: p.user?.login }),
      noAutofix: (p.labels ?? []).some((l) => l.name === LABELS.noAutofix),
      headRef: p.head?.ref,
      headSha: p.head?.sha,
      // Hop markers in a PR body can be forged; the head repository cannot.
      fork: !p.head?.repo?.full_name || p.head.repo.full_name !== p.base?.repo?.full_name,
    };
  } catch (e) { console.error(`could not read pull request #${number}: ${e.message}`); return undefined; }
}

/**
 * perf-sentinel's numbers come from the factory, not the agent: build the checked-out commit, run the
 * capture on that build, and keep the report as out/perf.json, stamped with the commit it measured and
 * this run. apply reads it to set the status and rejects a capture of any other commit.
 */
function perfPreflight(outDir, skip) {
  const latest = join(ROOT, 'Saved', 'Perf', 'latest.json');
  const dest = join(outDir, 'perf.json');
  rmSync(latest, { force: true });
  const pwsh = (script) => spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts', 'unreal', script)], { cwd: ROOT, encoding: 'utf8', stdio: ['ignore', 'inherit', 'inherit'] });
  const budget = readJson(join(ROOT, 'factory', 'perf-budget.json'));
  if (skip) {
    const report = { status: 'unaffected', sha: gitHead(), run_id: process.env.GITHUB_RUN_ID ?? null, required: budget.require_capture === true };
    writeFileSync(dest, JSON.stringify(report, null, 2));
    return report;
  }
  const b = pwsh('build.ps1');
  let report;
  if (b.error || b.status !== 0) report = { status: 'failed', reason: b.error ? `build.ps1 did not start: ${b.error.message}` : `build of this commit failed (exit ${b.status})` };
  else {
    const r = pwsh('perf.ps1');
    report = existsSync(latest) ? readJson(latest) : { status: 'failed', reason: r.error ? `perf.ps1 did not start: ${r.error.message}` : `perf.ps1 exited ${r.status} without a report` };
  }
  report = { ...report, sha: gitHead(), run_id: process.env.GITHUB_RUN_ID ?? null, required: budget.require_capture === true };
  writeFileSync(dest, JSON.stringify(report, null, 2));
  return report;
}

const gitHead = () => { const r = spawnSync('git', ['rev-parse', 'HEAD'], { cwd: ROOT, encoding: 'utf8' }); return r.status === 0 ? r.stdout.trim() : null; };
const fileSha = (path) => createHash('sha256').update(readFileSync(path)).digest('hex');

/** Agents that work against the issue a pull request implements. */
export const SPEC_READERS = new Set(['code-reviewer', 'originality-reviewer', 'test-engineer', 'build-doctor', 'review-fixer', 'verify', ...IMPLEMENTERS]);

/** Agents that write the brief and plan. Before approval they fold in the issue's amendments, unpinned. */
const PRE_APPROVAL_AGENTS = new Set(['spec-writer', 'architect']);

/** Agents that see a pull request's review threads: reviewers close theirs, fixers answer them. */
const THREAD_READERS = new Set(['code-reviewer', 'originality-reviewer', 'review-fixer', ...IMPLEMENTERS]);

/**
 * What one run cost and did, written to out/run.json beside the result (and summarised in the job log),
 * so model and effort choices can be judged on evidence.
 */
export function telemetry({ agent, w, model, effort, started, stdout, outcome, modelCalls, schemaSha }) {
  let final = {};
  try { const o = JSON.parse(stdout ?? ''); final = (Array.isArray(o) ? o.findLast((e) => e?.type === 'result') : o) ?? {}; } catch { /* no model output */ }
  const u = final.usage ?? {};
  return {
    agent, model, effort, lane: w.lane ?? ROSTER[agent]?.lane, hop: w.hop, event: w.event,
    subject: { type: w.subject?.type, number: w.subject?.number ?? null, head_sha: w.subject?.headSha ?? null },
    checkout_sha: gitHead(), run_id: process.env.GITHUB_RUN_ID ?? null, run_attempt: Number(process.env.GITHUB_RUN_ATTEMPT) || null, schema_sha: schemaSha,
    started_at: new Date(started).toISOString(), wall_ms: Date.now() - started, outcome, model_calls: modelCalls,
    num_turns: final.num_turns ?? null, duration_ms: final.duration_ms ?? null, cost_usd: final.total_cost_usd ?? null,
    usage: { input_tokens: u.input_tokens ?? null, output_tokens: u.output_tokens ?? null, cache_read_input_tokens: u.cache_read_input_tokens ?? null, cache_creation_input_tokens: u.cache_creation_input_tokens ?? null },
  };
}

/** `gh` may be injected (tests); otherwise the job's own client is used. */
/**
 * Resume an implementer from its checkpoint (#91, part 2b-ii): restore the resolver's pick into the checkout, or say why
 * not. Returns the run.json fields and the restore's context for the prompt. A checkpoint is evidence only: this
 * publishes nothing, and any failure leaves the checkout as it was, so the run starts fresh.
 */
export function resumeImplementer({ resolutionPath, subject, repo }) {
  const fresh = { resumed_from: null, checkpoint_skipped: [], resume_saved_commits: null, resume: null };
  if (!existsSync(resolutionPath)) return fresh;
  let res;
  try { res = JSON.parse(readFileSync(resolutionPath, 'utf8')); }
  catch { return { ...fresh, checkpoint_skipped: [{ run: null, step: 'resolve', reason: 'the checkpoint resolution could not be read' }] }; }
  const skipped = Array.isArray(res.skipped) ? res.skipped.map((s) => ({ run: s.run ?? null, step: String(s.step ?? 'resolve'), reason: String(s.reason ?? '').slice(0, 300) })) : [];
  if (!res.chosen) return { ...fresh, checkpoint_skipped: skipped };
  const chosen = chosenFromResolution({ chosen: res.chosen });
  if (!chosen) return { ...fresh, checkpoint_skipped: [...skipped, { run: res.chosen.run ?? null, step: 'integrity', reason: 'the checkpoint artifact no longer verifies: starting fresh' }] };
  const r = restoreCheckpoint({ chosen, subject, repo });
  if (!r.ok) return { ...fresh, checkpoint_skipped: [...skipped, { run: chosen.pointer.runId, step: r.step, reason: String(r.reason).slice(0, 300) }] };
  return {
    resumed_from: r.resumed,
    checkpoint_skipped: skipped,
    resume_saved_commits: r.saved_commits,
    // `prior` is the checkpointed run's own account (#91). It goes into the prompt only, never into run.json.
    resume: { ...r.resumed, saved_commits: r.saved_commits, patch: r.patch, prior: r.prior },
  };
}

export async function cmdRun(a, { gh: given } = {}) {
  const started = Date.now();
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const schemaPath = join(ROOT, 'factory', 'schemas', `${agent}.json`);
  const outFile = String(a.out ?? 'result.json');
  const outDir = dirname(outFile) || '.';
  mkdirSync(outDir, { recursive: true });
  const model = a.model ?? w.model ?? ROSTER[agent].model;
  const effort = a.effort ?? w.effort ?? ROSTER[agent].effort;
  // What the run was woken for, recorded before anything can stop it or call the model. pins.json starts empty
  // and is filled in once the contract is resolved.
  writeFileSync(join(outDir, 'wake.json'), JSON.stringify(wakeRecord(w, { agent, round: w.round ?? 0 }), null, 2));
  writeFileSync(join(outDir, 'pins.json'), '{}\n');
  // How long this job waited for a runner, looked up once now that the job is running. Best effort: null if unknown.
  // Two API calls per agent run, so off by default: the metrics backfill (actions.mjs) fills queued_s from Actions
  // later, in one batch. SKID_QUEUE_LOOKUP=1 turns the in-run lookup back on.
  const lookupQueue = a.offline !== true && (given != null || process.env.SKID_QUEUE_LOOKUP === '1');
  const queued = await queuedFor({ runId: lookupQueue ? process.env.GITHUB_RUN_ID : undefined, agent, gh: lookupQueue ? (given ?? tryClient()) : null });
  // An implementer's work package, as far as this run knows it: the criteria in the brief, and the review round.
  // apply adds what the change touched.
  let work = null;
  // The review round's fields (review_mode, triggers, changed paths, audit), set once a code-reviewer round is planned.
  let roundFields = null;
  // The resume fields (#91): what a checkpoint restore did, or why none happened. Implementers only.
  let resumeFields = {};
  const record = (outcome, modelCalls, stdout) => {
    const t = { ...telemetry({ agent, w, model, effort, started, stdout, outcome, modelCalls, schemaSha: fileSha(schemaPath) }), queued_s: queued };
    if (work) t.work = work;
    if (roundFields) Object.assign(t, roundFields);
    Object.assign(t, resumeFields);
    writeFileSync(join(outDir, 'run.json'), JSON.stringify(t, null, 2));
    summary(`${agent} ${outcome} (hop ${w.hop}, ${model}/${effort}): ${modelCalls} model call(s), ${Math.round(t.wall_ms / 1000)} s, ${t.num_turns ?? 0} turns, est. cost $${t.cost_usd ?? 0}, cache read ${t.usage.cache_read_input_tokens ?? 0} / write ${t.usage.cache_creation_input_tokens ?? 0} tokens`);
  };
  const stop = (reason) => {
    writeFileSync(join(outDir, 'stop.json'), JSON.stringify({ reason }, null, 2));
    summary(`${agent} stopped before starting: ${reason}`);
    record('stopped', 0);
  };
  // verify never stops a PR's thread: a capture that cannot run is a result that says "No evidence" and why.
  const noEvidence = (reason) => {
    const why = String(reason).replace(/\s+/g, ' ').trim().slice(0, 300);
    writeFileSync(outFile, JSON.stringify({ status: 'no-evidence', reason: why, summary_markdown: `Nothing was captured: ${why}.` }, null, 2));
    summary(`verify: no evidence: ${why}`);
    record('result', 0);
  };

  // Agents woken on an issue get it in the prompt, so reading their subject never hinges on a tool call.
  // Agents working on a PR get the issue it implements: the brief and plan are their spec.
  let context;
  let contextRole = 'subject';
  let gh = null;
  if (a.offline !== true) {
    gh = given ?? client();
    if (w.subject?.type === 'issue') {
      try { context = await issueContext(gh, w.subject.number, { related: agent === 'triage' }); }
      catch (e) {
        if (IMPLEMENTERS.includes(agent)) return stop(`could not read issue #${w.subject.number} to check its contract: ${e.message}`);
        console.error(`could not fetch issue #${w.subject.number}; the agent will read it itself: ${e.message}`);
      }
    } else if (w.subject?.type === 'pr' && SPEC_READERS.has(agent)) {
      try {
        const pr = await gh.req('GET', `/repos/{repo}/pulls/${w.subject.number}`);
        const n = linkedIssueNumber(pr.body, pr.head?.ref);
        if (n) { context = await issueContext(gh, n); contextRole = 'spec'; }
      } catch (e) { console.error(`could not fetch the spec for PR #${w.subject.number}: ${e.message}`); }
    }
  }
  // Reviewers and fixers of a pull request are shown its review threads: what is open, what must be answered.
  // A failed read leaves them out of the prompt; apply reads them again before it decides anything.
  // The escape check (#72): a triage run on an issue gets the merged PRs that touched the paths its report names.
  if (agent === 'triage' && context && w.subject?.type === 'issue') {
    writeFileSync(join(outDir, 'escape-candidates.json'), JSON.stringify(escapeSearch(context), null, 2));
  }
  const escape = agent === 'triage' ? readEscapeCandidates(outDir) : undefined;
  let threads;
  if (a.offline !== true && w.subject?.type === 'pr' && THREAD_READERS.has(agent)) {
    try { threads = await readThreads(client(), w.subject.number); }
    catch (e) { console.error(`could not read the review threads of PR #${w.subject.number}; they are not in the prompt: ${e.message}`); }
  }
  // The brief and plan go in whole, verified against the pin taken at approval. An implementer on an
  // issue cannot start without them.
  let contract;
  if (context && agent !== 'triage') {
    const implementing = IMPLEMENTERS.includes(agent) && w.subject?.type === 'issue';
    const r = resolveContract(context, { pin: w.contract, requireBrief: implementing, requirePlan: implementing && kindsOf(context.labels ?? []).includes('systems') });
    if (!r.ok) return agent === 'verify' ? noEvidence(`the approved contract cannot be verified: ${r.reason}`) : stop(r.reason);
    contract = r;
  }
  writeFileSync(join(outDir, 'pins.json'), JSON.stringify(pinsRecord(contract), null, 2));
  if (IMPLEMENTERS.includes(agent)) work = { criteria: contract?.brief ? parseCriteria(contract.brief.body ?? '').length : null, review_round: w.round ?? 0 };
  // Resume (#91): an implementer's validated checkpoint goes back into the checkout before the model runs. `--resume`
  // names the resolution file; by default it is the one the resolve step wrote beside the run's output.
  let resume;
  if (IMPLEMENTERS.includes(agent)) {
    const r = resumeImplementer({ resolutionPath: String(a.resume ?? join(outDir, 'checkpoint-resolution.json')), subject: w.subject ?? {}, repo: process.cwd() });
    resume = r.resume ?? undefined;
    resumeFields = { resumed_from: r.resumed_from, checkpoint_skipped: r.checkpoint_skipped, resume_saved_commits: r.resume_saved_commits };
    summary(r.resume ? `resumed from checkpoint ${r.resume.run} (${r.resume.action})` : `starting fresh${r.checkpoint_skipped.length ? `: ${r.checkpoint_skipped.map((s) => s.reason).join('; ')}` : ''}`);
  }

  if (agent === 'verify') {
    // Skipped by the route (docs, story, harness or chore-only change; no pinned criteria): no capture, no model.
    if (w.skip) {
      const why = String(w.skip).slice(0, 300);
      writeFileSync(outFile, JSON.stringify({ status: 'skipped', reason: why, summary_markdown: `Not captured: ${why}.` }, null, 2));
      return record('result', 0);
    }
    // The capture driver must be able to run before any model is paid for. Its refusal says why.
    if (a.offline !== true) {
      const p = spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts', 'unreal', 'capture.ps1'), '-Preflight'], { cwd: ROOT, encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 });
      process.stdout.write(p.stdout ?? '');
      if (p.error || p.status !== 0) {
        return noEvidence((/^REASON: (.+)$/m.exec(p.stdout ?? '')?.[1]) ?? (p.error ? `could not run capture.ps1: ${p.error.message}` : `capture.ps1 -Preflight exited ${p.status}`));
      }
      // The capture needs the editor serving, as content-builder's does.
      if (process.env.SKID_ENSURE_MCP !== '0') {
        const m = spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts', 'unreal', 'ensure-mcp.ps1')], { cwd: ROOT, encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 });
        process.stdout.write(m.stdout ?? '');
        if (m.error || m.status !== 0) return noEvidence((/^REASON: (.+)$/m.exec(m.stdout ?? '')?.[1]) ?? 'Unreal MCP did not start');
      }
    }
  }

  if (agent === 'perf-sentinel') {
    const perf = perfPreflight(outDir, w.skipCapture === true);
    const st = perfStatus(perf, w.subject);
    summary(`perf capture of ${String(perf.sha).slice(0, 12)}: ${perf.status}; ${st.description}`);
    // Routine results are published from the capture alone. The model is woken only to explain a regression.
    if (!st.regressed) {
      writeFileSync(outFile, JSON.stringify(perfReport(perf, w.subject), null, 2));
      return record('result', 0);
    }
  }

  // content-builder works through the editor's MCP server. Make sure one is serving before paying for a
  // model call; if none can be started, stop with the reason and a blocker rather than a model that
  // can't do the job. (Other agents never need the editor, and a live editor blocks compiles.)
  if (agent === 'content-builder' && a.offline !== true && process.env.SKID_ENSURE_MCP !== '0') {
    const m = spawnSync('pwsh', ['-NoProfile', '-File', join(ROOT, 'scripts', 'unreal', 'ensure-mcp.ps1')], { cwd: ROOT, encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 });
    process.stdout.write(m.stdout ?? '');
    if (m.error) return stop(`could not run scripts/unreal/ensure-mcp.ps1: ${m.error.message}`);
    if (m.status !== 0) {
      const why = /^REASON: (.+)$/m.exec(m.stdout ?? '')?.[1] ?? `ensure-mcp.ps1 exited ${m.status}`;
      return stop(`Unreal MCP is not available: ${why}. Start the editor with -ModelContextProtocolStartServer (or fix the above), then remove and re-add \`spec:approved\` (this clears \`blocker\`).`);
    }
  }

  // Windows-lane agents and implementers (on any lane) read only what project members and the factory
  // wrote; spec context is the project's word too. The lane alone is not enough: a hosted implementer
  // still edits factory/ and .github/.
  const projectOnly = projectOnlyFor(agent, w, contextRole);
  // Before approval the brief and plan are still being written: the spec agents fold in the authorised
  // amendments (unpinned). Nothing here stops a run; an amendment is requirements, not a gate.
  let amendments;
  if (context && gh && PRE_APPROVAL_AGENTS.has(agent) && w.subject?.type === 'issue') {
    const found = await amendmentsFor(gh, context);
    // The active set, raw: prompts render each body with its superseded items replaced by placeholders.
    amendments = {
      pinned: false,
      list: found.effective.active.map(({ id, author, body, supersededItems }) => ({ id, author, body, supersededItems })),
      superseded: found.effective.superseded,
    };
    summary(`${found.effective.active.length} amendment(s) to fold in; ${found.effective.superseded.length} superseded; ${found.ignored.length} ignored.`);
  }
  // Reviewers and the test-engineer are told a known external wait (and not to report it as a defect).
  const dependency = (agent === 'code-reviewer' || agent === 'test-engineer') && gh && w.subject?.number
    ? (await prDependencyContext(gh, w.subject.number)).dependency : undefined;
  // Incremental review (#122), behind INCREMENTAL_REVIEW_ENABLED (`--incremental` overrides it). A later code-reviewer
  // round gets the prior findings and the changed files. With the switch off this makes no GitHub call and the prompt is unchanged.
  let incremental;
  if (agent === 'code-reviewer' && w.subject?.type === 'pr' && w.data?.audit === true) {
    // The shadow full review of a sampled incremental round (#165): a full review of the same head, with no decision and no package.
    roundFields = auditRoundFields(w.data);
  } else if (agent === 'code-reviewer' && gh && w.subject?.type === 'pr') {
    const incrementalOn = a.incremental === undefined ? INCREMENTAL_REVIEW_ENABLED : (a.incremental === true || a.incremental === 'true');
    try {
      // A review.rerun dispatch (needs_full_review, #122) asks for the full review of this head; its reason goes in run.json.
      const requested = w.data?.full_review === true ? { trigger: 'reviewer-request', detail: String(w.data.reason ?? 'the reviewer asked for a full review').slice(0, 300) } : null;
      // The audit sample (#165): --audit-rate overrides INCREMENTAL_AUDIT_RATE for this run. Deterministic per PR and head.
      const { rate, notice } = parseAuditRate(a['audit-rate']);
      if (notice) console.error(notice);
      const head = w.subject.headSha ?? null;
      const auditSample = auditSampleOf({ pr: w.subject.number, head, rate });
      const plan = await reviewRoundPlan({ gh, pr: w.subject.number, head, pins: pinsRecord(contract), enabled: incrementalOn, requested, auditSample });
      incremental = plan.incremental;
      roundFields = plan.review;
    } catch (e) {
      console.error(`incremental review: this round runs in full; the plan could not be made: ${e.message}`);
    }
  }
  const prompt = buildPrompt(agent, { subject: w.subject, hop: w.hop, event: w.event, data: w.data, context, contract, amendments, projectOnly, contextRole, threads, dependency, incremental, resume, escape });
  const claudeArgs = runArgs(agent, w, a, readFileSync(schemaPath, 'utf8'));
  const env = { ...process.env, SKID_FACTORY_AGENT: agent, SKID_FACTORY_HOP: String(w.hop) };
  // The prompt goes on stdin: a long issue thread would overflow one argument (Linux ~128 KB) or the
  // Windows command line (~32 K characters).
  const r = spawnSync(process.env.CLAUDE_BIN ?? 'claude', claudeArgs, { cwd: ROOT, env, input: prompt, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024, shell: false });
  if (r.error) { record('failed', 0); throw r.error; }
  try { finishRun(r, { schema: readJson(schemaPath), agent, outFile, transcriptDir: String(a['transcript-dir'] ?? 'transcript') }); }
  catch (e) {
    // How the run ended, for a checkpoint (#91): the subtype (turns or budget) and the exit code, never the transcript.
    writeFileSync(join(outDir, 'run-end.json'), JSON.stringify(runEndRecord(r.stdout, r.status), null, 2));
    record('failed', 1, r.stdout);
    throw e;
  }
  record('result', 1, r.stdout);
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
export function finishRun(r, { schema, agent, outFile, transcriptDir }) {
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
  const errors = [...validate(schema, result), ...readyErrors(agent, result)];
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

/**
 * The result as the trusted (default-branch) schema accepts it. Fields the default branch does not know
 * yet are dropped with a warning rather than failing the run: consumers roll out before producers.
 */
function acceptResult(agent, result, verb) {
  const schema = readJson(join(ROOT, 'factory', 'schemas', `${agent}.json`));
  const { value, stripped } = stripUnknown(schema, result);
  if (stripped.length) console.error(`::warning::${agent} emitted fields this schema does not know; ignored: ${stripped.join(', ')}`);
  const errors = [...validate(schema, value), ...readyErrors(agent, value)];
  if (errors.length) throw new Error(`refusing to ${verb} invalid output:\n${errors.join('\n')}`);
  return value;
}

/**
 * A result is for the commit its agent checked out. If the PR has moved on (or closed) since, the result
 * describes code that is no longer there: do not act on it. `ownPush` is the commit this apply job just
 * pushed for the same run, which moves the head legitimately.
 */
export async function staleReason(gh, subject, ownPush) {
  if (subject?.type !== 'pr') return null;
  const live = await gh.req('GET', `/repos/{repo}/pulls/${subject.number}`);
  if (live.state !== 'open') return `pull request #${subject.number} is ${live.state}`;
  if (!subject.headSha) return null;   // a wake from before commits were pinned: nothing to compare
  const heads = [subject.headSha, ownPush].filter(Boolean);
  if (!heads.includes(live.head?.sha)) return `pull request #${subject.number} moved from ${String(subject.headSha).slice(0, 12)} to ${String(live.head?.sha).slice(0, 12)} while the agent ran`;
  return null;
}

/** Fold this run's telemetry, and what it did to review threads, into the subject's scorecard. Measuring must never fail the job. */
async function scorecard(gh, subject, outDir, events = []) {
  const f = join(outDir, 'run.json');
  if (!subject?.number || !existsSync(f)) return;
  try { await recordRun(gh, subject, readJson(f), { events }); } catch (e) { console.error(`scorecard not updated: ${e.message}`); }
}

/**
 * The PR's review threads as apply sees them before it plans, or undefined for a subject with none to read.
 * A reviewer must not decide the PR's status without knowing its threads: if they cannot be read, the run fails
 * and the status stays pending. A fixer without them simply gets no replies.
 */
async function snapshotThreads(gh, subject, agent) {
  if (subject?.type !== 'pr' || !THREAD_READERS.has(agent)) return undefined;
  try { return await readThreads(gh, subject.number); }
  catch (e) {
    if (REVIEW_AGENTS.includes(agent)) throw new Error(`could not read the review threads of PR #${subject.number}; nothing was applied: ${e.message}`);
    console.error(`could not read the review threads of PR #${subject.number}; no replies posted: ${e.message}`);
    return undefined;
  }
}

/** The threads after this run's effects, for the scorecard's events. Null when they cannot be read. */
async function threadsAfter(gh, subject) {
  try { return await readThreads(gh, subject.number); }
  catch (e) { console.error(`review threads not re-read for the scorecard: ${e.message}`); return null; }
}

/** `scorecard --pr N | --issue N` publishes one card's roll-up now (it happens on close anyway); `scorecard report [--limit N] [--json]` adds them up for a retro. */
async function cmdScorecard(a) {
  if (a._[1] === 'report') return cmdReport(a);
  const gh = client();
  const n = Number(a.pr ?? a.issue);
  if (!n) throw new Error('usage: scorecard --pr <n> | --issue <n> | report');
  const body = await finalizeCard(gh, { type: a.pr ? 'pr' : 'issue', number: n });
  console.log(body ?? `#${n} has no scorecard yet`);
}

/**
 * `scorecard report`: the roll-up for a retro. With no output flag it prints to stdout (markdown, or JSON with --json).
 * `--summary` appends the markdown to the workflow summary; `--out <dir>` writes factory-metrics.md and
 * factory-metrics.json there; `--load <path>` reads the runner's load CSV. A missing input is reported in the
 * output and never fails the report.
 */
async function cmdReport(a) {
  if (a.out === true) throw new Error('usage: scorecard report --out <dir>');
  if (a.load === true) throw new Error('usage: scorecard report --load <path>');
  const gh = client();
  const items = await collect(gh, { limit: a.limit === undefined ? 100 : Number(a.limit) });
  // The Unattributed line: runs no item claims (schedule, reconcile sweeps). Measuring must not fail the report: null when unread.
  const unattributed = await unattributedIn(gh, items).catch((e) => { console.error(`unattributed runs not read: ${e.message}`); return null; });
  const outputs = reportOutputs(items, { load: readLoad(loadPath(a.load)), unattributed });
  const writing = a.out !== undefined || a.summary === true;
  if (a.out !== undefined) {
    const written = writeReportFiles(String(a.out), outputs, { root: ROOT, isIgnored: ignoredIn(ROOT) });
    console.log(`wrote ${written.join(' and ')}`);
  }
  if (a.summary === true) {
    if (!appendSummary(outputs.md)) console.log('GITHUB_STEP_SUMMARY is not set: nothing appended to the workflow summary');
  }
  if (!writing) console.log(a.json ? outputs.json : outputs.md);
}

/**
 * The last step of the apply job, always run. It reads what the run left in out/ and the outcome of each step,
 * decides the run's one outcome and publishes it (start comment, run.json, ledger, summary, `::error::`). It never
 * fails the job: every write is best effort inside finalizeRun. Sets `outcome` and `preserve` as step outputs.
 */
async function cmdFinalize(a) {
  const outDir = String(a.out ?? 'out');
  let wake = {};
  try { wake = parseWake(a) ?? {}; } catch (e) { console.error(`finalize: no usable wake: ${e.message}`); }
  let gh = null;
  try { gh = client(); } catch { gh = null; }   // no token: the outcome is still decided and written to the summary
  const { outcome, preserve } = await finalizeRun({ wake, outDir, env: process.env, gh, log: summary, annotate: (m) => console.log(m), now: new Date() });
  try { setOutput('outcome', outcome); setOutput('preserve', preserve ? 'true' : 'false'); }
  catch (e) { console.error(`finalize: step outputs not written: ${e.message}`); }
}

/**
 * The escape candidates for a triage run (#72): the paths its title and body name that exist in the tree, and the
 * merged PRs that touched them. Read-only git; a git failure leaves no candidates, and the check says so.
 */
function escapeSearch(context) {
  const paths = extractPaths(`${context.title ?? ''}\n${context.body ?? ''}`, (p) => existsSync(join(ROOT, p)));
  try {
    const found = candidates({ repoDir: ROOT, paths, defectIsSource: paths.some((p) => p.startsWith('Source/')) });
    return { paths, candidates: found.candidates, searched: found.searched };
  } catch (e) {
    console.error(`escape candidates not read: ${e.message}`);
    return { paths, candidates: [], searched: [] };
  }
}

/** The candidates file cmdRun wrote, or undefined when the run had none (not a triage run on an issue). */
function readEscapeCandidates(outDir) {
  const f = join(outDir, 'escape-candidates.json');
  if (!existsSync(f)) return undefined;
  try { return readJson(f); }
  catch (e) { console.error(`escape candidates not read: ${e.message}`); return undefined; }
}

/** Add fields to out/run.json when it exists, so the finalizer can name what landed or was dropped. Never throws. */
function mergeRunJson(outDir, fields) {
  try {
    const f = join(outDir, 'run.json');
    if (existsSync(f)) writeFileSync(f, JSON.stringify({ ...readJson(f), ...fields }, null, 2));
  } catch (e) { console.error(`run.json not updated: ${e.message}`); }
}

/**
 * The scope of this round's review as the run wrote it (#122 part 2b): an incremental round may close only the threads
 * on the files it was given. A full round, or a run with no run.json, has no scope and closes as before.
 */
export function reviewScope(outDir) {
  const run = readIfExists(join(outDir, 'run.json')) ?? {};
  if (run.review_mode !== 'incremental') return undefined;
  return { mode: 'incremental', changed: Array.isArray(run.review_changed) ? run.review_changed : [] };
}

/** The review mode this run recorded in run.json ('full' or 'incremental'), or null when it recorded none. */
export function runReviewMode(outDir) {
  const mode = (readIfExists(join(outDir, 'run.json')) ?? {}).review_mode;
  return REVIEW_MODES.includes(mode) ? mode : null;
}

/**
 * The round record a full code-reviewer review leaves on its PR (#122). An incremental round does not rewrite it: the
 * record stays the last full review's. Returns no effects for other agents, other subjects and an incremental round.
 */
export async function roundRecordEffects({ gh, agent, w, result, outDir }) {
  if (agent !== 'code-reviewer' || w.subject?.type !== 'pr' || !w.subject.number || !w.subject.headSha) return [];
  const run = readIfExists(join(outDir, 'run.json')) ?? {};
  if (run.review_mode === 'incremental') return [];
  return reviewRecordWrite({
    gh,
    pr: w.subject.number,
    head: w.subject.headSha,
    pins: readIfExists(join(outDir, 'pins.json')) ?? {},
    result,
  });
}

/**
 * Writes the round record after the review's own effects have landed. Best-effort: a failed write is logged and the
 * apply carries on, so thread events, verify and the summary still run. The next round then reads the older record,
 * which at worst asks for a full review. Returns whether a record was written.
 */
export async function storeRoundRecord({ gh, agent, w, result, outDir }) {
  try {
    const effects = await roundRecordEffects({ gh, agent, w, result, outDir });
    if (!effects.length) return false;
    await execute(gh, effects);
    return true;
  } catch (e) {
    console.error(`round record not written: ${e.message}`);
    return false;
  }
}

/** Whether these effects open the docs batch's pull request. */
function docsOpened(effects) {
  return effects.some((e) => e.op === 'createPr' && e.head === DOCS_BRANCH && Number.isInteger(e.result?.number));
}

/**
 * Closes any factory/docs duplicate the factory opened, keeping the lowest-numbered one (docsDuplicateEffects). A
 * failure is logged, not thrown: the pull request this run opened is already published.
 */
export async function closeDocsDuplicates(gh) {
  try {
    const fx = docsDuplicateEffects(await openDocsPrs(gh), factoryBotLogin());
    if (fx.length) await execute(gh, fx);
  } catch (e) { console.error(`docs duplicate check: ${sanitize(e.message)}`); }
}

/**
 * The audit of a sampled incremental round (#165), queued by that round's apply. It sends one review.audit dispatch to
 * wake the code-reviewer in full mode on the same head. Nothing else: the round's own verdict, threads and status are
 * as they were. A round that cannot be audited records why in run.json (skipped, never a miss and never a pass).
 * Best effort: a failed dispatch is logged and the apply carries on.
 */
export async function dispatchAudit({ gh, w, result, outDir, threads }) {
  const run = readIfExists(join(outDir, 'run.json')) ?? {};
  if (run.review_mode !== 'incremental' || run.review_audit !== true) return;
  if (!w.subject || w.subject.type !== 'pr' || !w.subject.number || !w.subject.headSha) return;
  const planned = auditDispatch({
    mode: run.review_mode,
    audit: run.review_audit,
    escalated: Boolean(reviewerEscalation(result, 'incremental')),
    hop: w.hop,
    round: w.round ?? 0,
    subject: w.subject,
    runId: process.env.GITHUB_RUN_ID ?? null,
    findings: roundFindings({ judged: judgeFindings(result.comments ?? [], 'code-reviewer'), resolutions: result.thread_resolutions ?? [], threads: threads ?? [] }),
    changed: Array.isArray(run.review_changed) ? run.review_changed : [],
  });
  if (!planned) return;
  if (planned.skip) {
    mergeRunJson(outDir, { audit_result: 'skipped', audit_skip: planned.skip, audit_reason: planned.reason });
    summary(`Audit of this round not run: ${planned.reason}. Not a miss and not a pass.`);
    return;
  }
  try {
    await execute(gh, [{ op: 'dispatch', type: planned.dispatch.type, payload: planned.dispatch.payload }]);
    summary(`Shadow full review of ${String(w.subject.headSha).slice(0, 12)} queued (review.audit). It is measured, not posted.`);
  } catch (e) {
    console.error(`audit not queued: ${e.message}`);
    mergeRunJson(outDir, { audit_result: 'skipped', audit_skip: 'not-sent', audit_reason: String(e.message ?? e).slice(0, 200) });
  }
}

/**
 * The shadow full review of a sampled incremental round (#165). It is read-only toward the PR: no review, comment,
 * thread, status, round record, verify or start comment. It compares its findings with the incremental round's, which
 * the dispatch carried, and records the result in run.json and the scorecard. A head that moved or a PR that closed
 * while it ran drops the audit: not a miss, not a pass.
 */
export async function applyAudit({ w, result, outDir, dry, given }) {
  const shadow = roundFindings({ judged: judgeFindings(result.comments ?? [], 'code-reviewer') });
  const compared = compareAudit({
    shadow,
    incremental: Array.isArray(w.data?.findings) ? w.data.findings : [],
    changed: Array.isArray(w.data?.changed) ? w.data.changed : [],
  });
  if (dry) { console.log(JSON.stringify(compared, null, 2)); return; }
  const gh = given ?? client();
  const stale = await staleReason(gh, w.subject, null).catch((e) => `the pull request could not be read (${e.message})`);
  if (stale) {
    mergeRunJson(outDir, { audit_result: 'skipped', audit_skip: 'dropped', audit_reason: stale });
    summary(`Audit dropped: ${stale}. Not a miss and not a pass.`);
    await scorecard(gh, w.subject, outDir);
    return;
  }
  mergeRunJson(outDir, compared);
  summary(`Audit of the incremental round (run ${w.data?.run_id ?? '?'}): ${compared.audit_result}; ${compared.audit_findings} finding(s), ${compared.audit_misses} miss(es), ${compared.audit_missed_in_unchanged} in unchanged files. Shadow only: nothing was posted.`);
  await scorecard(gh, w.subject, outDir);
}

/**
 * execute, recording in run.json what reached GitHub and whether the publish held. A failure part-way writes the
 * scorecard before the original error is rethrown unchanged: the run is measured even though it did not finish.
 */
async function executeRecording(gh, effects, outDir, subject) {
  const landed = [];
  try {
    const out = await execute(gh, effects, { onEffect: (e) => landed.push(e.op) });
    // A pull request opened already awaiting Lore gets its dependency comment now that its number exists.
    for (const e of effects) {
      if (e.op !== 'createPr' || !e.dependency || !e.result?.number) continue;
      const existing = await prDependencyContext(gh, e.result.number);
      await execute(gh, setDependencyEffects({ issue: e.result.number, record: e.dependency, existingCommentId: existing.dependency.commentId ?? null, headSha: e.result.head?.sha ?? null, runUrl: runUrlOf() }));
    }
    mergeRunJson(outDir, appliedFields(effects, landed, false));
    return out;
  } catch (e) {
    mergeRunJson(outDir, { landed, ...appliedFields(effects, landed, true) });
    await scorecard(gh, subject, outDir);
    throw e;
  }
}

/** A client, or null when no token is set: for best-effort reads that can do without one. */
const tryClient = () => { try { return client(); } catch { return null; } };

/**
 * What an implementer's change did, added to its run's work package: the modules and files added (against main),
 * and whether it finished with no human step (see finishedUnattended: pushed, ready, and no Lore assets for a human to submit). Best effort: a git read
 * that fails leaves those figures null, and nothing here fails the job.
 */
export function recordPackage(outDir, pushedSha, result) {
  const f = join(outDir, 'run.json');
  try {
    if (!existsSync(f)) return;
    const t = readJson(f);
    const figures = { unattended: finishedUnattended(pushedSha, result), modules: null, files_added: null };
    if (!pushedSha) { figures.modules = []; figures.files_added = 0; }
    else {
      try {
        figures.modules = modulesOf(changedVsMain(pushedSha));
        figures.files_added = git(['diff', '--name-only', '--no-renames', '--diff-filter=A', `refs/remotes/origin/main...${pushedSha}`]).split('\n').filter(Boolean).length;
      } catch (e) { console.error(`work package files not read: ${e.message}`); }
    }
    writeFileSync(f, JSON.stringify({ ...t, work: { ...(t.work ?? {}), ...figures } }, null, 2));
  } catch (e) { console.error(`work package not recorded: ${e.message}`); }
}

/** The reviewers whose findings can be non-blocking nits for the bulk-fix issue. */
const REVIEWERS_WITH_NITS = new Set(['code-reviewer', 'originality-reviewer']);

/**
 * The scorecard's review counts: blocking, nits, demoted and each blocking reason, as the policy judged
 * them. Written beside the run's telemetry, so the scorecard can total them with the rest of the run.
 * `finding_classes` (#164) is one class-keyed record per finding, in review order, for the line review (#73). It covers the
 * same list as the counts, so it has one entry per counted finding (a docs hint is counted, as it always was).
 * `finding_classes_v` (#164) is the CLASS_VERSION the keys were made under, so a later change to the normalisation can be
 * told apart from these records.
 */
export function recordFindings(outDir, agent, result) {
  const f = join(outDir, 'run.json');
  if (!existsSync(f)) return;
  const list = agent === 'code-reviewer' ? result.comments : result.findings;
  const judged = judgeFindings(list ?? [], agent);
  const findings = findingCounts(judged);
  const finding_classes = judged.map((j) => findingClass(j, agent));
  writeFileSync(f, JSON.stringify({ ...readJson(f), findings, finding_classes, finding_classes_v: CLASS_VERSION }, null, 2));
}

export async function cmdApply(a, { gh: given } = {}) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const resultPath = String(a.result ?? 'result.json');
  const outDir = dirname(resultPath) || '.';
  const dry = Boolean(a['dry-run']);
  const runUrl = process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : undefined;
  const ctxBase = { hop: w.hop, round: w.round ?? 0, subject: w.subject, data: w.data, runUrl, defaultBranch: a.base ?? 'main' };
  // The candidates cmdRun wrote for a triage run (#72); the escape comment and run.json are both planned from them.
  const escapeCands = agent === 'triage' ? readEscapeCandidates(outDir) : undefined;

  // The shadow full review of a sampled incremental round (#165) that produced no result is measured as skipped, and
  // never posted: a stop on the PR would be a comment the audit is not allowed to make.
  if (agent === 'code-reviewer' && w.data?.audit === true && !existsSync(resultPath)) {
    mergeRunJson(outDir, { audit_result: 'skipped', audit_skip: 'dropped', audit_reason: 'the shadow review produced no result' });
    if (!dry) await scorecard(given ?? client(), w.subject, outDir);
    summary('Audit of a sampled incremental round produced no result: not a miss and not a pass.');
    return;
  }

  const stopFile = join(outDir, 'stop.json');
  if (!existsSync(resultPath) && existsSync(stopFile)) {
    const effects = useStartComment(stopEffects(agent, readJson(stopFile), ctxBase), w.start, w.subject?.number, agent, runUrl);
    if (dry) { console.log(JSON.stringify(effects, null, 2)); return; }
    const gh0 = given ?? client();
    await execute(gh0, effects);
    mergeRunJson(outDir, { disposition: 'none' });   // stopped before a result: nothing was published
    await scorecard(gh0, w.subject, outDir);
    summary(`${agent} was stopped before starting; said why on the thread`);
    return;
  }

  const result = acceptResult(agent, readJson(resultPath), 'apply');
  if (agent === 'verify') return applyVerify({ w, result, outDir, ctxBase, runUrl, dry });
  if (agent === 'code-reviewer' && w.data?.audit === true) return applyAudit({ w, result, outDir, dry, given });
  // perf.json is written by the factory before perf-sentinel runs; the agent cannot write it.
  const perfFile = join(outDir, 'perf.json');
  const perf = agent === 'perf-sentinel' && existsSync(perfFile) ? readJson(perfFile) : undefined;
  // pushed.json is written by `push` in this job when it pushed the agent's commits.
  const pushedFile = join(outDir, 'pushed.json');
  const pushed = existsSync(pushedFile) ? readJson(pushedFile) : null;
  if (dry) {
    // A dry run plans against the threads in --threads (a JSON array of threads as threads.mjs normalises them), or none.
    const threads = a.threads ? readJson(String(a.threads)) : [];
    // A dry docs-keeper plan takes the open docs pull request as `--open-docs-pr N` (or `none`); it is not read from GitHub here.
    const openDocsPr = agent === 'docs-keeper' ? dryOpenDocsPr(a['open-docs-pr']) : undefined;
    const planned = planEffects(agent, result, { ...ctxBase, perf, nitsIssue: undefined, pushed: undefined, threads, openDocsPr, escape: escapeCands });
    console.log(JSON.stringify(useStartComment(planned, w.start, w.subject?.number, agent, runUrl), null, 2));
    return;
  }
  const gh = given ?? client();
  const stale = await staleReason(gh, w.subject, pushed?.sha);
  if (stale) {
    summary(`Not applying ${agent}'s result: ${stale}. The new head gets its own run.`);
    mergeRunJson(outDir, droppedFields(stale));
    if (w.start) await execute(gh, [{ op: 'updateComment', id: w.start, body: finishedBody(agent, `result dropped: ${stale}`, runUrl) }]);
    await scorecard(gh, w.subject, outDir);   // the model calls were paid for even though the result was dropped
    return;
  }
  const threads = await snapshotThreads(gh, w.subject, agent);
  // A review says where its nits went: the bulk-fix issue's number, when it exists yet.
  const nitsIssue = REVIEWERS_WITH_NITS.has(agent) ? await nitsNumber(gh) : undefined;
  // The docs batch opens its pull request only when none is open: read that now, unknown means refuse (see planEffects).
  // This apply job runs after the push job, so the read is after the push (the push refuses while one is open, see pushBundle).
  const openDocsPr = agent === 'docs-keeper' ? await openDocsPrNumber(gh) : undefined;
  // A build doctor's awaiting record edits the PR's dependency comment in place: its current state is read here.
  const dependency = agent === 'build-doctor' && gh && w.subject?.number ? (await prDependencyContext(gh, w.subject.number)).dependency : undefined;
  // A fix run that states closes reads its pull request's live body: updatePrBody is planned only if the closing line would change (#118).
  const livePr = IMPLEMENTERS.includes(agent) && w.subject?.type === 'pr' && w.subject.number && typeof result.closes === 'boolean'
    ? await readLivePr(gh, w.subject.number) : undefined;
  const planned = planEffects(agent, result, { ...ctxBase, perf, nitsIssue, pushed: Boolean(pushed), threads, openDocsPr, dependency, livePr, review: reviewScope(outDir), escape: escapeCands });
  // run.json carries the escape block the scorecard rolls up (#72); pending until a reply, none when no PR owns it.
  const escaped = escapeCheckFor(result, escapeCands);
  if (escaped) mergeRunJson(outDir, { escape: escapeBlock(escaped.check, escapeCands?.candidates?.length ?? 0) });
  const effects = useStartComment(planned, w.start, w.subject?.number, agent, runUrl);
  if (REVIEWERS_WITH_NITS.has(agent)) recordFindings(outDir, agent, result);
  await executeRecording(gh, effects, outDir, w.subject);
  // Two batches can both read no open docs pull request: a duplicate the factory opened is closed, the lowest number kept.
  if (docsOpened(effects)) await closeDocsDuplicates(gh);
  // The round record goes after the review's own effects and is read back by the next round, never by this one.
  // It is not behind the incremental switch: a full review always leaves one (#122 amendment 7767434209).
  const recorded = await storeRoundRecord({ gh, agent, w, result, outDir });
  // A sampled incremental round queues its shadow full review (#165). Best effort: it never fails this apply.
  if (agent === 'code-reviewer') await dispatchAudit({ gh, w, result, outDir, threads });
  if (IMPLEMENTERS.includes(agent)) recordPackage(outDir, pushed?.sha, result);
  summary(`Applied ${effects.length} effect(s) for ${agent}: ${effects.map((e) => e.op).join(', ')}${recorded ? '; round record written' : ''}`);
  // Reviewers' thread work, counted: what this run opened and resolved, from the threads before and after.
  const after = threads && REVIEW_AGENTS.includes(agent) ? await threadsAfter(gh, w.subject) : null;
  const events = after ? threadEvents(threads, after, { round: ctxBase.round, mode: runReviewMode(outDir) }) : [];
  await scorecard(gh, w.subject, outDir, events);
  // Once everything else is green on this commit, verify captures it (and the ready ping waits for verify).
  if (VERIFY_ENABLED && w.subject?.type === 'pr' && VERIFY_TRIGGERS.has(agent)) await requestVerify(gh, w);
}

/** Steps whose result can complete a PR's checks: after each, see whether verify may run. */
const VERIFY_TRIGGERS = new Set(['code-reviewer', 'originality-reviewer', 'perf-sentinel', 'test-engineer']);

/** Ask for verify when the PR's checks are green. Never fails the apply: a missed request is logged. */
async function requestVerify(gh, w) {
  try {
    const runUrl = process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : undefined;
    const r = await requestVerifyIfGreen(gh, w.subject.number, { hop: w.hop, round: w.round ?? 0, execute, runUrl });
    summary(r.requested ? `#${w.subject.number}: verify requested for ${String(w.subject.headSha ?? '').slice(0, 12)}` : `#${w.subject.number}: verify not requested: ${r.reason}`);
  } catch (e) { console.error(`verify request for #${w.subject.number} failed: ${e.message}`); }
}

/**
 * verify's result. The commit is checked first: a capture of an old head must not publish evidence, or
 * prune the evidence of the head that replaced it. Then the images are published (vetted by apply), the
 * brief's criteria are checked against the verdicts, and the comment and status are applied.
 */
export async function applyVerify({ w, result, outDir, ctxBase, runUrl, dry, gh: given }) {
  const n = w.subject?.number;
  const sha = w.subject?.headSha;
  const gh = dry ? null : (given ?? client());
  if (!dry) {
    const stale = await staleReason(gh, w.subject);
    if (stale) {
      summary(`Not applying verify's result: ${stale}. The new head gets its own run.`);
      mergeRunJson(outDir, droppedFields(stale));
      if (w.start) await execute(gh, [{ op: 'updateComment', id: w.start, body: finishedBody('verify', `result dropped: ${stale}`, runUrl) }]);
      await scorecard(gh, w.subject, outDir);
      return;
    }
  }
  // The brief's criteria are read from the pinned contract; if that read fails, the verdicts stand alone.
  const spec = dry ? { criteria: [] } : await specForPr(gh, n).catch((e) => { console.error(`could not read the contract of #${n}: ${e.message}`); return { criteria: [] }; });
  let evidence = { uploaded: [], dropped: [] };
  if (result.status === 'captured' && !w.skip && !dry) {
    const cf = captureFiles(outDir);
    const pub = await publishEvidence(gh, { pr: n, sha, files: cf.files, preDropped: cf.preDropped });
    evidence = { uploaded: pub.uploaded, dropped: pub.dropped };
    if (cf.problem) evidence.dropped.push({ name: 'capture', reason: cf.problem });
  }
  const reported = new Set((result.criteria ?? []).map((c) => c.criterion));
  const briefMissing = spec.criteria.filter((c) => !reported.has(c)).length;
  const planned = planEffects('verify', result, { ...ctxBase, skip: w.skip, evidence, briefCriteria: spec.criteria, briefMissing });
  // The PR keeps one evidence comment: a new head edits it in place, and only the run's own start comment is removed.
  const existing = dry ? null : await evidenceCommentOf(gh, n);
  const effects = placeEvidenceComment(planned, { startId: w.start, existingId: existing?.id, number: n, agent: 'verify', runUrl });
  if (dry) { console.log(JSON.stringify(effects, null, 2)); return; }
  await executeRecording(gh, effects, outDir, w.subject);
  summary(`Applied ${effects.length} effect(s) for verify: ${effects.map((e) => e.op).join(', ')}; ${evidence.uploaded.length} image(s) published, ${evidence.dropped.length} dropped`);
  await scorecard(gh, w.subject, outDir);
}

// The ready ping runs in its own workflow job (`ready`), serialized per PR, after apply. Apply
// never runs it, so a burst of applies on one PR cannot race the ping.
const READY_AGENTS = new Set(['code-reviewer', 'originality-reviewer', 'perf-sentinel', 'verify']);
export async function cmdReady(a) {
  const w = parseWake(a) ?? {};
  if (w.subject?.type !== 'pr' || !READY_AGENTS.has(w.agent)) { summary(`ready: no check for ${w.agent ?? 'unknown agent'}`); return; }
  const ready = await announceIfReady(client(), w.subject.number, { execute });
  summary(ready.ready ? `#${w.subject.number} is ready for review; reviewers notified` : `#${w.subject.number} not announced: ${ready.reason}`);
}

const git = (args, opts = {}) => {
  const r = spawnSync('git', ['-c', 'core.hooksPath=' + (process.platform === 'win32' ? 'NUL' : '/dev/null'), ...args], { cwd: ROOT, encoding: 'utf8', ...opts });
  if (r.status !== 0) {
    // The status travels with the error so failure.json can record an exit code; the message keeps git's words for the log.
    const e = new Error(`git ${args[0]} failed: ${r.stderr || r.stdout}`);
    e.status = r.status || 1;
    throw e;
  }
  return (r.stdout ?? '').trim();
};

/** The remote tip of a branch as this checkout knows it, or null when origin has no such branch. */
const remoteTip = (branch) => {
  const r = spawnSync('git', ['rev-parse', '-q', '--verify', `refs/remotes/origin/${branch}`], { cwd: ROOT, encoding: 'utf8' });
  return r.status === 0 ? r.stdout.trim() : null;
};

/**
 * Paths a branch adds or changes relative to main. A tree diff from the merge base, not `git log --name-only`:
 * log prints no files for merge commits and hides the source half of a rename, so an agent-built merge could
 * smuggle a file past a path guard. Renames are off so both the old and the new path are listed.
 */
const changedVsMain = (ref) => git(['diff', '--name-only', '--no-renames', `refs/remotes/origin/main...${ref}`]).split('\n').filter(Boolean);

/** Paths a nit-sweep may not touch: story data (the write-scene path) and binary assets (Lore). */
const SWEEP_REFUSED = [/^Content\/Data\/Story\//, /\.(uasset|umap)$/i];

/**
 * Agent job (#91, part 2a): after the agent exits, keep what an unfinished run left: commits ahead of origin and any
 * uncommitted changes, as out/checkpoint/ (bundle, patch, manifest). Best effort: it never fails the job. A ready
 * result writes nothing. Nothing is posted and nothing wakes an agent; the trusted side validates a checkpoint before use.
 */
function cmdCheckpoint(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const resultPath = String(a.result ?? 'result.json');
  const runDir = dirname(resultPath) || '.';
  const out = String(a.out ?? join('out', 'checkpoint'));
  const subject = w.subject ?? {};
  // The branch comes from the wake, never from the agent's result: a run with no result, or a hostile one, has the same branch.
  const branch = subject.type === 'pr' ? subject.headRef : `factory/issue-${subject.number}`;
  let result = null;
  try {
    const parsed = existsSync(resultPath) ? readJson(resultPath) : null;
    // Only a result that passes the schema is read at all; anything else counts as no result.
    if (parsed && validate(readJson(join(ROOT, 'factory', 'schemas', `${agent}.json`)), parsed).length === 0) result = parsed;
  } catch { result = null; }
  // A missing or unreadable run-end.json only drops the telemetry fields; it never stops the capture.
  let runEnd = {};
  try { if (existsSync(join(runDir, 'run-end.json'))) runEnd = readJson(join(runDir, 'run-end.json')) ?? {}; } catch { runEnd = {}; }
  const ended = { ...runEnd, outcome: a.ended ? String(a.ended) : null };
  try {
    const r = captureCheckpoint({
      repo: String(a.repo ?? ROOT), out, agent, runId: process.env.GITHUB_RUN_ID ?? null, hop: Number.isInteger(w.hop) ? w.hop : null,
      round: Number.isInteger(w.round) ? w.round : 0, subject, branch, result, ended,
      pins: readIfExists(join(runDir, 'pins.json')) ?? {},
    });
    summary(r.written ? `${agent}: checkpoint kept (${r.status}): ${r.commits} of ${r.commitsTotal} commit(s), ${r.uncommitted ? 'uncommitted changes' : 'no uncommitted changes'}${r.truncated ? ', truncated' : ''}` : `${agent}: no checkpoint: ${r.reason}`);
  } catch (e) {
    // Capture must never fail the job: it would recreate the loss it exists to prevent.
    console.error(`checkpoint not captured: ${String(e?.message ?? e).split('\n')[0].slice(0, 200)}`);
  }
}

/** The short reason a checkpoint step gives in its log line: the first line of the message, capped. */
const briefReason = (e) => String(e?.message ?? e).split('\n')[0].slice(0, 200);

/**
 * `checkpoint-resolve --wake JSON [--artifacts DIR] [--out out]` (#91, trusted side): find the newest checkpoint
 * that validates for this subject and write out/checkpoint-resolution.json. GET requests only: it posts no comment,
 * sets no label and dispatches nothing. Its git work writes no branch; the bundle is fetched under a scratch ref that
 * is removed before it returns. Any failure is a fresh start, and the file says why.
 */
async function cmdCheckpointResolve(a) {
  const w = parseWake(a);
  const subject = w.subject ?? {};
  const agent = a.agent ?? w.agent;
  // Only implementers resume (#91). Anyone else exits before any GitHub call.
  if (!IMPLEMENTERS.includes(agent)) { summary(`checkpoint: none for ${agent ?? 'unknown agent'} (only implementers resume)`); return; }
  const out = String(a.out ?? 'out');
  const artifactsDir = String(a.artifacts ?? join(process.env.RUNNER_TEMP || tmpdir(), 'checkpoint-artifacts'));
  const tip = spawnSync('git', ['rev-parse', '--verify', '-q', 'origin/main'], { cwd: process.cwd(), encoding: 'utf8' });
  const defaultTip = tip.status === 0 ? tip.stdout.trim() : null;
  let r;
  try {
    r = await resolveForSubject({ gh: client(), subject, artifactsDir, deps: gitDeps(process.cwd()), defaultTip, download: ghRunDownload });
  } catch (e) {
    r = { chosen: null, skipped: [{ run: null, step: 'resolve', reason: briefReason(e) }] };
  }
  const chosen = r.chosen
    ? { run: r.chosen.pointer.runId, artifact: r.chosen.pointer.artifact, dir: r.chosen.dir, action: r.chosen.action, changed: r.chosen.changed, drift: r.chosen.drift, reason: r.chosen.reason }
    : null;
  mkdirSync(out, { recursive: true });
  const body = { v: 1, subject: { type: subject.type ?? null, number: subject.number ?? null }, chosen, skipped: r.skipped };
  writeFileSync(join(out, 'checkpoint-resolution.json'), `${JSON.stringify(body, null, 2)}\n`);
  summary(chosen ? `checkpoint ${chosen.run}: ${chosen.action}` : `no checkpoint used: ${r.skipped.map((s) => `${s.run ?? '-'} ${s.step}`).join('; ') || 'none on this subject'}`);
}

/**
 * `checkpoint-pointer --wake JSON [--out out/checkpoint]` (apply job, #91): post the bot pointer for a kept
 * checkpoint, and edit the pointers beyond the newest few to superseded. Best effort: it never fails the job. It
 * writes nothing else: no label, no dispatch, no hop.
 */
async function cmdCheckpointPointer(a) {
  const w = parseWake(a);
  const dir = String(a.out ?? join('out', 'checkpoint'));
  try {
    const agent = String(w.agent ?? '');
    if (!agent) throw new Error('the wake names no agent');
    const r = await postPointer({
      gh: client(), subject: w.subject ?? {}, agent, artifact: `factory-${agent}-checkpoint`,
      manifest: readIfExists(join(dir, 'manifest.json')), notKept: existsSync(join(dir, 'not-kept.json')),
      runId: process.env.GITHUB_RUN_ID || null, bot: factoryBotLogin(),
    });
    summary(r.posted ? `${agent}: checkpoint pointer posted${r.superseded.length ? `; superseded ${r.superseded.join(', ')}` : ''}` : `${agent}: no checkpoint pointer: ${r.reason}`);
  } catch (e) {
    // A pointer that fails to post leaves the run's outcome unchanged: the checkpoint is simply not offered for resume.
    console.error(`checkpoint pointer not posted: ${briefReason(e)}`);
  }
}

/** Agent job: package the agent's commits (only what origin lacks) for the trusted apply job. */
function cmdBundle(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const resultPath = String(a.result ?? 'result.json');
  if (!existsSync(resultPath)) { summary(`${agent}: no result, nothing to bundle`); return; }
  const result = readJson(resultPath);
  const plan = pushPlan(agent, result, w.subject);
  const out = String(a.out ?? 'branch.bundle');
  if (!plan) { summary(`${agent}: nothing to push`); return; }
  // The tip the bundle was cut against: what the push must fast-forward from, recorded for a later republish.
  writeFileSync(join(dirname(resultPath) || '.', 'base.json'), JSON.stringify(baseRecord(plan.remote, remoteTip(plan.remote)), null, 2));
  const ahead = git(['rev-list', '--count', `refs/heads/${plan.local}`, '--not', '--remotes=origin']);
  if (ahead === '0') { summary(`${agent}: ${plan.local} has no new commits`); return; }
  // Run records are never committed, for any agent: a forced `git add` is refused here, before any bundle is written.
  refuseRunMetadata(`refs/heads/${plan.local}`, 'bundle refused');
  if (agent === 'nit-sweeper') {
    // A sweep tidies text and code. Story data and binary assets are never swept: they go through their own paths.
    const touched = changedVsMain(`refs/heads/${plan.local}`);
    const refused = [...new Set(touched.filter((f) => SWEEP_REFUSED.some((re) => re.test(f))))];
    if (refused.length) throw new Error(`nit-sweeper may not change ${refused.join(', ')}: story data and binary assets are not swept`);
  }
  if (agent === 'docs-keeper') {
    // The docs batch changes docs/, CLAUDE.md and the watermark only: no code, story data or binaries.
    const bad = docsPathViolations(changedVsMain(`refs/heads/${plan.local}`));
    if (bad.length) throw new Error(`docs-keeper may only change docs/, CLAUDE.md and ${DOCS_WATERMARK}; refused: ${bad.join(', ')}`);
  }
  git(['bundle', 'create', out, `refs/heads/${plan.local}`, '--not', '--remotes=origin']);
  summary(`${agent}: bundled ${ahead} commit(s) on ${plan.local} for ${plan.remote}`);
}

/**
 * Throws when the branch at `ref` changes run metadata (out/, transcript/) against main. The whole branch is refused, never
 * stripped: a bundle with a record in it is not pushed at all. Used by the bundle step and, on the trusted side, the push.
 */
function refuseRunMetadata(ref, verb) {
  const meta = committedRunMetadata(changedVsMain(ref));
  if (meta.length) throw new Error(`${verb}: run metadata is committed: ${meta.join(', ')}`);
}

/**
 * Apply job, docs batch: the fetched branch must change only docs paths, and its watermark must hold the main SHA
 * the run documented up to. That SHA must be on origin/main, so a watermark can never point past what was merged.
 */
function checkDocsBatch(ref, result) {
  const bad = docsPathViolations(changedVsMain(ref));
  if (bad.length) throw new Error(`docs-keeper may only change docs/, CLAUDE.md and ${DOCS_WATERMARK}; refused: ${bad.join(', ')}`);
  const shown = spawnSync('git', ['show', `${ref}:${DOCS_WATERMARK}`], { cwd: ROOT, encoding: 'utf8' });
  const problem = watermarkProblem(shown.status === 0 ? shown.stdout : null, result.watermark_to);
  if (problem) throw new Error(`docs-keeper: ${problem}`);
  const onMain = spawnSync('git', ['merge-base', '--is-ancestor', result.watermark_to, 'refs/remotes/origin/main'], { cwd: ROOT, encoding: 'utf8' });
  if (onMain.status !== 0) throw new Error(`docs-keeper: watermark ${result.watermark_to.slice(0, 12)} is not on origin/main (or main cannot be read)`);
}

/**
 * Apply job (trusted checkout): push an agent's branch. The branch is recomputed here from the
 * agent's validated result, never taken from the agent's workspace.
 */
async function cmdPush(a) {
  const w = parseWake(a);
  const agent = a.agent ?? w.agent;
  const resultPath = String(a.result ?? 'result.json');
  const result = acceptResult(agent, readJson(resultPath), 'push for');
  const plan = pushPlan(agent, result, w.subject);
  if (!plan) { summary(`${agent}: no branch to push`); return; }
  // Commits made on a PR's head only go out if that head is still the one the agent started from.
  const gh = client();
  const stale = await staleReason(gh, w.subject);
  if (stale) { summary(`${agent}: not pushing: ${stale}`); return; }
  const sha = await pushBundle({ bundle: String(a.bundle ?? 'branch.bundle'), plan, agent, result, subject: w.subject, gh });
  if (sha === null) return;   // refused and said so in the summary: no pushed.json, so apply records no push
  writeFileSync(join(dirname(resultPath) || '.', 'pushed.json'), JSON.stringify({ remote: plan.remote, sha }, null, 2));
  summary(`${agent}: pushed ${plan.remote} at ${sha.slice(0, 12)}`);
}

/**
 * The push core, shared by `push` and `republish`: verify the bundle, fetch its branch under refs/factory-incoming,
 * check a docs batch, push to origin and return the pushed sha, or null when a docs push is refused. Review fixes add
 * to an existing branch, so they must fast-forward; a fresh branch may be replaced.
 *
 * A docs batch is refused before anything is fetched when a docs pull request is open or cannot be read. This is the
 * check before the push; the apply job reads again after it and closes any duplicate (see cmdApply). The window
 * between this read and the push is still open: a concurrent batch can replace the branch in those seconds.
 */
export async function pushBundle({ bundle, plan, agent, result, subject, gh }) {
  if (agent === 'docs-keeper') {
    const why = await docsPushRefusal(gh);
    if (why) { summary(`${agent}: not pushing: ${why}`); return null; }
  }
  git(['bundle', 'verify', bundle]);
  git(['fetch', '--no-tags', bundle, `refs/heads/${plan.local}:refs/factory-incoming/${plan.remote}`]);
  // The trusted check: the branch is recomputed from the bundle here, so a bundle from an older or hand-made job is refused too.
  refuseRunMetadata(`refs/factory-incoming/${plan.remote}`, 'push refused');
  if (agent === 'docs-keeper') checkDocsBatch(`refs/factory-incoming/${plan.remote}`, result);
  const fastForwardOnly = plan.local === plan.remote && pushMode(agent, subject) === 'ff';
  git(['push', ...(fastForwardOnly ? [] : ['--force-with-lease']), 'origin', `refs/factory-incoming/${plan.remote}:refs/heads/${plan.remote}`]);
  return git(['rev-parse', `refs/factory-incoming/${plan.remote}`]);
}

/**
 * failure.json for a failed push or apply step: the step, its exit code and a sanitized class, beside the
 * result. The first failure is kept: it is the one that stopped the rest of the run.
 */
function recordFailure(a, step, e) {
  try {
    const dir = a.result ? (dirname(String(a.result)) || '.') : String(a.out ?? 'out');
    const f = join(dir, 'failure.json');
    if (existsSync(f)) return;
    mkdirSync(dir, { recursive: true });
    writeFileSync(f, JSON.stringify(failureRecord(step, e), null, 2));
  } catch (werr) { console.error(`failure not recorded: ${werr.message}`); }
}

/** Runs a push or apply step; a failure is recorded in out/failure.json, then rethrown so the step fails. */
const recordingFailures = (step, fn) => async (a) => {
  try { return await fn(a); }
  catch (e) { recordFailure(a, step, e); throw e; }
};

async function cmdDispatch(a) {
  const payload = typeof a.payload === 'string' ? JSON.parse(a.payload) : {};
  if (a.file) payload.notes = readFileSync(String(a.file), 'utf8').slice(0, 60000);
  if (a.build) payload.build = String(a.build);
  const gh = client();
  if (!Number.isInteger(payload.hop)) {
    // A CI failure on an agent's push continues that chain's hop count; a human's push starts at 0.
    const actor = a.actor ? { login: String(a.actor), type: String(a.actor).endsWith('[bot]') ? 'Bot' : 'User' } : null;
    if (a.thread && actor && classifySender(actor) !== 'human') {
      const texts = await threadTexts(gh, Number(a.thread));
      payload.hop = latestHop(texts);
      if (!Number.isInteger(payload.round)) payload.round = latestRound(texts);
    }
    else payload.hop = Number(process.env.SKID_FACTORY_HOP ?? 0);
  }
  await execute(gh, [{ op: 'dispatch', type: a.type, payload }]);
  summary(`Dispatched ${a.type} (hop ${payload.hop})`);
}

/**
 * The previous head's Factory CI result, read through the Actions API (`actions: read` on the scope job). Any failure,
 * or no repository name, reads as not passed, so the checks run in full (#208 review).
 */
function previousHeadCiPassed(sha) {
  const repo = process.env.GITHUB_REPOSITORY;
  if (!repo) return false;
  const r = spawnSync('gh', ['api', `repos/${repo}/actions/workflows/factory-ci.yml/runs?event=pull_request&head_sha=${encodeURIComponent(sha)}&per_page=10`], { cwd: ROOT, encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
  if (r.status !== 0) return false;
  try { return previousCiPassed(JSON.parse(r.stdout), sha); } catch { return false; }
}

/**
 * `scope --base A --head B [--previous P]`: does the change reach the game (runtime=true) or only docs, the factory and
 * story text (runtime=false)? CI skips the Windows build and Unreal tests when it doesn't. Anything it can't work out
 * counts as runtime. Content/Data/Story is runtime here: Unreal tests may read it.
 * `--previous` is the head before a push to a pull request (#179). When the new commits are all the factory's and
 * change no checked file, and the previous head's own Factory CI concluded success, both runtime and harness are false:
 * the heavy jobs are skipped (lib/scope.mjs). Any other previous-head result runs the checks in full.
 */
function cmdScope(a) {
  const real = (v) => v !== undefined && v !== true && v !== '' && !/^0+$/.test(String(v));
  const r = a.base && a.head && real(a.base) ? spawnSync('git', ['diff', '--name-only', String(a.base), String(a.head)], { cwd: ROOT, encoding: 'utf8' }) : null;
  const files = r && r.status === 0 ? r.stdout.split('\n').map((l) => l.trim()).filter(Boolean) : [];
  let commitFiles = null;
  let commitAuthors = null;
  let previousCi = false;
  if (real(a.previous) && real(a.head)) {
    const range = `${String(a.previous)}..${String(a.head)}`;
    const d = spawnSync('git', ['diff', '--name-only', String(a.previous), String(a.head)], { cwd: ROOT, encoding: 'utf8' });
    const l = spawnSync('git', ['log', '--format=%an%x09%ae', range], { cwd: ROOT, encoding: 'utf8' });
    if (d.status === 0) commitFiles = d.stdout.split('\n').map((x) => x.trim()).filter(Boolean);
    if (l.status === 0) commitAuthors = parseAuthors(l.stdout);
    // One API call, and only when the new commits could skip: any other case runs the checks without asking.
    if (onlyFactoryNoCodeCommits({ commitFiles, commitAuthors })) previousCi = previousHeadCiPassed(String(a.previous));
  }
  const d = scopeDecision({ prFiles: files, commitFiles, commitAuthors, previousCi });
  setOutput('runtime', String(d.runtime));
  setOutput('harness', String(d.harness));
  console.log(`scope: ${files.length} changed file(s); runtime=${d.runtime}; harness=${d.harness} (${d.reason})`);
}

/**
 * `reconcile --mode scan|write`: find stuck factory work and plan the repairs. No model call.
 * scan: reads GitHub with the read-only token, plans, and writes findings.json, repairs.json and tracking.json
 *       to the directory (default out/reconcile) plus the job summary. It writes nothing to GitHub.
 * write: with the App token, executes the planned repairs and the summary edit. It reads only that directory.
 * The summary comment is edited only when its signature changes; a repair that throws is reported and fails the job.
 */
async function cmdReconcile(a) {
  const dir = resolve(String(a.dir ?? join(ROOT, 'out', 'reconcile')));
  mkdirSync(dir, { recursive: true });
  if (a.mode === 'scan') return reconcileScan(dir);
  if (a.mode === 'write') return reconcileWrite(dir);
  throw new Error('reconcile needs --mode scan or --mode write');
}

async function reconcileScan(dir) {
  const now = Date.now();
  const snapshot = await readSnapshot(client(), { env: process.env, root: ROOT, now });
  const plan = reconcile(snapshot, now);
  const prev = snapshot.tracking?.body ?? null;
  // The watermark is only kept in the tracking comment, so without one nothing is stored. It moves to the scan's
  // start (held back to the oldest run still open) at most once a day; a quiet repo does not edit the comment.
  const trackingIssue = snapshot.trackingIssue;
  const stored = snapshot.runWindow?.watermark ?? null;
  const next = nextWatermark({ scanStart: now, runs: snapshot.runs });
  const due = Boolean(trackingIssue) && watermarkDue({ stored, next, now });
  const watermark = trackingIssue ? (due ? next : stored) : null;
  const { sig, body, dispatches } = renderTracking({ findings: plan.findings, repairs: plan.repairs, prev, now, watermark });
  const changed = trackingSignature(prev) !== sig || due;
  writeFileSync(join(dir, 'findings.json'), JSON.stringify(plan.findings, null, 2));
  writeFileSync(join(dir, 'repairs.json'), JSON.stringify(plan.repairs, null, 2));
  writeFileSync(join(dir, 'tracking.json'), JSON.stringify({ issue: trackingIssue, id: snapshot.tracking?.id ?? null, changed, body, sig, watermark }, null, 2));
  summary(`${body}\n\n${scanNote({ trackingIssue, changed, window: snapshot.runWindow, dispatches })}`);
  console.log(`reconcile: ${plan.findings.length} finding(s), ${plan.repairs.length} repair(s), summary ${changed ? 'changed' : 'unchanged'}`);
}

async function reconcileWrite(dir) {
  const repairs = JSON.parse(readFileSync(join(dir, 'repairs.json'), 'utf8'));
  const tracking = JSON.parse(readFileSync(join(dir, 'tracking.json'), 'utf8'));
  const gh = client();
  const failed = [];
  for (const r of repairs) {
    try {
      await execute(gh, [r.effect]);
    } catch (e) {
      // The attempt stays recorded in the summary, so the guard counts it: a failed write is not retried at once.
      failed.push(`${r.key}: ${e.message}`);
      console.error(`reconcile repair ${r.key} failed: ${e.message}`);
    }
  }
  if (tracking.changed && tracking.issue) {
    const body = `${tracking.body}\n${marker(0, 'reconcile', 0)}`;
    const effect = tracking.id ? { op: 'updateComment', id: tracking.id, body } : { op: 'comment', issue: tracking.issue, body };
    await execute(gh, [effect]);
  }
  summary(`Reconcile wrote ${repairs.length - failed.length}/${repairs.length} repair(s)${failed.length ? `; failed: ${failed.join('; ')}` : ''}.`);
  if (failed.length) throw new Error(`${failed.length} reconcile repair(s) failed`);
}

/**
 * `dependency-probe --pr N`: the read-only check the unreal job runs before it compiles. It reads the PR's
 * dependency (labels and bot comments), its changed files, lore-manifest.json and the CI Lore workspace
 * (SKID_LORE_WORKSPACE). It writes no labels, comments or statuses; the dispatch job records a clear.
 * Outputs: `waiting` (skip the integrated checks), `cleared` (the wait clears now), `reason`, `waiting_for`.
 * SKID_LORE_REVISIONS (comma-separated) lists the revisions the workspace reports present. Without it the
 * revision check fails closed: a Lore wait then clears only by a person removing the label (open question 5, #63).
 */
async function cmdDependencyProbe(a) {
  const number = Number(a.pr ?? process.env.PR_NUMBER);
  const out = (waiting, cleared, reason, waitingFor = '') => {
    const clean = (s) => String(s ?? '').replace(/[\r\n]+/g, ' ').slice(0, 300);
    setOutput('waiting', String(waiting));
    setOutput('cleared', String(cleared));
    setOutput('reason', clean(reason));
    setOutput('waiting_for', clean(waitingFor));
    console.log(`dependency: ${cleared ? 'cleared' : waiting ? 'waiting' : 'none'}${reason ? `: ${reason}` : ''}`);
  };
  if (!Number.isInteger(number)) return out(false, false, 'no pull request');
  const gh = client();
  const { dependency: dep, changedShas } = await prDependencyContext(gh, number);
  if (!dep.set) return out(false, false, 'no dependency is set');
  const changedPaths = changedShas.map((f) => f.path);
  const stale = staleNote(dep, changedPaths);
  if (stale) return out(false, true, stale);
  if (dep.generic) return out(true, false, 'a label with no dependency record; a person removes it to clear', dep.waitingFor);
  const manifestPath = join(ROOT, 'lore-manifest.json');
  const manifest = existsSync(manifestPath) ? JSON.parse(readFileSync(manifestPath, 'utf8')) : null;
  const workspace = process.env.SKID_LORE_WORKSPACE ? String(process.env.SKID_LORE_WORKSPACE) : '';
  const present = new Set(String(process.env.SKID_LORE_REVISIONS ?? '').split(',').map((s) => s.trim()).filter(Boolean));
  const probe = probeLore({
    manifest,
    changedPaths,
    readFile: (p) => (workspace && existsSync(join(workspace, p)) ? readFileSync(join(workspace, p)) : null),
    sha256: (bytes) => createHash('sha256').update(bytes).digest('hex'),
    revisionPresent: (r) => present.has(r),
  });
  return out(!probe.clear, probe.clear, probe.reason, dep.waitingFor);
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

/** `capture-check --file out/verify/capture.json`: the capture script's input contract. Exit 1 with the problems. */
function cmdCaptureCheck(a) {
  const file = String(a.file ?? join('out', 'verify', 'capture.json'));
  const errs = validateCapture(readJson(file));
  if (errs.length) { for (const e of errs) console.error(e); process.exit(1); }
  console.log(`${file} is a valid capture request`);
}

/** `capture-manifest-check --request out/verify/capture.json --dir out/verify`: the manifest against its request. Exit 1 with the problems. */
function cmdCaptureManifestCheck(a) {
  const request = String(a.request ?? join('out', 'verify', 'capture.json'));
  const dir = String(a.dir ?? join('out', 'verify'));
  const errs = checkCaptureManifest(readJson(join(dir, 'manifest.json')), readJson(request), dir);
  if (errs.length) { for (const e of errs) console.error(e); process.exit(1); }
  console.log(`${join(dir, 'manifest.json')} matches ${request}`);
}

/** `capture-compare --a <dir> --b <dir>`: two runs of one request. Sim state must match exactly and every shot must be inside the tolerance. */
function cmdCaptureCompare(a) {
  if (!a.a || !a.b) { console.error('usage: capture-compare --a <dir> --b <dir>'); process.exit(64); }
  const r = compareRuns(String(a.a), String(a.b));
  for (const p of r.pixels) console.log(`${p.name}: ${p.match ? 'match' : 'DIFFERS'} meanDiff=${p.meanDiff} fracOver=${p.fracOver}${p.reason ? ` (${p.reason})` : ''}`);
  if (!r.sim.same) console.error(`sim state differs: ${r.sim.differing.join(', ') || '(no shots)'}`);
  const bad = r.pixels.filter((p) => !p.match).length;
  if (!r.sim.same || bad) process.exit(1);
  console.log(`${r.pixels.length} shots match; sim state identical`);
}

/** `capture-calibrate --dirs a,b[,c...]`: a measurement across runs on one machine. It does not set TOLERANCE. */
function cmdCaptureCalibrate(a) {
  const dirs = String(a.dirs ?? '').split(',').map((d) => d.trim()).filter(Boolean);
  if (dirs.length < 2) { console.error('usage: capture-calibrate --dirs <dir1,dir2[,dir3...]>'); process.exit(64); }
  const c = calibrate(dirs);
  console.log(JSON.stringify({ runs: c.runs, maxMean: c.maxMean, maxFrac: c.maxFrac, worstMean: c.worstMean, worstFrac: c.worstFrac, margin: c.margin, withMargin: c.withMargin, simMismatch: c.simMismatch, incomparable: c.incomparable, calibrated: c.calibrated }, null, 2));
  if (c.simMismatch || c.incomparable) process.exit(1);
}

/** A refusal a human can read: the outcome it lands on, then why. Nothing was written to GitHub. */
class Refused extends Error {
  constructor(outcome, reason) { super(`republish refused: ${outcome}: ${reason}`); this.outcome = outcome; }
}

const readIfExists = (f) => (existsSync(f) ? readJson(f) : null);

/** The sha a bundle carries for `refs/heads/<local>`, or null. */
function bundleHead(bundle, local) {
  const line = git(['bundle', 'list-heads', bundle]).split('\n').find((l) => l.endsWith(` refs/heads/${local}`));
  return line ? line.split(' ')[0] : null;
}

/** The live sha of the remote branch (ls-remote, not local refs), or null when it does not exist. */
function liveTip(branch) {
  const out = git(['ls-remote', 'origin', `refs/heads/${branch}`]);
  return out ? out.split(/\s+/)[0] : null;
}

/** The issue a subject belongs to: the issue itself, or the one a PR links to. */
async function subjectIssue(gh, subject) {
  if (subject?.type === 'issue') return subject.number;
  if (subject?.type !== 'pr') return null;
  const pr = await gh.req('GET', `/repos/{repo}/pulls/${subject.number}`);
  return linkedIssueNumber(pr.body, pr.head?.ref);
}

/**
 * A --resume skips what already landed: an open pull request for the head (the one GitHub would refuse to open again)
 * and a comment already carrying its republish-effect tag. Marks each such effect `landed` and keeps its result.
 */
async function markLanded(gh, effects, runId, repo) {
  const comments = new Map();
  const commentsOf = async (n) => {
    if (!comments.has(n)) comments.set(n, await gh.paged(`/repos/{repo}/issues/${n}/comments`));
    return comments.get(n);
  };
  for (const [i, e] of effects.entries()) {
    if (e.op === 'createPr') {
      const owner = String(repo ?? gh.repo).split('/')[0];
      // The docs head reads through openDocsPrs, the one docs lookup (#150); other heads keep their own query.
      const [open] = e.head === DOCS_BRANCH
        ? await openDocsPrs(gh)
        : await gh.req('GET', `/repos/{repo}/pulls?state=open&head=${encodeURIComponent(`${owner}:${e.head}`)}&base=${encodeURIComponent(e.base)}`);
      if (open) { e.result = open; e.landed = 'an open pull request for the head already exists'; }
    } else if (e.op === 'comment') {
      const tag = republishEffectTag(runId, i);
      if ((await commentsOf(e.issue)).some((c) => String(c.body ?? '').includes(tag))) e.landed = 'the comment is already posted';
    }
  }
  for (const e of effects) if (e.landed) console.log(`--resume: skipped ${e.op} (${e.landed})`);
}

/** The final start-comment write, retried: the claim stays behind if it never lands. */
async function writeFinalMarker(gh, id, body, { attempts = 3, pauseMs = 500 } = {}) {
  for (let i = 1; i <= attempts; i++) {
    try { await execute(gh, [{ op: 'updateComment', id, body }]); return true; }
    catch (e) {
      console.error(`start comment not updated (attempt ${i} of ${attempts}): ${e.message}`);
      if (i < attempts) await new Promise((r) => setTimeout(r, pauseMs * i));
    }
  }
  return false;
}

/**
 * `republish --run N`: a person re-runs the publish of a run whose push or apply failed, from the bundle, result
 * and pins its artifact kept. Every check runs before anything reaches GitHub, and a refusal names the outcome it
 * lands on. Never adds spec:approved, never merges. `--dry-run` reads and prints the plan only.
 */
async function cmdRepublish(a) {
  const runId = String(a.run ?? '');
  if (!/^\d+$/.test(runId)) throw new Refused('validation_failed', '--run must be the numeric id of the run');
  if (String(process.env.GITHUB_ACTOR ?? '').endsWith('[bot]')) throw new Refused('permission_denied', 'republish is for a person, not a bot');
  const outDir = String(a.out ?? 'out');
  const wake = readIfExists(join(outDir, 'wake.json'));
  if (!wake?.agent) throw new Refused('validation_failed', `no wake.json in ${outDir}`);
  const agent = wake.agent;
  if (a.agent !== undefined && String(a.agent) !== agent) throw new Refused('validation_failed', `--agent ${a.agent} is not this run's agent (${agent})`);
  if (!ROSTER[agent]) throw new Refused('validation_failed', `unknown agent ${agent}`);
  // The preserved artifact carries the finalized run.json: the publish outcome of this apply run.
  const refusal = runRefusal(readIfExists(join(outDir, 'run.json')), runId);
  if (refusal) throw new Refused(refusal.outcome, refusal.reason);

  const resultPath = join(outDir, 'result.json');
  const bundle = resolve(outDir, 'branch.bundle');
  if (!existsSync(resultPath) || !existsSync(bundle)) throw new Refused('validation_failed', 'the run kept no result.json or branch.bundle');
  let result;
  try { result = acceptResult(agent, readJson(resultPath), 'republish'); }
  catch (e) { throw new Refused('validation_failed', sanitize(e.message)); }
  try { git(['bundle', 'verify', bundle]); }
  catch (e) { throw new Refused('validation_failed', `the bundle does not verify: ${sanitize(e.message)}`); }
  const plan = pushPlan(agent, result, wake.subject);
  if (!plan) throw new Refused('validation_failed', 'this run has no branch to publish');
  const head = bundleHead(bundle, plan.local);
  if (!head) throw new Refused('validation_failed', `the bundle has no branch ${plan.local}`);
  const base = readIfExists(join(outDir, 'base.json'));
  if (!base) throw new Refused('validation_failed', 'the run kept no base.json');
  const pins = readIfExists(join(outDir, 'pins.json')) ?? {};

  const gh = client();
  // A second republish of the same run would publish again: the start comment says whether one already went out, and
  // whether another republish is still working on it (a claim). A dry run reports the claim state and refuses nothing.
  const resume = Boolean(a.resume);
  const dryRun = Boolean(a['dry-run']);
  let startBody = null;
  let claim = null;
  let markerState = 'none';
  if (wake.start) {
    const start = await gh.req('GET', `/repos/{repo}/issues/comments/${wake.start}`);
    startBody = String(start.body ?? '');
    if (alreadyRepublished(startBody, runId)) throw new Refused('completed', `run ${runId} was already republished`);
    markerState = republishState(startBody, runId, new Date());
    claim = parseRepublishing(startBody, runId);
  }
  if (!dryRun && markerState === 'in_progress') {
    throw new Refused('blocked', `run ${runId} is being republished by ${claim.by ?? 'someone'} (job ${claim.job ?? 'unknown'}, started ${claim.at}); `
      + `try again after ${new Date(Date.parse(claim.at) + REPUBLISH_STALE_MS).toISOString()}. Nothing was written.`);
  }
  if (!dryRun && markerState === 'stale' && !resume) {
    throw new Refused('blocked', `an earlier republish of run ${runId} did not finish, so some of its effects may have landed. `
      + 'Re-run with `republish_resume=true` (or --resume) to apply only what is missing. Nothing was written.');
  }
  if (resume && markerState !== 'stale') {
    console.log(`--resume ignored: run ${runId} has ${markerState === 'none' ? 'no republish claim' : `a republish claim that is not stale (${markerState})`}; only a stale claim is resumed.`);
  }
  // The bundle's own head counts as current: a push that landed before the failure is not stale.
  const stale = await staleReason(gh, wake.subject, head);
  if (stale) throw new Refused('stale', stale);
  if (wake.subject?.type === 'issue') {
    const issue = await gh.req('GET', `/repos/{repo}/issues/${wake.subject.number}`);
    if (issue.state !== 'open') throw new Refused('stale', `issue #${wake.subject.number} is ${issue.state}`);
  }
  const live = liveTip(plan.remote);
  if (live !== head && live !== (base.tip || null)) throw new Refused('stale', `${plan.remote} moved since the run started (now ${String(live).slice(0, 12)}, run started at ${String(base.tip).slice(0, 12)})`);

  const hasPins = Boolean(pins.brief || pins.plan || pins.amendments?.length);
  if (hasPins) {
    const issueNumber = await subjectIssue(gh, wake.subject);
    if (!issueNumber) throw new Refused('blocked', 'the pinned spec has no linked issue to check');
    const ctx = await issueContext(gh, issueNumber);
    if (!ctx.labels.includes(LABELS.specApproved)) throw new Refused('blocked', `issue #${issueNumber} no longer carries ${LABELS.specApproved}`);
    const contract = resolveContract(ctx, { pin: { brief: pins.brief ?? null, plan: pins.plan ?? null, amendments: pins.amendments ?? [] }, requireBrief: Boolean(pins.brief) });
    if (!contract.ok) throw new Refused('blocked', contract.reason);
  }

  const threads = await snapshotThreads(gh, wake.subject, agent);
  const runUrl = process.env.GITHUB_RUN_ID ? `${process.env.GITHUB_SERVER_URL ?? 'https://github.com'}/${process.env.GITHUB_REPOSITORY}/actions/runs/${process.env.GITHUB_RUN_ID}` : null;
  const openDocsPr = agent === 'docs-keeper' ? await openDocsPrNumber(gh) : undefined;
  const effects = planEffects(agent, result, { hop: wake.hop, round: wake.round ?? 0, subject: wake.subject, data: wake.data, runUrl, defaultBranch: 'main', pushed: true, threads, openDocsPr });
  // Each comment this republish posts carries a tag naming the run and the effect, so a --resume can see it landed.
  effects.forEach((e, i) => { if (e.op === 'comment') e.body = `${e.body}\n\n${republishEffectTag(runId, i)}`; });
  if (resume && markerState === 'stale') {
    const refused = resumeRefusal(effects);
    if (refused) throw new Refused(refused.outcome, refused.reason);
    await markLanded(gh, effects, runId, process.env.GITHUB_REPOSITORY);
  }
  let toRun = effects.filter((e) => !e.landed);
  if (live !== head) {
    // A push is about to happen: refuse before it if it would change workflow files this App may not be allowed to write.
    // Fetched locally only; the push itself is still pushBundle's.
    const incoming = `refs/factory-incoming/${plan.remote}`;
    let changed;
    try {
      git(['fetch', '--no-tags', bundle, `+refs/heads/${plan.local}:${incoming}`]);   // a scratch ref: always the bundle's head
      changed = git(['diff', '--name-only', `refs/remotes/origin/main...${incoming}`]).split('\n').filter(Boolean);
    } catch (e) { throw new Refused('validation_failed', `cannot compare the branch with origin/main: ${sanitize(e.message)}`); }
    const wf = workflowRefusal(changed, { allowed: workflowsAllowed(process.env) });
    if (wf) throw new Refused(wf.outcome, wf.reason);
  }
  if (dryRun) {
    console.log(JSON.stringify({ dry_run: true, agent, branch: plan.remote, head, live, marker_state: markerState, effects: toRun }, null, 2));
    return;
  }

  // The claim goes in before anything is pushed or posted. If it cannot be written, nothing has landed and the run stops.
  if (wake.start) {
    const by = /^[A-Za-z0-9-]+$/.test(process.env.GITHUB_ACTOR ?? '') ? process.env.GITHUB_ACTOR : 'unknown';
    const job = /^\d+$/.test(process.env.GITHUB_RUN_ID ?? '') ? process.env.GITHUB_RUN_ID : 'local';
    const body = claimedBody(startBody, runId, { by, at: new Date().toISOString(), job });
    try { await execute(gh, [{ op: 'updateComment', id: wake.start, body }]); }
    catch (e) { throw new Refused('publication_failed', `the republish claim could not be written, so nothing was published: ${sanitize(e.message)}`); }
  }

  if (live !== head) {
    let sha;
    try { sha = await pushBundle({ bundle, plan, agent, result, subject: wake.subject, gh }); }
    catch (e) {
      try {
        mkdirSync(join(outDir, 'republish'), { recursive: true });
        writeFileSync(join(outDir, 'republish', 'failure.json'), JSON.stringify(failureRecord('republish', e), null, 2));
      } catch (werr) { console.error(`failure not recorded: ${werr.message}`); }
      throw new Refused(permissionDenied(e.message) ? 'permission_denied' : 'publication_failed', sanitize(e.message));
    }
    if (sha === null) throw new Refused('publication_failed', `the ${DOCS_BRANCH} branch was not pushed: a docs pull request is open or could not be read; nothing was published`);
  }
  if (agent === 'docs-keeper') {
    // The read before the push is not the last word: a docs pull request opened since then is adopted, not duplicated.
    const n = await openDocsPrNumber(gh);
    if (n === undefined) throw new Refused('publication_failed', `the open ${DOCS_BRANCH} pull request could not be read after the push; no pull request was opened`);
    const i = n === null ? -1 : toRun.findIndex((e) => e.op === 'createPr' && e.head === DOCS_BRANCH);
    if (i >= 0) toRun = toRun.map((e, j) => (j === i ? { op: 'note', message: `docs-keeper: pull request #${n} from ${DOCS_BRANCH} is open; no new docs pull request` } : e));
  }

  await execute(gh, toRun, {});
  if (docsOpened(toRun)) await closeDocsDuplicates(gh);
  const pr = effects.find((e) => e.op === 'createPr')?.result?.number ?? null;
  const login = process.env.GITHUB_ACTOR ?? '';
  const actor = /^[A-Za-z0-9-]+$/.test(login) ? '`' + login + '`' : 'a person';
  if (wake.start) {
    const note = finishedBody(agent, `republished by ${actor} as run ${runId}${pr ? ` (PR #${pr})` : ''}`, runUrl);
    const finished = `${note}\n\n${marker(wake.hop, agent, wake.round ?? 0)}\n${republishedMarker(runId)}`;
    if (!await writeFinalMarker(gh, wake.start, finished)) console.error(`the claim stays on the start comment: a later republish of run ${runId} sees it as stale`);
  }
  // The republish's own record. The original run.json (publication_failed) is left as it was.
  const telemetry = republishedTelemetry({
    agent, hop: wake.hop, event: wake.event, subject: wake.subject, head, runId,
    runAttempt: process.env.GITHUB_RUN_ATTEMPT, runIdNow: process.env.GITHUB_RUN_ID,
  });
  try {
    mkdirSync(join(outDir, 'republish'), { recursive: true });
    writeFileSync(join(outDir, 'republish', 'run.json'), JSON.stringify(telemetry, null, 2));
  } catch (e) { console.error(`republish record not written: ${e.message}`); }
  try { await recordRun(gh, wake.subject, telemetry, { events: [] }); }
  catch (e) { console.error(`scorecard not updated: ${e.message}`); }
  summary(`### Republished run ${runId}\n\n- agent: ${agent}\n- branch: ${plan.remote}\n- PR: ${pr ? `#${pr}` : 'none'}\n`);
}

// `doctor --issue N` (#203): a read-only report on one issue's factory state. It writes nothing and always exits 0:
// every read that fails is listed under `unreadable` and the rest of the report still prints.
async function cmdDoctor(a) {
  process.stdout.write(await runDoctor({ issue: a.issue, gh: () => client(), env: process.env }));
}

/**
 * `infra`: classify a preflight output file into out/infra.json (the class, check, runner, slot, attempt and the
 * retry decision). Exit 0 when healthy (no infra.json is written), 2 when a check failed, so the workflow can stop.
 * `--cleaned-from FILE` is the first preflight's output, given when the re-check passed after a guarded clean: the
 * healthy runner is then stamped `recovery: cleaned` (only for a workspace_corrupt first failure), and no retry runs.
 * `--log FILE` classifies a failed job's log instead of a preflight: exit 2 when the log carries an infrastructure
 * signature (a locked DLL, a broken checkout), so CI does not send build.failed for it (#93). It writes nothing
 * for a log that matches no signature, and never stamps a runner.
 * `--manifest FILE` checks the lore-manifest.json the run will sync (#198): exit 2 and out/infra.json as
 * `manifest_invalid` (no retry, a human fixes the file) when the file is missing or has the legacy shape; exit 0 and
 * "infra: manifest ok" otherwise. The problem is printed for the run log, and the comment names only the class.
 * Usage: cli.mjs infra --text out/preflight.txt [--cleaned-from out/preflight-first.txt] [--runner NAME] [--host NAME] [--slot ID] [--attempt 1] [--out out]
 *        cli.mjs infra --log logs/ci-build-win64.log [--out out]
 *        cli.mjs infra --manifest lore-manifest.json [--runner NAME] [--slot ID] [--attempt 1] [--out out]
 */
async function cmdInfra(a) {
  // The host is the machine the slot runs on: SKID_RUNNER_HOST when the runner sets it, else the machine name. A
  // slot-level retry excludes {host, slot}, so the host must be recorded with the slot (infra.mjs retryDecision).
  const host = a.host ? String(a.host) : (process.env.SKID_RUNNER_HOST || hostname() || null);
  const ctx = { runner: a.runner ? String(a.runner) : (process.env.RUNNER_NAME ?? null), host, slot: runnerSlot(a.slot, process.env), infraAttempt: Number(a.attempt ?? 1) || 1 };
  if (a.manifest !== undefined) {
    // A missing file reads as a problem, so the run stops at the Resolve manifest step rather than at the sync.
    const file = typeof a.manifest === 'string' ? a.manifest : '';
    const problem = manifestProblem(file && existsSync(file) ? readFileSync(file, 'utf8') : null);
    if (!problem) { console.log('infra: manifest ok'); return; }
    const outDir = String(a.out ?? 'out');
    mkdirSync(outDir, { recursive: true });
    const cls = describeClass('manifest_invalid', { ...ctx, check: 'manifest' });
    writeFileSync(join(outDir, 'infra.json'), JSON.stringify(cls, null, 2));
    console.log(`infra: ${problem}`);
    console.log(`infra: manifest_invalid (check manifest), recovery ${cls.recovery}`);
    process.exitCode = 2;
    return;
  }
  const logMode = a.log !== undefined;
  const textFile = String(logMode ? a.log : (a.text ?? ''));
  const text = textFile && existsSync(textFile) ? readFileSync(textFile, 'utf8') : '';
  const outDir = String(a.out ?? 'out');
  // The slot is resolved once, here, so the failure path and the healthy stamp read the same value (#93).
  if (logMode) {
    const hit = classifyText(text, ctx);
    if (!hit) { console.log('infra: no infrastructure signature in the log'); return; }
    mkdirSync(outDir, { recursive: true });
    writeFileSync(join(outDir, 'infra.json'), JSON.stringify(hit, null, 2));
    console.log(`infra: log matches ${hit.class} (${hit.check ?? 'no check'})`);
    process.exitCode = 2;
    return;
  }
  const cls = classifyPreflight(text, ctx);
  mkdirSync(outDir, { recursive: true });
  if (!cls) {
    // Healthy: record which runner passed, so finalize stamps this run with it (runner, slot, attempt). A pass after
    // the guarded clean is a recovery that worked: the same runner ran the job, so nothing is retried (#93).
    const slot = ctx.slot;
    let recovery = null;
    if (a['cleaned-from'] && existsSync(String(a['cleaned-from']))) {
      const first = classifyPreflight(readFileSync(String(a['cleaned-from']), 'utf8'), ctx);
      if (first?.class === 'workspace_corrupt') recovery = 'cleaned';
    }
    writeFileSync(join(outDir, 'runner.json'), JSON.stringify({ runner: ctx.runner, host: ctx.host, slot, infra_attempt: ctx.infraAttempt, ok: true, recovery }, null, 2));
    if (recovery) console.log('infra: preflight healthy after the clean (recovery: cleaned)');
    console.log('infra: preflight healthy');
    return;
  }
  writeFileSync(join(outDir, 'infra.json'), JSON.stringify(cls, null, 2));
  console.log(`infra: ${cls.class} (${cls.check ?? 'no check'}), recovery ${cls.recovery}`);
  process.exitCode = 2;
}

/**
 * escape candidates --paths <a,b> [...] [--since <ref>] [--limit 5]: read-only attribution for a defect. No model, no writes.
 * `--since <ref>` is the tip that `git log` walks back from (default origin/main); it is not a lower bound on time.
 * `--limit` is clamped to 1..5.
 */
async function cmdEscape(a) {
  const [sub] = a._.slice(1);
  if (sub !== 'candidates' || a.paths === undefined && a._.length < 3) throw new Error('usage: escape candidates --paths <p,...> [--since <ref>] [--limit 5]');
  const paths = [...(typeof a.paths === 'string' ? a.paths.split(',') : []), ...a._.slice(2)].map((p) => p.trim()).filter(Boolean);
  const requested = Math.trunc(Number(a.limit ?? 5));
  const limit = Number.isFinite(requested) ? Math.min(Math.max(requested, 1), 5) : 5;
  const issuePr = a.issue_pr === undefined || a.issue_pr === true ? null : Number(a.issue_pr);
  const result = candidates({
    repoDir: resolve(a.repo ?? '.'),
    ref: typeof a.since === 'string' ? a.since : 'origin/main',
    paths,
    issuePr,
    defectIsSource: paths.some((p) => p.startsWith('Source/')),
    limit,
  });
  process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
}

/**
 * Write the agent-started marker (#197) just before `run`: out/agent-started.json. The finalizer reads it. A run with no
 * marker never reached the model, so it is never agent_failed. The workflow writes the marker, never the agent.
 */
async function cmdMarkStarted(a) {
  const w = a.wake ? parseWake(a) : {};
  const outDir = String(a.out ?? 'out');
  mkdirSync(outDir, { recursive: true });
  const record = {
    agent: w.agent ?? a.agent ?? null,
    hop: Number.isInteger(w.hop) ? w.hop : null,
    round: Number.isInteger(w.round) ? w.round : 0,
    started_at: new Date().toISOString(),
  };
  writeFileSync(join(outDir, 'agent-started.json'), `${JSON.stringify(record, null, 2)}\n`);
  console.log(`mark-started: ${join(outDir, 'agent-started.json')}`);
}

/**
 * `resume-check` (#199): before a Windows-lane agent runs on a factory branch, merge the default branch into it when
 * its lore-manifest.json is the legacy shape, and push that as a fast-forward. A branch with a current manifest is
 * left alone. A merge conflict pushes nothing: out/infra.json records manifest_invalid with the conflicting paths
 * (assets, manifest and text), and the run stops with exit 2.
 * Usage: cli.mjs resume-check --branch factory/issue-199 --default main [--out out] [--runner NAME] [--slot ID] [--attempt 1]
 * The token is GH_TOKEN (the factory App token in the resume-check job); it is never printed.
 */
async function cmdResumeCheck(a) {
  const branch = typeof a.branch === 'string' ? a.branch : '';
  const defaultBranch = typeof a.default === 'string' ? a.default : '';
  if (!branch.startsWith('factory/') || !defaultBranch) {
    console.error('resume-check: needs --branch factory/<name> and --default <branch>');
    process.exitCode = 1;
    return;
  }
  const res = resumeCheck({
    branch,
    defaultBranch,
    out: String(a.out ?? 'out'),
    runner: a.runner ? String(a.runner) : (process.env.RUNNER_NAME ?? null),
    slot: runnerSlot(a.slot, process.env),
    attempt: Number(a.attempt ?? 1) || 1,
    token: process.env.GH_TOKEN || null,
  });
  console.log(`resume-check: ${res.status}: ${res.reason}`);
  if (res.status === 'conflict') process.exitCode = 2;
}

export const COMMANDS = { escape: cmdEscape, route: cmdRoute, 'resume-check': cmdResumeCheck, decompose: cmdDecompose, republish: cmdRepublish, run: cmdRun, apply: recordingFailures('apply', cmdApply), checkpoint: cmdCheckpoint, 'checkpoint-resolve': cmdCheckpointResolve, 'checkpoint-pointer': cmdCheckpointPointer, bundle: cmdBundle, push: recordingFailures('push', cmdPush), dispatch: cmdDispatch, labels: cmdLabels, scope: cmdScope, scorecard: cmdScorecard, finalize: cmdFinalize, finish: cmdFinalize, ready: cmdReady, 'capture-check': cmdCaptureCheck, 'capture-manifest-check': cmdCaptureManifestCheck, 'capture-compare': cmdCaptureCompare, 'capture-calibrate': cmdCaptureCalibrate, 'dependency-probe': cmdDependencyProbe, reconcile: cmdReconcile, infra: cmdInfra, doctor: cmdDoctor, 'mark-started': cmdMarkStarted };

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const a = args(process.argv.slice(2));
  if (a.commands === true) { process.stdout.write(`${Object.keys(COMMANDS).join('\n')}\n`); process.exit(0); }
  const cmd = COMMANDS[a._[0]];
  if (!cmd) { console.error(`usage: factory/cli.mjs <${Object.keys(COMMANDS).join('|')}>`); process.exit(64); }
  Promise.resolve(cmd(a)).catch((e) => { console.error(e.message); process.exit(1); });
}
