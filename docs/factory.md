# How the factory is built

The design ([docs/design/README.md](design/README.md), "Event-driven software factory") says *what* the factory does. This page says how this repository implements it, where it deviates from the design, and how to run or debug each piece.

![Factory internals: GitHub events go to the route job, which wakes agents on the hosted or Windows lane with read-only tokens; the apply job validates their output and writes to GitHub with the factory App token; those writes are new events; humans approve specs and merge](img/factory-internals.svg)

## Context window

Every factory run passes `--autocompact`, so its context compacts at 200k tokens, or 100k on haiku (`compactWindow` in `factory/cli.mjs`). The current models default to a 1M window, which `claude -p` would let grow to about 367k before compacting. Don't set `CLAUDE_CODE_AUTO_COMPACT_WINDOW` on the runners: it overrides the flag for every model.

## Pieces

| Piece | Where | Job |
|---|---|---|
| Harness plugin | `plugins/skid-factory/` | Agents, skills and hooks. The same plugin loads at your desk, in Actions and in cloud tasks. |
| Factory CLI | `factory/cli.mjs` | `route`, `run`, `bundle`, `push`, `apply`, `dispatch`, `labels`. No npm dependencies. |
| Routing table | `factory/lib/routes.mjs` | Which event wakes which agent, on which lane, with which model and effort (`ROSTER`). |
| Hop counter | `factory/lib/hop.mjs` | `<!-- skid-factory:hop=N agent=X -->` in every factory write; halt after `MAX_HOPS` (5) steps; a PR's fix rounds are capped separately at 7 (`round=N`). |
| Output schemas | `factory/schemas/<agent>.json` | Each agent's structured result. Validated before anything is written. |
| Effects | `factory/lib/effects.mjs` | Turns a result into GitHub writes. Pure, so it is unit-tested; filters labels to an allowlist. |
| Workflows | `.github/workflows/factory.yml`, `factory-ci.yml`, `release.yml` | The event bus wiring. |
| Workstation | `scripts/setup/`, `scripts/unreal/` | Setup, checks, compile, test, perf and packaging. |

## One event, end to end

1. **Route** (GitHub-hosted, default-branch code). `node factory/cli.mjs route` reads the event, ignores forks and bots other than the factory App (a `/amend` from a bot is ignored with no reply), enforces the human gate on `spec:approved`, works out the hop, and outputs the wakes split by lane.
2. **Agent** (hosted or `[self-hosted, windows, unreal]`). `cli.mjs run` starts `claude -p --agent skid-factory:<agent> --model <m> --effort <e> --json-schema <schema> --dangerously-skip-permissions`. Permission checks are off by the owner's choice, so an allowlist gap never stops a run. The job token is read-only and checkout keeps no push credentials, so an agent still cannot write to GitHub. Implementers commit on `factory/issue-<n>`. `cli.mjs bundle` packs only the new commits into `branch.bundle`; the result and bundle are uploaded as an artifact.
3. **Apply** (GitHub-hosted, default-branch code, never the agent's workspace). `cli.mjs push` re-validates the result, recomputes the branch from it (`pushTarget`: `factory/*` only; a human's PR branch is never pushed), and pushes the bundle. `cli.mjs apply` writes the comments, labels, PRs, statuses and draft releases, each signed with the next hop marker.
4. Those writes are new events from the App's bot, so the chain continues until an agent has nothing to hand on, a human gate is reached, or hop 5.

## Routing

| Event | Agent | Lane |
|---|---|---|
| issue opened | triage | hosted |
| `needs-spec` added | spec-writer | hosted |
| `needs-plan` added | architect | hosted |
| `spec:approved` added **by a human** | `kind:story` story-writer (hosted), `kind:content` content-builder (Windows), `kind:systems`/`bug`/`chore` cpp-implementer (Windows). Refused, with a comment saying why, unless the issue has exactly one kind, a design brief, and (systems) a module plan. Re-adding it on an issue carrying `blocker` is the retry: the route removes `blocker` with the dispatch and the start comment says so (no hand removal). | |
| PR opened / ready | test-engineer (Windows; hosted when every changed file is harness: `factory/`, `plugins/`, `tests/`, `docs/`, `.github/`, non-Unreal `scripts/`, root `.md`/`.json`; not on the factory's own `factory/pr-<n>-*` PRs; the editor agents content-builder and verify never move to hosted, since a content PR's git diff is often only `lore-manifest.json` and docs) + code-reviewer (hosted) | |
| PR pushed | code-reviewer; originality-reviewer when story or art-brief files change. A [merge-only push](#merge-only-pushes) (the PR's own change is unchanged; only `main` was merged in) wakes neither: their last verdicts are carried to the new head, and the skip is logged with the SHA it carried from | hosted |
| `review.changes` dispatch (a blocking review on a `factory/` branch) | the implementer that opened the PR; Haiku for rounds 1 to 4, Sonnet for 5 to 7 | its lane |
| `build.failed` dispatch on a PR (still open, not halted, not a fork, at the failed commit) | build-doctor, unless a [dependency wait](#external-dependencies) holds the Unreal stage or the failure fingerprint matches an earlier diagnosis (then one "Same failure" comment, no wake) | Windows |
| `build.failed` with stage `unreal` while an `awaiting:lore` wait is set | none: ignored as `waiting on <thing>`; source-only (`harness`) failures still route. A failure in a run whose probe cleared the wait (`dependency_cleared` on the payload) is diagnosed as usual | none |
| `unreal.reported` dispatch (every Factory CI run on a pull request that reaches the game; sent by `report-unreal` after the Unreal stage, with its outcome `waiting`, `passed` or `failed`) | none: sets the `factory/unreal` status on the head commit (pending while waiting; this run's pass or failure otherwise). Refused when the head has moved | none |
| Factory CI succeeded | the factory builds and captures perf; perf-sentinel runs only to explain a regression | Windows |
| `verify.requested` dispatch (after the reviewers, perf, tests and CI are green on a head commit). On: `VERIFY_ENABLED = true` in `factory/lib/config.mjs`, so the dispatch is sent and the route acts on it (set it to `false` to switch verify off, and then nothing is dispatched and the route ignores one) | verify (captures evidence; a route-decided skip stays on hosted and sets the status without a model) | Windows editor, or hosted when skipped |
| `playtest.reported` dispatch | playtest-analyst | hosted |
| `factory.reconcile` dispatch (sent only by the [reconcile](#reconcile) write job). Refused unless the hop is 1 to 5, the round is 0 to 7, the named agent is on the roster, and the subject is still live: an open issue, or an open, non-halted, non-fork PR at the named head SHA. A tracking-issue event never wakes an agent | the agent the repair names: the implementer for a stalled approval, the reviewer for a missing status, the PR's agent or `review-fixer` for an unanswered blocking review | its lane |
| tag `v*` | release-captain (notes); `release.yml` packages | Windows |
| weekly schedule, manual `workflow_dispatch` of `factory.yml`, or a code pull request merged to `main` (`pull_request` closed and merged), when the [docs batch](#docs-batch) rules say so | docs-keeper ([prompt](../factory/tasks/docs-keeper.md)), one batch on `factory/docs` | hosted |
| weekly schedule or manual `workflow_dispatch` of `factory.yml`, while the `factory:nits` issue has open items | nit-sweeper, one run per area group (at most six; a group touching `Source/` runs on the Windows lane so it can compile) | hosted, or Windows |
| `issue_comment` created, first line `/amend` (on an issue, by a project member with triage or higher) | none: the route job pins nothing until approval. After approval it posts at most one stale-pin notice (or one ignored notice) per comment and wakes no agent | none |
| `spec:approved` added **by a human** to a parent whose pinned plan is decomposed (#92) | none: no implementer. The `decompose` job creates the sub-issues in the apply lane. An invalid decomposition is refused with the failed rules named | apply lane (`decompose`) |
| `spec:approved` added **by a human** to a work package (a child from [decomposition](#decomposition)) with an open blocker | none: refused with "Not started: blocked by #a (open)". If the blockers cannot be read it fails closed the same way | none |
| `issues` opened, carrying the work-package marker | none: a child made by decomposition is planned already, so triage and spec-writer do not run over it | none |

## Decomposition

Oversized work is split before it is implemented (#92). The architect sizes each plan (`execution`: complexity, `estimated_turns` for the whole issue as one run, `decomposition_required`). When the plan needs splitting, it lists `work_packages`. The factory validates them with no model in the loop. Only a human's `spec:approved` creates anything.

**Schema.** `factory/schemas/architect.json` takes both fields as optional, so an older default-branch schema strips them with a warning (the [schema rollout](#schema-rollout) rule) and the run still passes. `execution` is required whenever the architect sizes an issue. `work_packages` holds 2 to 8 packages when `decomposition_required` is true, and is empty or absent otherwise. Each package has an `id` (`WP1`, `WP2`, …), a `title` (100 characters), `depends_on`, `acceptance` (1 to 8 lines of 300 characters), `estimated_turns` (1 to 60) and a `scope` (1500 characters). The limits and thresholds (decomposition above 80 estimated turns, 60 turns per package, 8 packages, 8 children per approval) live in `factory/lib/config.mjs` (`DECOMPOSITION`).

**Rules.** `factory/lib/packages.mjs` (`validatePlan`) is pure and shared by `apply`, the route job and `decompose`. A plan is valid when:

- `decomposition_required` is false and there are no packages, or it is true and there are 2 to 8 packages;
- ids are unique and match `^WP[0-9]+$`, and titles are unique;
- every `depends_on` id exists, none points at its own package, and the graph has no cycle;
- at least one package has no dependencies;
- every package has at least one acceptance line and `estimated_turns` of 60 or less;
- an `estimated_turns` above 80 with `decomposition_required` false is invalid.

Each failed rule is named (`unknown-dependency`, `cycle`, `package-turns`, …). Whether the packages add up to the parent is the approver's call; the validator checks only that every package has acceptance lines.

**Where the packages live.** `apply` writes the `## Module plan` comment with a rendered package table and a hidden `<!-- skid-factory:work-packages {json} -->` block. The contract pin hashes that comment, so approval pins the packages. Editing the comment afterwards stops the next run with the existing "Stopped before starting" check. An invalid decomposition is still posted, with a `**Decomposition invalid:**` list, and approval is refused with a notice.

Only the factory's bot can make a work-packages block or a package marker count. A plan comment from anyone else that carries a block is refused (`not written by the factory`), and a plan comment with more than one block is refused as ambiguous. A child issue whose author is not the bot is an ordinary issue: its marker is ignored, so it is never adopted, reported on, or gated on blockers.

**Execution.** When a human adds `spec:approved` to a valid decomposed parent, the route job wakes no implementer. It wakes the `decompose` job (`node factory/cli.mjs decompose --issue <n>`). That job runs default-branch code with the factory App token, and no agent runs in it. For each package, in dependency order:

- it creates an issue titled `<parent title> — WP<k>: <package title>`, labelled with the parent's one `kind:*`, its `area:*` labels and `spec:ready` (never `spec:approved`, `needs-spec` or `needs-plan`);
- the body links the parent and the pinned plan, and carries `<!-- skid-factory:package parent=<n> id=WP<k> plan=<sha> -->`;
- it posts a `## Design brief` comment built from the package (goal, scope, acceptance), and for a `kind:systems` child also a `## Module plan` comment (the package scope and a link to the parent's plan);
- it attaches the child as a native sub-issue of the parent, then adds each `depends_on` edge as a native "blocked by" dependency.

If a link call fails, the issue is still created: the step adds `Depends on #a, #b` to the body and records the failure in the job summary. A failed link never fails the job. The parent then gets one comment listing the children in order with their dependencies, and the `factory:decomposed` label. The parent is a tracker. It closes when its sub-issues close, and it is not implemented itself.

**Idempotent.** The package marker lets a re-run (remove and re-add `spec:approved`, or a retry after a partial failure) find existing children and skip them. It creates only the missing ones and repairs missing briefs, labels and links. `--dry-run` prints the planned writes and makes none. If the pinned plan has changed since the children were made, the step creates nothing, posts one notice on the parent naming the difference, and leaves the existing children alone. Orphaned children are not closed or relabelled; a human decides that.

**Child gate.** A human adds `spec:approved` to each child on its own, as before. The route refuses it while any native blocker is open ("Not started: blocked by #a (open). Re-add `spec:approved` when it merges."). It is accepted once they close, and the implementer then starts on the child's own PR (`Closes #<child>`). If the blockers cannot be read, the child is refused, not started. A child whose own plan is decomposed again is refused: nested decomposition is out of scope, so a human re-plans it.

**Not in this step.** Auto-approval of the children; parallel execution of packages; re-splitting existing issues; nested decomposition; a review UI for packages; calibration of `estimated_turns` against `run.json`.

## Docs batch

docs-keeper keeps `docs/` and `CLAUDE.md` true to the merged code. It is a batch on the hosted lane: one run covers every code pull request merged since the watermark, not one run per merge. The rules live in `factory/lib/docs.mjs` and `factory/lib/routes.mjs`; the constants in `factory/lib/config.mjs`.

**Triggers.** The route job gathers the facts itself (`docsFacts` in `factory/cli.mjs`), because its checkout is sparse and does not hold the history. The weekly schedule and a manual `workflow_dispatch` of `factory.yml` also wake nit-sweeper; each is decided on its own, and neither suppresses the other. A code pull request closed and merged into `main` triggers the batch too. A pull request closed without merging, one into another branch, and a docs-only merge wake nothing.

**When it runs** (`docsTrigger`), checked in order:

1. An open `factory/docs` pull request wins: nothing wakes until it merges or closes.
2. A changed milestone id (`factory/milestone.json`) wakes it, even with no code pull requests.
3. No code pull requests since the watermark: no wake and no model call.
4. At least `DOCS_PR_THRESHOLD` (5) code pull requests wake it.
5. Otherwise, one code pull request wakes it when the watermark is `DOCS_MAX_AGE_DAYS` (7) days old, or is missing or malformed.

A code pull request is any merged change outside `docs/`, `CLAUDE.md` and the watermark file.

**Watermark.** `docs/.docs-watermark` holds the full SHA of `main` that the docs were last brought up to. A batch diffs from it to the head of `main`. The watermark moves when the batch's pull request merges, so a person's merge is what advances it. A watermark counts only when it parses and `main` contains it.

**First run.** A missing, malformed or unreachable watermark never diffs from the repository root. The base is the merge of the newest pull request within `DOCS_FIRST_RUN_DAYS` (14). With no merge in that window the run wakes nothing and says why. The pull request body names the first-run base and what it does not cover.

**One pull request at a time.** Only one `factory/docs` pull request is open. Every docs lookup reads it through one query (`openDocsPrs` in `factory/lib/github.mjs`), and three checks hold the rule, because two batches can each read "none open" at the same moment:

1. **Before the push.** The push job refuses to push the docs branch while a docs pull request is open, and refuses when it cannot read one (`pushBundle`, `docsPushRefusal`). A push replaces the branch, so it must not happen under an open pull request.
2. **After the push.** The apply job, and the republish path, read the open pull request again before opening one. An open one means nothing is opened, and an unreadable one refuses the publish.
3. **After opening.** Any other `factory/docs` pull request that the factory opened is closed as a duplicate, and the lowest-numbered one stays open (`docsDuplicateEffects`). A pull request a person opened on that branch is left open with a note. GitHub normally allows one open pull request per head and base, so this check is a backstop.

**Residual window.** Check 1 and the push are separate steps. A concurrent batch can replace the branch in those seconds, and its commits then appear on the open pull request, which check 2 keeps from being duplicated. A batch that is closed without merging leaves the watermark where it was, so its changes are part of the next batch's diff.

**Watermark-only batches.** A batch with no drift still commits the watermark and opens a watermark-only pull request, so the watermark moves when a person merges it. A run whose watermark already equals the head, with nothing else to change, opens nothing.

**Scope.** docs-keeper changes only `docs/`, `CLAUDE.md` and the watermark file. It never changes story data, `docs/story/`, `docs/art-briefs/`, `docs/originality/`, code or binaries; `apply` refuses the bundle when it does. Where the code contradicts a design decision, it leaves the doc alone and lists the contradiction in the pull request body.

**Docs hint.** On a code pull request, code-reviewer may make one `docs-hint` comment naming a doc that the change makes stale. The hint shows once in the review body as `Docs hint: …`. It is never blocking, opens no thread, never changes the verdict or status, never triggers `review.changes` and never goes to the nits issue. It applies only to a code pull request that does not already touch `docs/` or `CLAUDE.md`, and never to a `factory/docs` pull request. A second tagged comment is dropped with a note, and a tagged `blocking` is demoted to a hint.

## What blocks a PR

A finding blocks a pull request only when it names one of four reasons. Anything else is a nit, and nits never hold a PR.

| Reason | Blocks when |
|---|---|
| `breaks-build-or-criteria` | the build fails, or an acceptance criterion or the brief is not met |
| `correctness-bug` | the behaviour is wrong and the reviewer can reproduce it; the failing case is the evidence, and without it the finding is a nit |
| `breaks-repo-rule` | it breaks a written rule in `CLAUDE.md`, `.claude/rules/` or the factory docs; the reviewer names the rule |
| `hard-to-reverse` | it is costly to undo once merged: a data format, a public API, save files, the Lore asset layout |

The originality reviewer may block on `breaks-repo-rule` only: a denylisted term, a named character, or a beat that copies TD2192's expression. A resemblance that is close in spirit but copies no expression is a nit.

The reviewer proposes and `apply` disposes. A finding is demoted to a nit, and the review says why, when it:

- names no reason, or a reason outside the list for its reviewer ("name the reason or it is a nit");
- is a `correctness-bug` with no evidence;
- is marked `ci_covered` (a CI check already fails on it) with no evidence that names the check.

The verdict is recomputed from what survives, so a `changes` verdict with no blocking findings still passes. The policy lives in `factory/lib/policy.mjs`.

Nits are never posted inline. They go to one open issue labelled `factory:nits` (the bulk-fix issue), as a checklist grouped by area. Each item keeps its file, line, rule and the reviewer's text. It is keyed by a hash of path, rule and text, so a nit raised again is merged, not repeated. A weekly run, or a manual `workflow_dispatch`, wakes nit-sweeper. It takes up to six area groups and opens one pull request per group it fixes, on a `factory/nits-` branch, with a `<!-- skid-factory:nits-fixed [...] -->` marker listing the keys it fixed. When that pull request merges, those keys are ticked off the checklist. A sweep that changes Story data or a binary asset is refused when the bundle is made.

## How code review works

code-reviewer reviews against the spec. For a PR that closes an issue (a closing keyword in the PR body, or a `factory/issue-<n>` branch), `cli.mjs run` puts that issue's brief and plan in the prompt. Only comments by project members and the factory are included. In one run, the reviewer makes four passes:

1. **Contract:** the acceptance criteria and rules from the brief, plan, header comments and `.claude/rules/`, each with where it is stated.
2. **Entry points:** every way into the new code (constructors, factories, default values, public methods, data-exposed fields at their metadata edges), checked against each rule at boundary values.
3. **Bug checklist:** crashes, lifetimes, DeltaTime, replication, races.
4. **Repo rules:** CLAUDE.md, `.claude/rules/`, and factory safety.

It dedupes findings that share a root cause into one comment, tagged with every pass that found it. `apply` then judges each finding against [What blocks a PR](#what-blocks-a-pr) and merges any left on the same line. Only blocking findings are posted inline; nits go to the bulk-fix issue. A broken contract rule is blocking, even if a code comment documents it, since it names the `breaks-build-or-criteria` reason. The review body carries the contract under a fold, so humans can check what the change was held to.


## Review threads

A finding is a conversation on its line, not a line in the review body. The logic is in `factory/lib/threads.mjs`; `factory/lib/github.mjs` reads and writes threads.

- **Anchoring.** A comment goes inline only if its path is in the PR's diff, its line sits in a hunk (added or context lines), and a range (`start_line`) starts in the same hunk. Anything else is folded into a "Could not anchor to the diff" section of the review body, so nothing is dropped. If GitHub refuses the review (422), it tries in order: the review as asked; for a REQUEST_CHANGES the same anchors as a COMMENT, with `**Changes requested.**` in the body (GitHub refuses REQUEST_CHANGES on a pull request its own account opened); and only if that is refused too, every comment folded into the body. Each step is logged in the job summary.
- **Suggestions.** A reviewer may give `suggestion`: the replacement for the anchored lines. Anchored, it is a one-click GitHub suggestion; folded, it is plain code.
- **Who opens and closes.** The reviewer that raised a finding owns its thread. On the next round the reviewer is shown the open threads and returns a `thread_resolutions` entry for each one it opened: `fixed` or `no_longer_applies` (the evidence is posted in the thread, then the thread is resolved), or `still_open` (a reply saying what is missing). A reviewer never resolves a human's thread, another reviewer's thread, or a thread not on this PR; those are rejected and noted.
- **Fixers reply.** The implementer or review-fixer answers each thread it was shown in `thread_replies`, naming its commit. A fixer cannot resolve a thread.
- **Duplicates and regressions.** A finding already open (same path, a line within three of the thread, the same words, an overlapping lens) is not posted again, and an open blocking one still holds the verdict. A finding a reviewer closed that comes back is posted as a new thread, marked as reopened.
- **Holds.** Only factory threads hold a PR, and only blocking ones. While one is open, a passing verdict is a changes-requested review, the code-review and originality statuses are failures, the earlier changes-requested review is not dismissed, and `ready for review` waits. Human threads never hold a PR. The holds are re-read from GitHub just before the status and dismissal are written, after the reviewer's own resolves.
- **When threads cannot be read.** A reviewer run applies nothing and says why. A status or dismissal is held (the status becomes a failure). A reply or resolve is skipped with a note.
- **Scorecard.** Each reviewer's run records the threads it opened and resolved, by round. The scorecard shows factory threads opened, resolved, reopened and still open, the median and worst rounds from open to resolve, and human threads for context.
- **Permissions.** Reading threads (GraphQL `reviewThreads`) and resolving them (`resolveReviewThread`) both use the factory App's pull-requests permission, which it already needs to post reviews. No new permission is requested. If a resolve is refused, check that permission on the App.
- **Dry run.** `node factory/cli.mjs apply --agent code-reviewer --wake '<json>' --result result.json --threads threads.json --dry-run` lists what the reviewer would post, reply to and resolve, with no GitHub calls. `threads.json` is an array of threads as `threads.mjs` normalises them.
- **Known gap.** A resolve is planned before it is sent. If one fails, the thread stays open: the status and dismissal holds still catch it, so the PR is not shown green, but `review.changes` was planned on the earlier view and is not sent again. A human (or the next push) unblocks it.

## Incremental review

Issue #122. Later review rounds on a PR should see what changed since the last review, not the whole PR. The rules are in `factory/lib/review-round.mjs`; the thresholds, boundary paths and switches are in `factory/lib/config.mjs`.

**Status: part 2a-ii and part 2b wired (#122).** Part 1 defined the record, the digests, the triggers, the escalation cap, the audit sample and the package. Part 2a-ii wires them into the runtime, in two places:

- `cmdRun` plans a code-reviewer round when the switch is on. `INCREMENTAL_REVIEW_ENABLED` is the default, and `--incremental true|false` overrides it per run. With the switch on, the run reads the PR's bot record, its threads, its files, the record's ancestry and the head's failing checks, then decides full or incremental. The failing checks are the commit statuses in `failure` or `error` and the completed check runs whose conclusion is not `success`, `neutral` or `skipped`. A list GitHub truncates at 100 makes the round full. An incremental round's prompt carries the package (below). `run.json` gets `review_mode`, `review_triggers`, `review_changed` (the changed paths) and `review_audit`. A failed plan logs a notice and runs the round in full. With the switch off, `cmdRun` makes no review reads and the prompt is unchanged.
- `cmdApply` writes the record after each full code-reviewer review: one bot-authored hidden comment, edited in place on later rounds. This write is **not** behind the switch, so with the switch off a full review still adds or edits that one bot comment. Records carry `thread: null`, because thread ids only exist after the threads are created. An incremental round does not rewrite the record; the record stays the last full review's. The write runs after the review's own effects and is **best-effort**: a failed write is logged (`round record not written`) and the apply carries on to its thread events, verify and summary. The cost of a missing record is one full round, because the next round then has no valid record to build on.
- **Open for a human:** the check-runs read needs `checks: read` on the agent job's token. The agent jobs in `.github/workflows/factory.yml` grant `contents`, `issues` and `pull-requests` read only. Until `checks: read` is granted, that read is refused, `failingChecks` throws, and every round runs in full. That fails closed, so it is safe, but incremental rounds will not trigger in practice until the grant is added. The switch is on now, so rounds stay full until it is granted.

`INCREMENTAL_REVIEW_ENABLED` is now `true` (see Rollout), so runtime review rounds can be incremental.

Part 2b:

- **Threads.** On an incremental round the reviewer closes only the threads it opened, and only where the thread's file is in the changed set (path level, not line level). Other threads keep their status. Open blocking threads still hold the verdict and the status, and an incremental clean result does not clear unchecked threads. The thread note says how many were left as they were.
- **`needs_full_review` hop.** A reviewer's `needs_full_review` on an incremental round sends a `review.rerun` dispatch to the same PR at the same head. The dispatch carries the reviewer's hop, so the full review runs at hop + 1 on the same round, within `MAX_HOPS`. The reason (at most 300 characters) is recorded as the `reviewer-request` trigger in `run.json` and named in the start comment. The status is pending while the full review runs and does not dismiss reviews or start a fix round. If the cap is reached the request is refused: the status fails and a person is asked to review in full. A blocking verdict still keeps its fix step. `routes.mjs` ignores the dispatch for a fork, closed PR, or a head that has moved.
- **Metrics.** The scorecard report (see "Review metrics" under Scorecards) shows the review-mode split, escalation by trigger, review cost by mode, and time to acceptance. The repeated-findings row replaces the old "needs #50" placeholder.

**The record.** Each review round leaves a hidden marker, `<!-- skid-factory:review-round v=1 data=<base64url JSON> -->`, in the factory bot's review comment. Only comments by the factory bot count. Another author's marker (a forged one, or one quoted by a human) is ignored. A bot marker that does not parse, or names another PR, is untrusted if it is newer than the newest valid record, and that forces a full review. A record over 50,000 characters is not written, which also forces a full review. The record holds:

- `head`, `mode`, `verdict` and `summary` (2,000 characters).
- `contract`: the rules, up to 40, each with its `source` and a `carried` flag.
- `comments`: up to 30, each with path, line, severity, lenses, thread and body (1,500 characters).
- `areas`: the modules and content folders the PR has touched, cumulative over every round. A full review does not reset it.
- `pins`: the brief and plan hashes and the amendments as `[id, hash]`, sorted.
- `digests`: for each PR file, `[digest, changed lines]`.
- `baseline`: the head, file and line counts, digests and pins at the last full review. Only a full review moves it.

**Digests.** A file's digest is a SHA-256 of its own added and removed lines, in order, truncated to 16 hex characters. Context lines, `@@` headers and line numbers are left out. So a hunk that only moves, because a merge of `main` shifted it, keeps its digest. A merge of `main` that brings other people's code adds no file to the PR's diff, so it does not change the changed set.

**Triggers.** A round is full, whatever the diff, when any of these holds. `run.json` records the reasons (`review_triggers`); `decideReviewMode` returns them.

| Trigger | When |
|---|---|
| `no-record` | No valid record on the PR (first round, or the record was never written). |
| `untrusted-record` | The record does not parse, names another PR, its head is not an ancestor of the new head, the head's ancestry cannot be read, or threads cannot be read. |
| `contract-changed` | The brief or plan pin changed, or an amendment was added, changed or withdrawn. |
| `boundary` | A path changed since the baseline matches `REVIEW_BOUNDARY_PATHS`: `.github/**`, `factory/lib/routes.mjs`, `factory/lib/effects.mjs`, `factory/lib/actions.mjs`, `factory/lib/policy.mjs`, `factory/cli.mjs`, `factory/schemas/**`, `plugins/skid-factory/agents/**`, `plugins/skid-factory/hooks/**`, `.claude/**`, `scripts/setup/**`, `.mcp.json`, `package.json`. |
| `new-module` | A changed path is in a module or content folder the record's `areas` does not have. |
| `size` | Since the last full review the change is over 300 lines, over 10 files, or over half the baseline's lines. |
| `reviewer-request` | An incremental round's reviewer returned `needs_full_review` (at most 300 characters). It sends a `review.rerun` hop (see Part 2b). |

**Thresholds and switches.** `INCREMENTAL_THRESHOLDS` is `{ lines: 300, files: 10, baselinePercent: 0.5 }`. These are starting values, not tuned; the report will show whether they hold. `INCREMENTAL_REVIEW_ENABLED` is the rollout switch. `INCREMENTAL_AUDIT_RATE` (0, so off by default; #165) is the share of incremental rounds that also get a shadow full review (see The audit below). `--audit-rate <0..1>` overrides it for one run; a value that is not a number from 0 to 1 falls back to the default and logs a notice. The sample is deterministic per PR and head: a round is audited when the first 8 hex digits of the SHA-256 of `<pr>:<head>`, as a fraction of 2^32, are below the rate. The same head is always sampled the same way, and a rate of 0.25 samples about a quarter of heads.

**Escalation.** An escalation costs one hop like any other agent step. `escalationAllowed(incomingHop)` is true only while the next hop fits `MAX_HOPS` (5), so a chain cannot run past five hops because of escalations. The same cap applies to the `review.rerun` hop.

**The package.** An incremental round's prompt has these sections, each fenced with a random nonce tag, so issue or PR text cannot close one: the previous review (at most 30 comments, each capped at 1,500 characters, with "N more not shown"), the carried contract rules (at most 40), the requirements, the changed files' diffs, the failing test names (at most 40), and the open threads with their ids. The changed-file diffs are not capped, so a very large change is caught by the `size` trigger before it gets here.

**The audit (#165).** A sampled incremental round also gets a shadow full review of the same head, so the factory can count what the incremental round missed. The wiring:

- `cmdRun` passes the sample to the round plan. A sampled incremental round records `review_audit: true` in `run.json`; an unsampled one records `false`. A full round records `null`, because no audit applies to it.
- `cmdApply` sends one `review.audit` dispatch for a sampled incremental round that was not escalated. The dispatch carries the PR, the head, the round's hop and run id, the changed paths (at most 100) and the round's findings (at most 90). The findings travel in the dispatch, not in an artifact or a second comment. The shadow runs at the next hop, so it counts against `MAX_HOPS`. With no hop left the audit is skipped and `run.json` says `audit_skip: no-hop`. An escalated round is not audited (`audit_skip: escalated`), because its full review runs instead. A dispatch that cannot be sent is `not-sent`.
- `routes.mjs` ignores a `review.audit` for a fork, a closed or halted PR, or a head that has moved. That ignore starts no run, so it writes no ledger entry and the scorecard cannot count it as dropped. It is not a miss and not a pass; it shows only as the gap between sampled rounds and the audits completed, skipped and dropped. A shadow that starts and then finds its head moved is the counted drop (`audit_skip: dropped`).

**The shadow is read-only.** It is a code-reviewer run on the usual lane and model, run quietly (no start comment). Its apply posts no review, status, comment, thread reply or resolve, dismissal, `review.changes`, round record or verify request. The one write is the scorecard ledger comment, which is where the audit is read back. A shadow that fails, stops or is cancelled posts nothing either: finalize writes its outcome to `run.json` and the ledger only. If the head moved or the PR closed while the shadow ran, the audit is dropped (`audit_result: skipped`, `audit_skip: dropped`): not a miss and not a pass.

**What a miss is.** A blocking finding in the shadow's judged output that no finding of the incremental round matches. Two findings match when they have the same path, their lines are within 3 (`DUPLICATE_LINE_WINDOW`), and they share a fingerprint or an overlapping lens. Only blocking shadow findings are misses; nits are counted but are never misses. A miss on a path the round did not change is counted separately as a miss in an unchanged file. The round's findings are its judged comments (docs hints left out) plus the open threads it resolved.

**The scorecard.** The "Audit of incremental review" table in the report (see Review metrics) shows the incremental rounds, how many were sampled, audits completed, skipped, escalated and dropped, the miss rate (rounds with a miss over completed audits), shadow findings and misses, misses in unchanged files, misses by lens and by path area, and the audit cost. With no completed audit the rate reads `– (0/N incremental round(s))`: unknown, not zero.

**Relation to Rollout.** The audit measures; it does not decide. It does not change the incremental verdict, escalate a round, or turn incremental review on or off, and a miss does not trigger a full review. The rate and the thresholds are unchanged by this work. A person reads the table before either is changed.

**Rollout.** The switch is on (`INCREMENTAL_REVIEW_ENABLED`), turned on by the owner on 2026-12-16 as a measured experiment. `INCREMENTAL_AUDIT_RATE` stays 0, so no shadow full review runs by default (#165). The audit is wired and can be turned on for one run with `--audit-rate`; choosing a standing rate is a human decision. Until a rate is chosen, measure by the scorecard: after the first 20 pull requests, compare reviewer cost and blocking-finding rates (`review_mode`) against the full-review baseline. To turn it off, set the switch back to `false` in `factory/lib/config.mjs`.

## External dependencies

A PR can be blocked on something only a person or Lore can supply: a binary map that must be submitted to Lore and reach the CI workspace. The factory records that once, says what it waits for and who acts, and stops re-running the integrated Unreal checks until it clears (#62).

**The record.** Two things, both on the PR:

- the label `awaiting:lore` (`factory/lib/labels.mjs`), for people to see and filter;
- one factory-signed dependency comment with a hidden marker (`<!-- skid-factory:dependency b64=… -->`). Only the factory bot's comment counts; a marker typed by anyone else is ignored. The comment holds the kind, the "waiting for" line, who acts, the clearing rule, the assets, and the set time and head SHA. It is edited in place, never re-posted.

The kinds are named in `DEPENDENCY_KINDS` (`factory/lib/config.mjs`): `lore` only. `human` is the extension point for a decision or action that is not Lore.

A label with no matching bot comment is a human-set generic wait: it still holds the Unreal stage, and it clears only when the label is removed.

**Who sets it.** content-builder, when it lists `lore_assets` (the PR starts waiting); build-doctor, when its result sets `awaiting` (`{kind, waiting_for, who_acts}` in `factory/schemas/build-doctor.json`; `apply` writes the label and comment); or a person, by adding the label.

**Who acts.** For `lore`, the reviewers in `FACTORY_REVIEWERS` (or a note that none is set): "a human submits <assets> to Lore from the editor, updates `lore-manifest.json`, and syncs the CI workspace".

**While it is set.**

- The `unreal` job runs a cheap probe first (`node factory/cli.mjs dependency-probe`). While waiting it skips the Lore content check, compile and automation tests, and posts a notice naming the wait. The `harness` job (`npm test`, story validate, originality, workflow lint) runs as normal.
- The `factory/unreal` status is `pending` with "Waiting on Lore: …; a human acts (#N)", set on every Factory CI run that waits, so a new push that still waits is pending on its own head. `readyPlan` never announces a PR with the label or a pending `factory/unreal`.
- `build.failed` with stage `unreal` is ignored with the reason "waiting on <thing>". A `harness` failure still reaches build-doctor.
- Code-reviewer and test-engineer are told the known state ("integrated checks are waiting on <thing>; do not report that as a defect") and still review the diff.

**Clearing.**

- A person removes the `awaiting:lore` label. The `unlabeled` event clears the record and the comment. `factory/unreal` stays `pending` with "Wait removed by a person; re-run Factory CI on this commit", because nothing has run the integrated checks yet. Re-running Factory CI on the commit runs them and sets the status to this run's result. (Open question 2 chose the label alone, not a comment command.) The factory's own removal comes back as an `unlabeled` event; its record already says `cleared`, so it is ignored.
- The probe clears it on its own when every changed binary asset in `lore-manifest.json` has its `lore_revision` confirmed in the CI workspace (`SKID_LORE_REVISIONS`, a repository variable listing the revisions the workspace reports) and the file's SHA-256 equals the manifest's. The probe fails closed: a missing file, a differing hash, an unconfirmed revision, or an unset `SKID_LORE_REVISIONS` keeps the wait. It reads `SKID_LORE_WORKSPACE` (repository variable). The run that probed it runs the integrated checks, so the probe clear sets no status itself. The `report-unreal` job (App token, after the `unreal` job whatever its result) then dispatches `dependency.cleared` (label off, record cleared) and `unreal.reported` (the run's pass or failure on the head). The self-hosted job never holds the App token.
- A PR that closes, or that no longer changes any binary asset, is cleared with a note.
- A new push re-evaluates: the probe runs each time the `unreal` job runs.

**Failure fingerprint.** `factory/lib/fingerprint.mjs` hashes canonical JSON of: the check (the stage), the failed tests (sorted; the first failing step if none parse), the normalized first error per failed test (when no test line parses, the first three distinct normalized error lines of the log, so a harness or compile failure with different text is a different fingerprint), the runtime changed files with their blob SHAs (`PERF_PATHS`, plus `lore-manifest.json`), and the dependency key (`none` or the kind, the awaited set and the revision).

- Normalization strips timestamps, durations, run ids, workspace and checkout paths, GUIDs, hex addresses, SHAs and float noise. Numbers are kept only on `MAP DEFECT` lines, which are asserted values.
- A doctor result stores its fingerprint in a hidden marker (`<!-- skid-factory:failure fp=… run=… head=… -->`) on its diagnosis comment. A dropped result (the PR moved while it ran) stores nothing.
- A `build.failed` whose fingerprint matches the newest diagnosis does not wake the doctor (an older diagnosis does not count). One "Same failure as <diagnosis>" comment is posted and then edited with the count. A suppressed repeat is not a hop and not a fix round.
- A clear changes the dependency key, so the next real failure is a new fingerprint and the doctor may run once on it.
- Stage `unreal` failures after a probe clear carry `dependency_cleared: true`, so the route reads the wait as cleared (the label may not be off yet) and the doctor runs.

**Known limits.** Docs-only and comment-only pushes leave the fingerprint alone, because only runtime paths (`PERF_PATHS`) and `lore-manifest.json` count. A push that changes a runtime file changes its blob SHA, so the next failure gets a new fingerprint and the doctor may run again once the wait is clear (the replay in `tests/dependency-55.test.mjs` pushes a C++ change and stays suppressed only because the wait is set). The fingerprint check is the stage, not stage and job. Only `PERF_PATHS` and `lore-manifest.json` files reset the fingerprint, so a doctor fix to `tests/` or `factory/` that leaves the same normalized error is a repeat, and is reported as one "Same failure"; a different error or failed test reaches the doctor. The Lore revision probe needs `SKID_LORE_REVISIONS` until #63 supplies a revision query.

## Ready for review

When a factory pull request has nothing left for the factory to do, the bot requests a review from the people in the `FACTORY_REVIEWERS` repository variable (GitHub logins, comma-separated) and posts a comment that @mentions them. Both raise a GitHub notification, which GitHub Mobile pushes to the phone.

"Nothing left" means that, on the PR's current head commit:
- `factory/code-review` is success;
- `factory/perf` is success (a "Not measured" pass is called out in the announcement, so nobody mistakes it for a measurement);
- `factory/originality` is success when the PR touches story or art-brief paths;
- no blocking factory review thread is open (see Review threads);
- the latest Factory CI run for that exact commit concluded `success` (checked directly, and linked in the announcement).
- While verify is on (`VERIFY_ENABLED`), `factory/verify` is set: success, or an error whose description begins `No evidence:`. Verify is advisory, so a "No evidence" result still pings, with the reason in bold. The ping links the evidence comment and lists any `not_matched` criteria in bold (see [Verify](#verify)). While verify is off (this build), the ping does not wait for `factory/verify` and has no verify line.

The check runs in its own `ready` job after apply (`factory/lib/ready.mjs`, `node factory/cli.mjs ready`). That job is serialized per PR by the concurrency group `factory-ready-pr-<n>` in `.github/workflows/factory.yml`, so two reviewers that finish together never race: the group has no agent in its key. The check posts the ping first, then re-reads the PR's comments; the lowest comment id carrying this head SHA's marker wins, and a losing post deletes itself and sends no reviewer request or label. It announces once per head commit, so a review fix that passes again gives a fresh signal. Human branches get no signal, because their author already knows. Draft and halted PRs get none either.

**The `factory:ready` label.** A ping also adds the label `factory:ready` to the PR, so `is:open label:factory:ready` lists the pull requests waiting on a person. It is set in two ways:
- with the ping, after the review request and the comment;
- as a label-only re-add, when the head was already announced but the label is missing (for example, a red signal took it off and the same head went green again). That posts no comment, no request and no @mention.

The factory removes it on any red signal on the head it was set for: a new head commit (`synchronize`), the PR closing, a non-success status (code-review, perf, verify, or a blocking review that sets code-review to failure), a red Factory CI run, `factory:halted`, or a head that moved while the label was being written. Only the factory sets or removes it. It is outside the agent allowlist, so an agent result can't add it, and the `factory:labels` setup step creates it (see Repository setup).

After a [merge-only push](#merge-only-pushes), Factory CI, perf and this check still run on the new head. A carried review is still a pass on the new head, so the check can ping. If the old head already pinged, the new head gets a quiet marker comment only (`<!-- skid-factory:ready sha=… -->` with a note that the review of the earlier commit still stands): no review request and no @mention, so nobody is notified twice for the same change. The `factory:ready` label is added again if it is missing.

## Acting on reviews

A blocking result never just sits on a pull request:

- **Factory PRs** (`factory/` head branch). When code-reviewer blocks, originality-reviewer finds a beat too close, or perf-sentinel measures a regression, `apply` posts the review and status and then sends a `review.changes` dispatch carrying the blocking points, each with its thread id. `route` reads the PR's first hop marker to find which implementer opened it, and wakes that agent on the PR's branch. It fixes the points, commits, and the factory pushes to the same PR (fast-forward only). The push wakes the reviewers again. Each fix round restarts the hop count at 1 (see Fix rounds below), so the PR halts for a human after `MAX_FIX_ROUNDS` (7) rounds, not after five steps in all. A perf capture that could not run is an `infrastructure_failed` run (see Preflight and infrastructure failures below) and does not wake anyone.
- **Human PRs**. The factory never pushes a human's branch. When test-engineer adds tests or build-doctor commits a fix, the factory pushes it to `factory/pr-<n>-tests` or `factory/pr-<n>-fix` and opens a pull request into the human's branch; merge it to take the commits. Review comments on a human PR are for the human.

### Merge-only pushes

A `synchronize` event on a pull request whose own change did not move is a merge-only push: someone merged `main` into the branch, and the PR's diff against its base is the same as before. Re-running the reviewers would spend model calls on a change they have already judged, so the route job skips them. The check lives in `factory/lib/merge-only.mjs` (pure) with its GitHub reads in `factory/lib/merge-only-gh.mjs`; the route calls it only for `synchronize`.

On a skip the route job:
- writes `factory/code-review` (and `factory/originality` when the PR touches story or art-brief paths) on the new head, with the same state as the verdict it carries and the description `Carried forward from <sha7>: …` (at most 140 characters), where `<sha7>` is the head the review was made on;
- wakes no agent, so no run is recorded and no hop or fix round is counted;
- leaves Factory CI, perf and the ready check to run on the new head as usual. test-engineer is not woken, since it only runs on `opened` and `ready_for_review`.

A skip is decided only when every one of these holds. Any doubt, or any read that fails, wakes the reviewers as before:
- the last `factory/code-review` status on the old head is `success` or `failure`, not missing or `pending`; the same holds for `factory/originality` when it applies;
- the PR's change is unchanged: the compare of the old and new heads against the base gives the same fingerprint of PR files (path, rename origin, status, and the `+`/`-` lines of each patch; hunk headers and context excluded). Main changing nearby lines while the PR's own `+`/`-` lines stay identical is a skip; a hand-resolved conflict that changes the PR's lines is not;
- the contract pin has not changed since the reviewed head (the pin comment on the linked issue is older than the code-review status);
- no blocking factory review thread is open when the carried verdict is a pass.

Wake the reviewers (not a skip) when any of these holds:
- the compare API fails for either head, or a changed file has no `patch` (a pure rename with no content change is fine), or the compare lists 300 or more files (the list may be truncated);
- a PR file is added, removed or renamed, or any file's `+`/`-` lines differ;
- a hand-resolved conflict changes the PR's own lines;
- the contract pin changed after the reviewed head, or its time cannot be read;
- the old code-review status is missing or `pending`, or originality applies and its status is missing or `pending`;
- a blocking factory thread is open and the carried verdict is a pass (the reviewers look again rather than carry a pass past an open blocker);
- the statuses or threads could not be read, or the carried statuses could not be written (the route then re-routes so reviewers run);
- the event is `opened`, `reopened` or `ready_for_review`. Those are never skipped, and neither are draft or halted PRs or PRs from forks, which route as before.

Carried verdicts chain: a second merge-only push carries the same origin SHA, so the carried-from in the description still names the commit that was reviewed. A failing verdict is carried as failing.

Announced carries: a carry made from a head that already had a ready ping (its `<!-- skid-factory:ready sha=… -->` marker is on the PR) reads `Carried forward from <sha7> (announced): …`. The `(announced)` token is sticky: a carry of an announced review stays announced along the chain, so every later head with a carried review gets the quiet marker and no review request or mention. A head whose review was never announced (for example, CI was red) and that a merge-only push carries from takes the full ping once, and any later carry from that head is announced. Carries written before the token existed are still read through the ping for the review's original head. A carried failure does not send `review.changes` again: the blocking thread is still open and its fix round already ran when it was first posted; the fix is a push that changes the PR's own change, and that wakes the reviewers.

Known limit: the route reads the previous head from the `pull_request` `synchronize` payload's `before` field. Without it the check fails closed and reviewers wake, so the skip never happens and nothing is carried wrongly.

## Perf truth

The `factory/perf` status comes from evidence, never from an agent. After Factory CI succeeds, `cli.mjs run` builds the commit (`build.ps1`) and runs `scripts/unreal/perf.ps1`, then stamps the report with the commit it measured and saves it as `out/perf.json`. `apply` judges it:

- **Measured:** p95 against the budget gives success or failure. A report for another commit, or one with no commit, is an error.
- **Not measured** (`no-project`, or `no-scene` because the reference map isn't built yet): a success reading "Not measured: …" while `require_capture` in `factory/perf-budget.json` is `false` (bootstrap), a failure once it is `true`. Flip it when the reference scene becomes mandatory (M1's Harborline course).
- **Anything else**, or no report at all: an error. An agent's number is never a fallback.

**Load, warm-up and gameplay frames.** A CSV capture starts with shader, PSO and streaming work that is not play, so `perf.ps1` classifies each frame (in `scripts/unreal/perf-frames.mjs`, thresholds in `factory/perf-budget.json`) before it computes anything:

- **Load:** any frame at or above `load_frame_ms` (250 ms), anywhere in the capture.
- **Warm-up:** the leading run of frames above `warmup_median_factor` (3) times the median of the whole capture. The run is bounded by `warmup_min_seconds` (0.5 s) of frame time, counted from the start or the last load frame; a clean capture has none.
- **Gameplay:** every other frame. The report's frame, game, render and GPU stats, the hitch count (frames at or above `hitch_ms`, 33.3 ms) and the p95 gate use gameplay frames only.

The report keeps the counts (`frames_total`, `frames_load`, `frames_warmup`, `load_ms`, `load_max_ms`) and a `gameplay` block. A capture with fewer than `min_gameplay_frames` (120) gameplay frames is **failed**, not passed. The PR report's Max column is the gameplay max, followed by an `Excluded:` line when any frames were excluded. The budgets (`budget_ms`, `workstation_budget_ms`) are unchanged; excluding warm-up can only move the p95 a little, and it never relaxes the gate.

**Routine results call no model.** Within budget or not measured, the factory writes the report itself (`perfReport` in `effects.mjs`; `run.json` shows `model_calls: 0`). perf-sentinel is called only on a regression, to name the top costs and the likely cause in the change.

## Verify

Verify is the screenshot and GIF proof on a factory PR, posted before a human is pinged. It is advisory: `factory/verify` is never a required check, and a PR with no evidence still goes to review (the ping says so in bold).

**Status: on.** `VERIFY_ENABLED` in `factory/lib/config.mjs` is `true` (#86). `requestVerifyIfGreen` sends `verify.requested` on a green head, `apply` sets `factory/verify`, the route acts on the event, and the ready ping waits for `factory/verify`. With the switch `false`, `requestVerifyIfGreen` returns before any GitHub read, the route ignores the event, and the ping does not wait. The game-side hook is built (#85, in the `SkidPatrol` module) and calibrated (#86) on the reference runner. A real flight-PR run with inline images has not yet been checked: it needs a factory PR that runs verify after this change merges, and the PR body says so. The logic lives in `factory/lib/verify.mjs` (pure), `evidence.mjs` (file vetting), `evidence-gh.mjs` (release upload and cleanup), `verify-gh.mjs` (the request), and `scripts/unreal/capture.ps1`.

**When it runs.** After code-reviewer, originality-reviewer, perf and test-engineer have applied on a head commit and Factory CI is green, `requestVerifyIfGreen` sets `factory/verify` to pending and dispatches `verify.requested` with the PR, head ref, head SHA, hop and round. It is asked once per commit: if a `factory/verify` status already exists for that SHA, nothing is sent. The route then refuses a dispatch whose SHA is no longer the head (stale), or on a closed, halted or forked PR, or on a branch that is neither `factory/*` nor opted in with `autofix`.

**Skips are decided by the route, not a model.** `verifySkipReason` checks, in order: a factory follow-up PR (`factory/pr-<n>-*`); docs only; story only (captured by story review, not the game); harness only (`factory/`, `tests/`, `plugins/`, `docs/`, `.github/`, non-Unreal scripts, root markdown and JSON); a chore with no runtime change; a pinned brief with no acceptance criteria to capture. A skipped run sets `factory/verify` to success with `Skipped: <reason>` on the hosted lane, so the status is always set. An unknown file list counts as capturable.

**The capture contract** (`validateCapture`, `factory/schemas/verify.json`). A capture names a `/Game/` map, an integer seed, `fixed_fps` 60, resolution `1280x720`, up to 2000 inputs, and 1 to 24 shots. Each shot has exactly one trigger (`at_frame` or `at_event`), a unique name, and the criterion it shows. Up to two clips may run, at most 480 frames (8 s). Every acceptance criterion from the approved brief must be covered by a shot or a clip, or be reported as not capturable. Verdicts are `matched`, `not_matched` or `not_capturable`; a `not_matched` is flagged in the ready ping, and the factory does not treat it as a failure.

**Tolerance for screenshots.** `capture.ps1 -Determinism` compares runs of one capture: sim-state hashes must match exactly (`capture-compare`), and each shot's pixels must sit inside the tolerance, a mean per-channel difference of at most 2/255 with at most 0.5% of pixels differing by more than 8/255. Calibrated on 2026-12-16 (#86) on BATTLESTATION-unreal (RTX 4090, driver 621.47, UE 5.9.0): 10 runs measured maxMean 0 and maxFrac 0 (`withMargin` 0 and 0), with identical sim state in every pair. The margin rule (1.5 x the maxima) gives 0, which would reject any driver, engine or GPU change, so the tolerance is the floor 2/255 and 0.5%, not widened. That floor is a decision for a human (#86, open question 1). Re-measure with `capture-calibrate` after a driver, engine or GPU change.

**Game-side hook.** The hook lives in the `SkidPatrol` module (`Private/Capture/`). It is active only when the game is launched with one of its switches:

- `-SkidCaptureProbe=<file>` writes `{"hook":"skid-capture","schema":1,"engine_version":...}` and exits. It proves the hook is in the build without rendering anything.
- `-SkidCapture=<request.json>` with `-SkidCaptureOut=<dir>` (default `out/verify`) runs the request. The hook sets the fixed 60 Hz step, the seed and the render settings in one table (1280x720 windowed, FXAA, auto-exposure, motion blur and eye adaptation off), waits for shaders, PSO precompiles and streaming to settle, then replays the inputs by frame. Shots are read back from the frame and written as PNG. Clips are sampled every fifth frame into a GIF at 640 px wide. A simulation hash is taken at each shot, and a frame-step audit stops the run if the step count drifts.
- The run writes one file per shot or clip, plus `manifest.json` with a sha256 and byte count for each, the sim-state hashes, the missing and suppressed items, and the frame and hitch counts. The run prints `CAPTURE OK <dir>` on success, or `REASON: ...` and exits non-zero. `capture-manifest-check` then checks the manifest against the request.

`scripts/unreal/capture.ps1` has three modes. `-Preflight` checks the project, the engine, the game binaries and the reference map `Content/Maps/L_Harborline_Course.umap`, runs the probe, and then says capture can run (`$HookBuilt` is `true` since #86). `-Capture <request.json>` checks the request and runs it. `-Determinism [-Request <json>] [-Runs N] [-Out <dir>]` runs the request (default the reference track `factory/capture/harborline-course.json`) N times (default 2, at least 2) into `<Out>/run-1` … `run-N` (default `out/verify/determinism`). It does its own preflight and runs the hook whatever `$HookBuilt` says. Each run's manifest is checked, then every pair is compared with `capture-compare`: sim-state hashes must match exactly, and each shot's pixels must sit inside the tolerance. The script prints each shot's largest mean difference and the fraction of pixels over 8/255. With N of 10 or more it also prints `capture-calibrate`, a measurement for #86 that does not set the tolerance. A failure exits 1 and names the shot (or sim state) and the measured difference. Every run has a five-minute timeout and uses no Unreal MCP server. Exit codes: 0 done; 1 the request, a check or a determinism comparison failed; 2 cannot run, with the last line `REASON: ...`. A `-nullrhi` machine can run `-Preflight` but never `-Capture` or `-Determinism`, because screenshots need a GPU.

**Switched on.** `$HookBuilt` in `capture.ps1` is `true` since #86, so `-Preflight`, `-Capture` and `-Determinism` all run. The capture types live in `SkidPatrolCore` under `Public/Capture/` (#95), and the game adapter in `SkidPatrol` (`Private/Capture/`, `SkidCaptureSubsystem` and the sim-state hasher), with the probe, the run, the manifest and the frame-indexed input replay described above. The reference track is tuned (`"tuned": true`, 2026-12-16): fire-drone is at frame 312, while the fire input is held, and its criterion says what the shot shows (the weapon bar, since the placeholder art draws no projectile).

**Limits.** At most 8 files per PR, 1.5 MB per PNG, 6 MB per GIF, GIFs up to 8 s at 12 fps or slower, 640 px wide. `vetEvidence` checks the actual bytes (PNG and GIF signatures, GIF frame delays), not the file name, and names every file it drops. Files are untrusted: apply validates and uploads them and never runs them.

**Where the evidence goes.** Images are uploaded to a single prerelease tagged `factory-evidence`, which does not match the `v*` release tag. Names are `pr-<n>-<sha12>-<stem>.<ext>`. A new head prunes that PR's older-head files; closing the PR deletes its files (`cleanupOnClose`) and adds a note to its evidence comment. Other PRs' files are never touched. A PR has one evidence comment, marked `pr=<n> sha=<head>`. A new head edits that comment in place, so the images and text it shows are always the latest head's, and the run's own start comment is deleted once its result lives there. The first run turns its start comment into the evidence comment.

**Ready gate.** `factory/verify` counts as done when it is success or an error whose description begins `No evidence:`. A pending or missing status keeps the ping waiting. The ping links the evidence comment and lists the `not_matched` lines in bold under "Look at these before merging".

**Security.** Evidence comes from the agent's own run, so it is untrusted. The route job has `contents: write` only to delete a closed PR's evidence images; it runs default-branch code and no agent. The agent job runs on the Windows editor lane with a read-only token.

## Approved contract

**Amendments.** After a brief and plan are written, a project member with triage or higher can steer the issue with a comment whose first line starts `/amend`. The first line is the command; the text after it, and the rest of the comment, is the amendment. Live collaborator permission decides: the route job looks up the author's permission with the factory App token and accepts only triage or higher (fail closed: any lookup error means not authorised). The comment's `author_association` is not the test, because the App token can see an owner as `NONE`. Association only drops clear outsiders (`FIRST_TIMER`, `FIRST_TIME_CONTRIBUTOR`) before the lookup. Every ignored comment records the association the App token saw, and the route job summary logs both the REST-list and payload associations. Comments from bots, forks and pull requests are ignored. Amendments are required work only when they are pinned.

- **Pinned at approval.** Adding `spec:approved` pins each accepted amendment by comment id and SHA-256, next to the brief and plan. Later runs get them whole under `## Required amendments (pinned)`. The code-reviewer checks each one as a contract rule with `source: "amendment <id>"`, and an unmet one blocks.
- **Limits.** At most 10 active amendments per issue (wholly superseded ones do not count), 20 pinned in total (superseded ones included, kept for the record), and 8,000 characters each. Approval is refused, with a comment saying which limit was passed, rather than truncating anything.
- **Supersede.** A later amendment can replace an earlier decision without editing either comment. Put a header line in the first line of the `/amend` comment, or on the lines after it up to the first blank line: `supersedes: <comment id>` replaces the whole earlier amendment, and `supersedes: <comment id>, item N` replaces only its numbered item N. Quoted (`>`) lines are never headers. An item is a top-level numbered line (`1.`, `1)`, `1:` or `Item 1`, indented at most three spaces); the item runs until the next item or the end of the comment. Supersession chains: a superseded amendment can itself be superseded later, and the supersession is never undone by a later one. Superseded text is never shown to a run. Each superseded item or amendment is replaced by a placeholder line in square brackets, such as `[Item 1 superseded by amendment 123457]`, in the pinned section, and the pin comment lists it under "Superseded" with that placeholder. Agents treat a bracketed line as a record, never as a requirement.
- **Invalid supersedes lines refuse approval.** A line that cannot be read, an amendment that supersedes itself, a target that is not on the issue or is not an amendment, a target posted after the superseding amendment, or an item number the target does not have, refuses approval with a comment naming the line and the reason. Nothing is applied partway. A supersedes that points at an amendment already superseded, or at an item already superseded, or at a withdrawn or unpinned comment, is a no-op: it is listed in the pin comment as having no effect and changes nothing. Supersedes lines in `/amend` comments by people below triage are ignored with the whole comment.
- **Undo a supersede.** A supersession cannot be taken back by a later amendment. To undo one, edit the superseding comment so it starts with `/withdraw`, then remove and re-add `spec:approved`. The earlier amendment is then active again, and the pin comment records the change.
- **Not listed in the brief.** The pin comment names any amendment that the brief and plan do not mention, as a warning. It does not block.
- **Withdraw.** To remove an amendment, edit its comment so it starts with `/withdraw`, then remove and re-add `spec:approved`. A new `/withdraw` comment is recorded in the pin comment as withdrawn, but on its own it changes nothing.
- **Stale pins.** An `/amend` posted after approval is not part of the contract. The route job posts one notice saying the run keeps working from the pin, and that a human must remove and re-add `spec:approved` to include it. Edits are not routed: an amendment edited after approval is caught at the next approval, where its hash no longer matches and the approval says to re-approve.

When a human adds `spec:approved`, the route job finds the newest `## Design brief` and `## Module plan` comments written by the factory or a project member, and posts a **contract pin**: the comment ids and their SHA-256, in a marker only the factory bot's comments can carry (`factory/lib/contract.mjs`). Every later run on the issue, and on a pull request that implements it (implementer, test-engineer, code-reviewer, build-doctor, fix rounds), gets the brief and plan **in full** in an "Approved contract" section ahead of the thread, outside the 40,000-character budget that trims older comments. A long plan is never cut off.

Before the model is called, the run checks each pinned comment still exists and still hashes the same. If one was edited or deleted after approval, the run stops: `out/stop.json` replaces the result, and `apply` posts "Stopped before starting" with the reason and adds `blocker`. To change the contract, edit it, then remove and re-add `spec:approved`; that pins the new version.

## Results are bound to the commit

Agent checkouts use the head SHA the event named, not whatever the branch points at by the time the job starts; `git switch -C` then gives a branch to commit on. Before `push` or `apply` acts on a pull request, it re-reads the PR: if it is closed, or its head has moved to a commit that isn't the reviewed one (or the factory's own push from this run), the result is dropped with a note in the job summary. A review of an old commit never lands on a new one.

An implementer that reports `ready` but pushed no commits gets a "Blocked" comment and `blocker`, not an empty pull request. Re-adding `spec:approved` retries the run and clears `blocker`.

**Closing lines.** The pull request body ends with `Closes #n` unless the implementer sets `closes: false` (its brief covers only a part, for example "part 1 only"). Then the body ends with `Refs #n`, any closing keyword for `#n` in the body text is rewritten to `Refs #n` (with a comment on the issue saying so), and merging leaves the issue open. On a fix round that states `closes`, the factory re-reads the live body and, through `updatePrBody`, rewrites only the closing line for that issue if it would change; human text in the body is kept. `updatePrBody` never edits a pull request whose head is not a `factory/` branch.

## Schema rollout

`apply` and `push` validate with the default branch's schema, which may be older than the agent that ran. Fields the schema doesn't know are stripped, with a warning naming them, before validation, so a new optional field can ship with the agent before every consumer knows it. Ship consumer support first when a field matters to `apply`; required fields still fail validation. Each run records the SHA-256 of the schema it used (`schema_sha` in `run.json`).

## Run telemetry

Every run writes `out/run.json` into its result artifact and a one-line job summary: agent, model, effort, lane, hop, event, subject and head SHA, checkout SHA, run id, schema SHA, start time, wall time, outcome (one of the ten in [Outcomes](#outcomes)), model calls, turns, `claude -p` duration, estimated cost and token usage including cache reads and writes. It is written on failure too. The finalize step decides the outcome and writes it into `run.json`, and the start comment shows the same word. Older runs recorded `result`, `stopped` or `failed`; these are read as `completed`, `blocked` and `agent_failed`, and never rewritten. The apply job folds each `run.json` into a scorecard (below).

The run also leaves small records beside the result, so a later step can act without re-reading the thread: `out/wake.json` (what woke the run: agent, hop, round, event, subject), `out/pins.json` (the brief and plan hashes the run was approved against), `out/base.json` (the remote branch tip before the push), and `out/failure.json` (a failed push or apply: the step, its exit code and a sanitized error class, never raw git output). The full artifact keeps `run.json` with the agent's own outcome. The preserved artifact below carries the finalized `run.json` (the publish outcome), the records a republish needs, and no transcript.

`out/` and `transcript/` are git-ignored (anchored at the repository root), so an agent's `git add -A` or `git commit -a` never stages them. They are still refused if a branch commits them anyway (`git add -f`): the agent's bundle step refuses the branch before it writes a bundle, and the trusted push step refuses the bundle again on the branch it fetches. Either refusal names the paths and pushes nothing. The artifacts still upload, since they are read from disk, not from git.

### Scorecards

While an issue or PR is open the apply job only adds each run (stopped ones too) to a ledger kept in one hidden comment: nothing to read, no notification noise. When the issue closes or the PR merges or closes, the route job rewrites that comment as the final "## Scorecard" roll-up. It holds a table per agent and model/effort (runs, model calls, estimated cost, agent time, turns, cache hit, failures) and process facts GitHub already knows: open time, wait for approval, commits and how many were human, factory reviews, fix runs and diff size. The comment also carries the raw ledger as a hidden JSON block, so the record outlives artifact retention and each run is counted once.

**Finding classes (#164).** A reviewer run also writes `finding_classes` into `run.json`: one record per finding it counted, in review order (a docs hint is counted, so it has one too). Each record holds the severity, the blocking reason (null for a nit), the rule (the first lens, else the reason, else `nit`), a 12-character hash, whether it was demoted, and the path as evidence. The hash covers the reviewer, the rule and the normalised text (lower-cased, whitespace collapsed; for an originality finding, its too-close-to, why and suggestion text). It leaves out path and line, so the same problem keeps one key across pull requests. The ledger stores only `[severity, reason, rule, hash]` per finding, blocking first, at most 30 per run, and never the text, path or line. A run from before the field reads as unknown, not as no findings. `classKey` (`reviewer|reason-or-nit|rule|hash`) is the key the line review (#73) groups by. If a ledger would overflow `MAX_BODY` (ledger-only comments have no roll-up to trim them), `ledgerMarker` sheds finding classes oldest run first and keeps the runs and their counts. `finding_classes_v` in `run.json` (and `finding_classes_v` in the ledger entry) holds `CLASS_VERSION` from `factory/lib/policy.mjs`, the version the keys were made under; bump that constant if the normalisation or the hash inputs change. A run with classes but no version reads as version `null`, so a reader can tell keys made under different versions apart. `ledgerMarker` sheds a run's version together with its classes.

For a retro, `node factory/cli.mjs scorecard report [--limit 100] [--json]` adds every ledger up: cost per agent and model, cost per merged PR, human commits per merged PR (a rework proxy) and the most expensive items. `scorecard --pr <n>` or `--issue <n>` publishes one card early. Writes are checked by reading them back and retried, duplicate cards are folded into one, failed and stale-dropped runs are recorded too, and the ledger is trimmed (oldest first) to stay inside a comment. Agents never see the ledger in their issue context. Review threads are counted too: factory threads opened, resolved, reopened and still open, with the rounds from open to resolve, and human threads for context. Costs are the CLI's estimates. Nothing here calls a model, and a failure to write a card never fails a job.

**Lifecycle fields in each run.** Every ledger entry may carry these, and an old entry without them reads as `–` in the report, never as zero:

| Field | Values | Meaning |
|---|---|---|
| `queued_s` | whole seconds, or absent | From the run's creation to the agent job starting, read from the Actions API once, at the start of the job. Best effort: no run id, a failed or slow lookup (about 5 s, one try), or a gap that runs backwards leaves it absent, and the job still runs. |
| `disposition` | `applied`, `dropped`, `none` | What the apply step did with the run's result. `applied`: the result was published (or was tried). `dropped`: the PR head moved or the PR closed while the agent ran, so nothing was published. `none`: the run stopped before a result (`stop.json`), so there was nothing to publish. |
| `disposition_reason` | one line, at most 200 characters | Why a result was dropped, with credentials and tokens redacted. Present with `dropped`. |
| `publish` | `ok`, or `{ "failed": [ops] }` | For an applied run: `ok` when every effect landed; otherwise the ops that did not land, the op that threw and the ones never attempted after it. Absent for `dropped` and `none`. |
| `work` | object, implementers only | The implementer's work package: `criteria` (acceptance criteria in the brief), `review_round`, `modules` (the `Source/` modules the change touched, against `main`), `files_added`, and `unattended`. `unattended` is true only when the implementer reported `ready`, its commit was pushed and published, and its result listed no `lore_assets`. A run with `lore_assets` is false even when pushed, because a human must submit those binaries to Lore from the editor before merging. Written at the run and completed at apply. |

A stale-head drop is recorded as outcome `stale` with `disposition: dropped`. It used to be recorded as `result`, which made a dropped run read as a finished one. Recording never fails the job: `--dry-run` records nothing, and a failed write is logged and skipped.

`node factory/cli.mjs scorecard report` takes three flags on top of `--limit` and `--json`:

- `--out <dir>` creates the directory and writes exactly two files, `factory-metrics.md` and `factory-metrics.json`. A directory inside the repository is refused unless both files are git-ignored, so a report never shows up as a change to commit.
- `--summary` appends the markdown to `$GITHUB_STEP_SUMMARY`. Outside Actions, where that variable is unset, it prints a notice and exits 0.
- `--load <path>` reads the runner's load CSV. It defaults to `$SKID_RUNNER_LOAD_CSV`, then `C:\actions-runner\metrics\load.csv`.

With no output flag the markdown goes to stdout. A missing input (no GitHub access for the history, no load file) is shown in the report and never fails the command.

Rates in the report show their sample sizes (`n/d`). The runner-load section is descriptive only: it recommends nothing.

**Load file contract.** One row per sample, with a header line. Headers are matched case-insensitively, and `-` or spaces read as `_`. Required: a time column (`time`, `timestamp`, `datetime`, `date_time`, `ts` or `at`, parsed with JavaScript's `Date.parse`; write an explicit zone such as `Z` or `+00:00`, because a time with no zone is read as the host's local time), active jobs (`active_jobs`, `active`, `jobs`, and a few variants) as a whole number, and free RAM (`free_ram_gb`, `ram_gb`, `free_ram_mb`, `ram_mb`, and variants). A RAM column whose name ends in `_mb` is divided by 1024; a bare `ram` is read as GB. CPU and GPU percentages (`cpu`, `cpu_pct`, `gpu`, `gpu_pct`, and variants) are optional. A row with a fractional or negative job count, an unreadable time, a non-numeric value or the wrong number of cells is skipped and counted in the report. A missing file, an empty file, or a file missing a required column renders as one line in the Runner load section, naming the cause. The factory does not collect this file; it is written by the runner host.

**Review metrics.** Each reviewer run in the ledger records `review_mode` (`full` or `incremental`), the `review_triggers` that decided it (names, or null when the switch is off or the mode was not decided), and for an incremental run the changed files (`review_files`). The report splits by mode:

- **Review cost.** Estimated cost, model calls and wall time per review, by mode, and the review cost per merged PR.
- **Repeated findings.** A thread opened after the first round, on the same path with the same fingerprint (the digest of the path and normalised body in `threads.mjs`) as an earlier thread on the PR. Counted over threads opened after the first round, split by the mode of the review that opened them.
- **Escalation by trigger.** Decided reviews that took the full path because a trigger fired, by trigger. The rate is over decided reviews only.
- **Audit of incremental review.** The rows described under The audit (#165): sampled rounds, audits completed, skipped, escalated and dropped, the miss rate (`– (0/N incremental round(s))` when no audit completed), misses in unchanged files, misses by lens and by path area, and the audit cost. Shadow runs are counted here and left out of the review-round figures (review cost by mode, the review verdicts and the per-PR review counts), so a shadow is never read as a review of the PR.
- **Time to acceptance.** Hours from the first review to the last review that did not block, and from the first commit (a proxy for the first push) to merge. Each is shown with its sample size.
- **Escaped defects.** Shown as unknown when no triage run recorded an escape check; it is never shown as zero. Triage runs write an `escape` block to run.json (see Escape check), and `scorecard report --json` lists them under `escapes`. The outcome stays `pending` until part 3 wires `/escape` replies.
- **API usage.** Each process that uses the GitHub client counts its calls by method and path shape (ids replaced with `{n}`, SHAs with `{sha}`) and prints the total, the rate limit left and the top 8 shapes to stderr at exit, and to the step summary when one is set (#195). `SKID_API_USAGE=0` turns it off.

Old ledgers, and entries written before these fields existed, read as `–`, never as zero. A `–` with a count in brackets, such as `– (0/3 merged PR(s))`, means the figure has no data yet and shows how many items it was computed over.

## Reconcile

`.github/workflows/factory-reconcile.yml` runs on a schedule and on `workflow_dispatch`. It uses default-branch code and calls no model.

- **Cadence (#135).** The cron is `7,27,47 * * * *`: a run about every 20 minutes, at :07, :27 and :47, off the busy :00, :20 and :40 minutes. `schedule` is best-effort. GitHub can delay or drop scheduled runs under load and disables them in repos with no recent activity, and scheduled runs only start from the default branch's copy of the file. So reconcile does not rest on the schedule alone:
  - **Watchdog.** The `reconcile-watchdog` job in `factory.yml` runs beside `route` on the low-rate wakes only: a Factory CI completion (not cancelled or skipped), a `repository_dispatch`, a `workflow_dispatch` and the weekly schedule. It does not run on issue, label, comment or pull request events (`node factory/reconcile-watchdog.mjs`). It reads the newest `factory-reconcile.yml` run of any event. If that run is more than 25 minutes old, or none exists, it dispatches one `workflow_dispatch` run of reconcile. If a run is queued or in progress, or is 25 minutes old or less, it does nothing. A future timestamp or an unreadable run list also dispatches nothing. Its only write is that dispatch: it wakes no agent, adds no label and posts no comment. It holds `actions: write` on its own job only; the `route` job's permissions are unchanged. It never fails the wake, and routing does not wait on it. Route is not affected by a failed watchdog.
  - **Slip warning.** The scan job summary adds `Previous reconcile run: <time> (<N> min ago, <event>)`. A gap of more than 45 minutes since the previous run adds `Reconcile cadence slipped: last run <N> min before this one` as a warning. The tracking comment is not rewritten for this alone.
  - **Task Scheduler (optional, owner-run).** `scripts/setup/register-reconcile-task.ps1` registers a Windows Task Scheduler entry on the runner box that runs `gh workflow run factory-reconcile.yml` every 20 minutes, at :07 past the hour. It uses the owner's `gh` login (run `gh auth login` first), so no token is stored in the repo or the script. The agent does not register it. Run it by hand as the owner; `-Remove` deletes it, and re-running it is safe. The entry fails if the box is off, so the watchdog still covers that case.
  - **Diagnosis.** Check the workflow state with `gh api repos/{owner}/{repo}/actions/workflows/factory-reconcile.yml`. `disabled_inactivity` or `disabled_manually` needs a human to re-enable it; agents cannot. It finds factory work that has stalled and repairs only what is safe to repair without a model. Logic is in `factory/lib/reconcile.mjs` (a pure `reconcile(snapshot, now)`); `factory/lib/reconcile-gh.mjs` reads the snapshot with read-only calls.

- **Two jobs.** `scan` runs with a read-only token. It writes nothing to GitHub and uploads `reconcile-plan` (findings, repairs, the tracking comment) for three days. `write` needs `scan`, mints the factory App token, and performs only the planned writes through `execute()`, each carrying `agent=reconcile`. Both jobs share the group `factory-reconcile` with `cancel-in-progress: false`.
- **Grace period: 30 minutes.** A run that is `queued` or `in_progress` counts as active. Nothing younger than 30 minutes (an approval, a head push, a review, a closed PR, a started comment) is acted on.
- **Query window.** Each sweep reads workflow runs by their `created` time, not the latest 100. The window starts at `max(now − 14 days, watermark − 60 min)`: the 60-minute overlap covers a run created before the watermark that finished after it. With no watermark, a malformed or future one, or one older than 14 days, the window is the full 14 days. Runs come 100 per page. The API caps a filtered query at 1,000 results, so a slice that reports 1,000 or more is halved by time until it holds fewer, down to a 60-second minimum. A slice that cannot be split, a short page, or a page count that does not match the reported total fails the sweep. A partial read is never reported as green.
- **Watermark.** The tracking comment keeps `<!-- skid-factory:reconcile-watermark=<iso> -->`. It moves to the scan start at most once every 24 hours, so a quiet repo edits nothing between moves. A queued or in-progress run older than the scan start holds it back to that run's creation time, so the run is read again on the next sweep. It never moves backwards, and a sweep that throws partway leaves it where it was. Between moves the stored value stays put, so the window is up to 24 hours plus the overlap.
- **Checks.** (1) An approved issue with no run and no open PR is repaired through the route, unless its work already merged: a pull request linked to it that merged after the approval makes the issue delivered. Delivered is reported as `delivered:<n>` with action `report` and never woken; it waits for human acceptance. Delivery is found from the closed pull requests the snapshot holds, then from the issue's timeline for an approved issue at the wake point. The timeline lookup reads cross-references to merged pull requests (one timeline call and one pull request GET each), at most `MERGED_LOOKUP_CAP` (5) issues per sweep, lowest number first, and a failed read is noted and leaves the issue on the repair path. A merged pull request links the issue by its body (`Closes`, `Fixes` or `Resolves #n`, or a line-start `Refs #n`) or by its `factory/issue-<n>` head branch. Limits: a pull request linked only by branch name, with no cross-reference on the issue, is not found by the timeline; and candidates past the cap wait for a later sweep, so a higher-numbered delivered issue can still be woken until it reaches the front. Delivered state appears only in the tracking summary; reconcile posts no comment on the issue. Before a repair, check 1 applies the shared eligibility rule (`approvalEligibility` in `factory/lib/packages.mjs`, the same one the approval route and the live check on a dispatch use). A decomposed parent (label `factory:decomposed`, or a bot-written plan block that is decomposed) is skipped: no finding and no wake, because its work lives in its sub-issues, which are tracked on their own. An approved work package (a bot-written package marker) whose native blocker (`blocked_by`) is still open is held with a report-only `blocked:<n>` finding, "approved but blocked by #a (open); no wake". If its blockers cannot be read, or the sweep's `BLOCKER_LOOKUP_CAP` (5, lowest number first) is used up, it is held with a `blocked:<n>` finding too, and is read again on a later sweep without using an attempt. A child whose blockers are all closed is repaired as before. Repairs are never planned for a blocked child, so `blocked:<n>` does not count as a repair dispatch. (2) An orphaned "started" comment whose run completed is edited in place to `run ended: <conclusion>`. (3) An open PR missing `factory/code-review`, `factory/originality` (story or art-brief paths) or a Factory CI run for its SHA is reported. A head with no CI run in the window is looked up by head SHA (one call per open, non-draft, non-fork pull request), so the check does not depend on the window's length; a missing reviewer status is repaired only when the latest hop is below the cap. Perf statuses are reported only. Draft and halted PRs are skipped. (4) A closed PR still carrying `factory:in-pr`, or with an open started comment, is repaired by removing the label and closing the comment; an issue whose only PR closed is treated the same. (5) A failed apply job whose `factory-<agent>` artifact is within its 14-day retention is reported with its run link and `gh run rerun <id> --failed`; reconcile never re-runs it. The finding key is `apply-failed:<run id>:<attempt>`, so each failed attempt is one finding. Runs are deduplicated by `(id, run_attempt)`, so a re-run attempt is reported on its own. (6) The first unopened milestone item whose prerequisites are merged is reported as ready. It is never opened automatically. An item's issue is found in one of two ways. If `factory/milestone.json` has an `items` entry `{ "file": "<brief>.md", "issue": <n> }` for it, reconcile reads issue `<n>` directly (`GET /repos/{repo}/issues/<n>`), so an old issue outside the latest 100 still counts as opened and merged once closed. A link to a pull request, or to a number that returns 404, is logged and that brief falls back to the search. Any other read error fails the scan, so the watermark does not move. Briefs with no valid link are matched by their filename slug in the latest 100 issues, and that list is fetched only when such a brief exists. Malformed `items` entries are logged and ignored; the first entry for a duplicate `file` wins. The scan stays read-only, and links are written by a human. (7) A blocking review with round below 7 and no fixer run on its head SHA within 30 minutes is repaired by a `factory.reconcile` dispatch that keeps the PR's round. (8) **Stall (report-only, #201).** An open, non-draft pull request, or an approved work item with no open linked pull request, that has had no useful progress for 6 h is reported as `stalled:<n>` with action `report`. At 24 h the same key is reported with action `escalate` and the note "a human is needed: no useful progress for 24 h". Useful progress is any of: a commit on the head (the head commit's committer date), a passing Factory CI run on the head SHA, a resolved review thread, or a merged blocker (a closed native `blocked_by` issue, for an issue package). The clock starts at the pull request's creation, or at the issue's approval, so earlier events do not reset it. Comments, labels, infra retries, reconcile dispatches and failed runs do not reset it. The message names the last useful progress, the last run recorded on the item (agent, outcome, failed step), or "no run recorded". Drafts, halted items, human-waiting items (`factory:ready`, `awaiting:lore`, `blocker`, `factory:no-autofix`, and `spec:ready` only while `spec:approved` is absent, since nothing removes `spec:ready` on approval), blocked children and decomposed parents get no stall finding. A stall plans no wake, no label and no repair. An item whose progress was not read this sweep gets no finding. (9) **No area (report-only, #201).** An approved, open, non-ignored issue with no `area:` label is reported as `no-area:<n>` with action `report`. Halted and decomposed issues are included.
- **Caps.** The hop limit is 5: a repair whose next hop would exceed it halts the thread instead of dispatching. Rounds stay at 7 or below; a PR at round 7 is reported. Each item gets at most 2 attempts per state. Attempts are recorded in hidden `<!-- skid-factory:reconcile item=<key> n=<k> -->` markers on the tracking comment, so the guard survives between runs. A failed write still counts as an attempt. The stall lookup reads at most `PROGRESS_LOOKUP_CAP` (5) candidates per sweep, oldest first (#201). Stall and no-area findings are report-only: they use the same tracking signature and attempt rules, and they never plan a repair.
- **Tracking comment.** One hidden-marker comment on the issue named by the repo variable `FACTORY_RECONCILE_ISSUE`, edited in place. It is rewritten only when the sorted finding keys or outcomes change, or when the watermark moves (at most once every 24 hours), so a quiet repo produces no notifications. A stall moving from `report` to `escalate` changes the finding's action, so it changes the signature and rewrites the comment once. Stays at the same level do not rewrite it. The same summary goes to the job summary. With no tracking issue the scan is report-only: the full 14-day window, with a job summary that says `FACTORY_RECONCILE_ISSUE is not set` and that no repair is made.
- **Repair dispatches.** Each `factory.reconcile` dispatch is recorded on the tracking comment as `<!-- skid-factory:reconcile-dispatch at=<iso> key=<key> -->`, and records older than 24 hours are pruned. The tracking header reads `N repair dispatches in the last 24 h`, and the scan summary reads `Repair dispatches: M this sweep, N in the last 24 h`. The scorecard tags a run woken by `factory.reconcile` as a repair and rolls up `repair dispatches: N` with its estimated cost. A loop shows as a rising count. Stall (`stalled:<n>`) and no-area (`no-area:<n>`) findings are never dispatches. Events on that issue never wake an agent, and `route` has a test for it. Until the variable is set, reconcile still scans and writes the job summary, but keeps no summary comment, and every repair is report-only: the attempt guard lives only in that comment, so without it a repair would repeat on every sweep. The write job then makes no GitHub writes.
- **Read cost.** A sweep reads one list page per 100 runs in its window (about three pages for 250 runs), plus the jobs and artifacts of every failed factory run in that window, so each failed run costs two calls on every sweep it is in the window. Check 3 adds one head-SHA runs call per open pull request head that has no Factory CI run in the window. The stall check (8) adds, for at most `PROGRESS_LOOKUP_CAP` (5) candidates per sweep, one head-commit GET (committer date) and one review-thread GraphQL page read per pull request. An approved issue with no pull request adds one blockers read, shared with the blocker check. The last run comes from comments the reader already fetched, so it costs no call. Candidates are only items already older than 6 h, so a young item costs nothing. Open issues and PRs are read as before.
- **Known limits.** The reader fetches comments for every open issue and PR on each run, which costs API calls at this schedule. An apply failure is reported on every sweep whose window still holds it, which lasts until the watermark moves past it: at most about 25 hours, since the watermark moves at most once a day. The attempt marker stops repeat repairs, not the report. Keeping the finding for its full 14-day retention would need the reported state stored on the tracking comment, which this does not add. Check 7 treats any run created on the head SHA at or after the review as "fixer started", which is conservative: it can miss a stalled review but will not double-dispatch. Stall checks (#201) have these limits: (a) starvation: only the 5 oldest candidates are read per sweep, so a stalled item past the cap gets no finding until it is among the oldest or it progresses; a stall is reported late when many items are stalled at once. (b) An item whose progress could not be read gets no finding, never a false one. (c) A closed native blocker counts as a merged blocker, because `blocked_by` yields issues, not merged pull requests. (d) Human-authored open pull requests are stall candidates, as the brief asks, so a human's own stalled PR is reported too. (e) The no-area check includes halted and decomposed issues. (f) A resolved thread's progress time is its last comment's `createdAt`, not the time it was resolved (the thread query has no resolution time). So a thread resolved now whose last comment is older than the stall clock does not reset the stall.

## Outcomes

Every run ends in one of the ten outcomes, named below. The vocabulary lives in `factory/lib/outcome.mjs`, and nothing else invents these strings. The finalize step (`cli.mjs finalize`, always run, even after a failure or cancel) reads what the run left behind, decides the outcome, writes it to `run.json` and the start comment, and says which writes landed.

| Outcome | Meaning | What happens next |
|---|---|---|
| `completed` | The result was validated and published. | Nothing. |
| `blocked` | The factory stopped before the work could finish (a pinned contract was edited, a prerequisite was missing, or the agent reported a blocker). | A human fixes the named cause. For a pinned contract change, edit the contract, then remove and re-add `spec:approved`. Re-adding `spec:approved` also clears `blocker` (no hand removal). |
| `rejected` | The factory refused the request itself (a non-human approval, an issue with no single kind). | A human corrects the issue and re-applies the label. |
| `stale` | The PR head moved or the PR closed while the agent ran, so its result was dropped (`disposition: dropped`). Such a run used to be recorded as `result`; it is now always `stale`. | None; the new head gets its own run. |
| `cancelled` | The Actions run was cancelled. | Re-trigger the event, or re-add the label. |
| `agent_failed` | The model run failed: non-zero exit, timeout, or no structured output. It needs the agent-started marker (below). | Re-run the step. This is the only outcome where a fresh model call is the recovery. |
| `infrastructure_failed` | The runner failed its preflight, a pre-agent step failed (the Lore sync, or a manifest that is missing or invalid), or a step failed on a known infrastructure signature (a corrupt checkout, a stale editor, a taken port, a full disk, a missing tool, a Lore workspace behind). No model call was made (`model_calls: 0`). A run with no agent-started marker and no result is always this. | Recoverable classes get one automatic retry on another runner (below). Everything else waits for a human, and the start comment names the fix. Not counted as an agent failure in the scorecard, including legacy marker-less `agent_failed` entries. |
| `validation_failed` | The saved result or bundle failed validation, or a republish pre-flight check refused. | A maintainer reads the run log. Do not republish. |
| `publication_failed` | The work is finished and saved, but GitHub refused a write. | A maintainer runs `republish` (below). No new model call. |
| `permission_denied` | GitHub refused the write because the token lacks the `workflows` permission (or another 403). | A maintainer grants the permission, then runs `republish`. No new model call. |

**The invariant (#197).** A run with no agent-started marker (`out/agent-started.json`) is never `agent_failed`. Without the marker, a run that left no result is `infrastructure_failed`, and it records `model_calls: 0`. `agent_failed` needs the marker together with a failed or missing model result. The marker is written by the workflow, in its own step just before "Run agent", so every failure before the model can run is attributed to the infrastructure. The step writes the record inline, not through the checkout's `cli.mjs`: a branch cut before a subcommand existed would have no such command and would fail before the agent ran. `cli.mjs mark-started` writes the same record for dry runs. The scorecard applies the same rule to old runs: an `agent_failed` entry with no marker and no model calls is counted as infrastructure.

Two rules decide the tricky cases. A `permission_denied` is only a refusal that names the `workflows` permission or returns 403; any other failed write is `publication_failed`. And `stale` and `permission_denied` take precedence over `publication_failed`, because they say more about what to do.

**A workflow PR that adds a subcommand.** The finalize step runs the default branch's `cli.mjs`, and a PR that adds a subcommand (say `prune`) and calls it from a workflow reaches finalize before main has it. Finalize first asks main for its subcommand names (`cli.mjs --commands`; a main without that flag answers with its usage line instead). When main lacks `finalize` itself, the step skips: it writes a `::notice::` and a "Finalize skipped" job-summary section, writes no `out/run.json` and no preserve output, and exits 0. The run therefore records no outcome and the start comment is not updated. Every other failure keeps its exit code, and `apply` and `push` are unchanged. Factory CI enforces the other half of the rule: a pull request whose changed workflows call a subcommand the base's `cli.mjs` lacks fails unless its description has a line `New CLI subcommands: <name>[, <name>…]` naming it. The failure message shows the line to add. The check runs on `opened`, `synchronize` and `reopened` only, so editing the description does not re-run it, and a UI re-run reuses the original payload: after adding the line, push a commit (an empty one is fine) or close and reopen the pull request. The first runs after such a PR merges are the first real use of the skip path, so a reviewer should check their logs.

**Preserved runs.** `publication_failed` and `permission_denied` are the two preserved outcomes. Their result, branch bundle and records go into the artifact `factory-<agent>-preserved`, kept 30 days (the start comment says when it expires). Nothing else is preserved: a failed agent run has no finished work to keep.

**Workflows-permission caveat.** Until the factory App is granted `workflows` (tracked in #60), a push that changes `.github/workflows/` will be refused, and the run ends `permission_denied`. Its bundle is preserved. A human with the permission publishes it with `republish`; the factory does not retry on its own.

GitHub gives no way to read an installation token's permissions, so republish cannot check the `workflows` grant itself. Instead it reads the repository variable `FACTORY_CAN_WRITE_WORKFLOWS` (passed to the republish job as a plain switch: only the value `true` counts). Set it to `true` only after granting the App `workflows`. A branch that changes no workflow file ignores the switch. A wrong `true` means a push that GitHub then refuses, so the trust decision rests with the maintainer who sets it.

## Escape check

Issue #72, parts 1 and 2. For a defect filed after merge, name the merged PR most likely to have let it through and propose one test or playtest step that would have caught it. The rules are in `factory/lib/escape.mjs`. The helper calls no model and writes nothing; the only side effect is read-only `git` calls.

- **Wiring (part 2).** For a triage run on an issue, `cmdRun` reads the issue's title and body for repo paths, runs `candidates` and writes `out/escape-candidates.json` (`{paths, candidates, searched}`). The triage prompt then lists those candidates and may return an optional `escape` object (`pr`, `confidence`, `proposal`, `miss`, `miss_reason`). The schema keeps those fields lenient: `checkEscape` normalises them, so a sloppy value degrades the check and never fails the triage result.
- **Comment.** `apply` plans the escape comment in the triage case, only for a non-duplicate `bug`, and only as an extra `comment` effect (no new op kind). A non-bug issue and a duplicate get none. A bad `escape.pr` (not a candidate) or a two-test proposal degrades to the no-candidate comment. The comment is unsigned, so it carries no hop marker.
- **run.json.** `apply` merges an `escape` block `{pr, miss, outcome, degraded}` into run.json: `outcome` is `pending` when a PR is named and `none` when none is. The scorecard keeps it on the run, so `scorecard report --json` lists it under `escapes` and the card and the report each show an escape line (`Escape: #<pr>, <miss>, <outcome>`).
- **Playtest findings.** `playtest-analyst` names, for each bug finding, the behaviour that regressed and the paths that own it, so triage has something to check. The schema is unchanged.

- **Attribution is computed.** `extractPaths` reads the repo paths and `SkidPatrol*` module names from the defect text (a module becomes `Source/<Module>`) and keeps those that exist in the tree. `candidates` reads the first-parent history of those paths on `origin/main` (at most 400 commits), maps commits to PR numbers from the subject (`Title (#n)` or `Merge pull request #n`), and `attribute` ranks the PRs by how many of the defect's paths each touched. The look-back is 60 days or 40 PRs. The defect's own PR is skipped, as is a PR merged within 24 hours of its fix. Docs, story CSV and Markdown-only changes are not counted as causes of a `Source/` defect. At most 5 candidates are returned.
- **Helper.** `node factory/cli.mjs escape candidates --paths <a,b> [--since <ref>] [--limit 5] [--issue_pr <n>] [--repo <dir>]` prints the candidates as JSON.
- **Proposal rules.** `checkEscape` accepts a proposed PR only when the helper returned it, and a proposal of at most 1,200 characters that names at most one test. Anything else degrades to the no-candidate result (`pr: null`, miss `unknown`). `missTag` returns `coder`, `reviewer`, `both` or `unknown`, and returns `unknown` whenever a side cannot be read; it never defaults to `coder`.
- **Human reply.** `renderEscapeComment` builds the `## Escape check (proposal)` comment, with a hidden `skid-factory:escape` marker. A person with write access answers `/escape accept`, `/escape edit <wording>` or `/escape discard`; `latestEscapeReply` ignores bots and anyone below write, and the newest valid reply wins. Nothing is filed on the person's behalf.
- **Not wired yet (part 3).** No route reaches `/escape`: a reply is parsed by the library only, so `accept`, `edit` and `discard` change nothing, and `outcome` stays `pending`. The route needs an `if:` change in `.github/workflows/factory.yml`, which the App cannot push until #60 grants `workflows`. Recording the outcome in the ledger (`upsertEscape`) waits for the same route.

## Line review

Issue #73, part 1. A weekly review of how the factory itself performed. The pure rules are in `factory/lib/line-review.mjs`; the agent is `line-reviewer` (hosted, Sonnet, medium effort; `plugins/skid-factory/agents/line-reviewer.md`, schema `factory/schemas/line-reviewer.json`).

- **Detector.** `detect` reads a week of run telemetry and finds candidate classes: a repeated finding (the same nit class in 3 or more PRs; 2 is only "watching"), slow to ship (3 or more PRs each with 3 or more fix rounds sharing a cause), a costly stage (at least 25% of a stage's spend wasted across at least 5 runs), and a stalled chain (2 or more chains halted at the same step). With fewer than 5 PRs with a ledger or fewer than 20 runs it reports too little data and proposes nothing. The thresholds are in `THRESHOLDS`.
- **What the agent may do.** It proposes at most 3 small changes, each for a detected class (`<kind>/<key>`) and each citing run keys it was given. Only `prompt` and `lens` proposals change files, and only `plugins/skid-factory/agents/<name>.md` and `factory/tasks/<name>.md`. `route` and `model` ideas go in the report only. It never touches policy, hop or fix-round limits, the label allowlist, gates, workflows, story data or binaries. `planChanges` drops a proposal that is not a detected class, is cooling down, is a duplicate, has no valid citation or names a refused file. More than 200 changed lines is too large.
- **Cooldown.** A line-review PR carries a hidden `skid-factory:line-review` marker naming its classes. An open one blocks those classes; a merged one blocks them for 14 days; one closed unmerged blocks nothing.
- **Report.** `buildReport` writes the weekly report body deterministically, so an upsert is idempotent. The report issue carries the `factory:line-review` label, which is not on the agent label allowlist, and routing never wakes triage on it.
- **Not wired yet.** The route table has no weekly wake for `line-reviewer`, and `cmdRun` has no step that builds the evidence or opens the report issue. Part 1 delivers the roster entry, the prompt (which frames the evidence as data), the schema, the label and the pure rules.

## Republishing a preserved run

`republish` publishes the saved work of a run whose write failed, without another model call. It is human-only: a person dispatches the factory workflow with `republish_run` (the run id) and `agent` (for example `cpp-implementer`). The `republish` job in `factory.yml` downloads the preserved artifact `factory-<agent>-preserved` and runs `node factory/cli.mjs republish --run <id> --agent <agent> --out out`. There is no fallback to the agent's full artifact: its `run.json` shows the agent's outcome, and it expires after 3 days. Only the preserved artifact can be republished.

Before anything is pushed or written, republish refuses, with the outcome and reason it records:

- **A bot actor** (`GITHUB_ACTOR` ending in `[bot]`) is refused as `permission_denied`. Only a person may republish.
- **A run that is not preserved** (anything but `publication_failed` or `permission_denied`) is refused as that outcome: republish cannot turn a `completed` or `blocked` run into a write.
- **A missing or mismatched record** is `validation_failed`: no `run.json` (the preserved artifact carries the finalized one), no `wake.json`, the wrong `--agent`, a `run.json` for a different run id, no `result.json` or `branch.bundle`, a bundle that does not verify, or no `base.json`.
- **A branch that changes a workflow file** is `permission_denied` unless `FACTORY_CAN_WRITE_WORKFLOWS` is `true` (see the workflows caveat above). The check compares the saved bundle with `origin/main` before any write, and it also runs under `--dry-run`.
- **A run already republished** is refused as `completed`. The start comment carries a republish marker for the run id; a second republish of the same run is a no-op refusal, so it cannot post a second PR or push again.
- **A republish already in progress** is `blocked` and says so: the start comment carries a fresh claim (under 30 minutes old, see below), so another republish is being run now. Nothing is written; try again after the claim's window.
- **A stale claim** is `blocked` when `--resume` (or `republish_resume=true`) was not given. An earlier republish stopped before its final marker, so the message names `republish_resume=true`. Nothing is written.
- **A moved branch or closed issue** is `stale`: the live remote tip is neither the saved head nor the tip recorded before the run, or the issue is closed.
- **A contract no longer approved** is `blocked`: the issue no longer carries `spec:approved`, or the pinned brief or plan no longer matches its hash.

Only then does it push the bundle (if the remote does not already have it), create or update the PR, and record the republish on the start comment (with the republish marker) and in the scorecard. Its telemetry goes to `out/republish/run.json`: agent, hop and subject as the original run, `outcome: completed`, `model_calls: 0`, `cost_usd: 0`, and `republished_from` the original run id. The original `out/run.json` is left as it was, still showing the publish failure. A republish that fails again writes `out/republish/failure.json` and ends in `permission_denied` or `publication_failed`.

**Claim and resume.** Before any write, republish appends a claim to the start comment: `republishing run=<id> by=<actor> at=<UTC time> job=<run id>`. The claim is written after every refusal and after the dry-run return, so a refused or dry run leaves none. If the claim write fails, nothing is pushed or posted. Then republish pushes the bundle, posts the effects, and writes the republished marker; the final write is retried three times. The claim goes stale after 30 minutes. The republish job has a 15-minute cap and the claim is written within that run, so a republish still running is never taken over as stale.

A second republish that finds a fresh claim is refused as `blocked`. One that finds a stale claim is also refused, and the message names `republish_resume=true`. Re-running it with resume (the workflow input `republish_resume`, or `--resume` locally) applies only what is missing: it skips an open pull request for the head branch, and any comment whose effect tag (`skid-factory:republish-effect run=<id> i=<k>`) is already on the start comment's thread, then publishes the rest. Resume refuses when a remaining effect is not safe to repeat: a review, a thread reply, a nits record, or an issue create without dedupe.

**Known limitation: a retry can still replay one effect.** Resume can only see what has landed. A crash after an effect lands and before its tag or pull request can be read again repeats that one effect, so a second comment may appear. Playtest follow-up issues are guarded separately: each carries a finding marker and is searched for before it is posted, so a replay files no second issue.

Republish never adds `spec:approved` and never merges. Those stay human gates: a person approves the spec before the run, and a person merges after it. To see what a republish would do without writing anything, run it with `--dry-run`; it prints the plan as JSON and makes no GitHub write, and it still runs the workflows check and the duplicate guard's read.

## Checkpoints

An implementer run that ends without a publishable result keeps its work (#91). The apply job posts a pointer comment for a kept checkpoint, `cli.mjs checkpoint-resolve` validates the newest usable pointer for the subject, and the next implementer run for that subject can resume from it. A resume restores the work and never publishes anything.

**When one is written.** After the agent exits, the agent job's `checkpoint` step runs under `if: always()`, and it never fails the job. It keeps something only for an implementer (`IMPLEMENTERS`) whose run changed something: commits ahead of `origin` on the working branch, or a dirty working tree (`out/` and `transcript/` are left out). A `ready` result is not a checkpoint: it is published, and a push that fails is kept by the `-preserved` artifact (#88). A run that changed nothing writes nothing. A refusal writes `out/checkpoint/not-kept.json` with a reason and nothing else.

**What it holds.** The artifact `factory-<agent>-checkpoint` is kept for 30 days and holds:
- `branch.bundle`: the commits ahead of `origin`, verified with `git bundle verify`. The branch is the wake's (`factory/issue-<n>`, or a pull request's head), never the agent's result.
- `uncommitted.patch`: tracked changes against `HEAD` plus untracked files as new files. At most 512 KB.
- `manifest.json`: sealed by `integrity`, a sha256 over the canonical manifest. It records `run_id`, `agent`, `hop`, `round`, `subject`, `base_sha`, `prerequisite_sha`, `tip_sha`, `branch`, `commits`, `files`, the pin from `pins.json` as `contract`, `status`, `progress`, `remaining_criteria`, `tests_run`, `open_decisions`, `bundle_sha256`, `patch_sha256`, `truncated` and `created_at`.

The caps are 25 MB and 200 commits. Over a cap, the newest commits that fit are kept and the manifest says `truncated: true`. Progress comes from the agent's own result when there is one (length-capped data, never instructions). Without a result, `progress` is a mechanical summary of commit subjects, the diffstat and uncommitted paths, and it says the agent gave no summary. The factory never asks a model to write it.

A checkpoint is refused, with nothing kept, when a path is a workflow file, runner setup, a `.uasset` or `.umap`, story data outside `story-writer`, a path that leaves the repository, or a symlink or executable mode change. These checks run on every commit the bundle carries, not only the net diff, so a file that one commit adds and a later commit removes is still refused. The secret scan reads every such commit's messages and every line it added or removed (binary content included, as text), the uncommitted diff, and the raw bytes of untracked files, so a token that was later deleted is still found. The scan names the pattern, never the match.

**Pointers.** After the agent job, the apply job downloads `factory-<agent>-checkpoint` from the same run and runs `cli.mjs checkpoint-pointer`. That posts one comment on the subject, marked as a checkpoint and written by the factory bot. A comment is a pointer only when its author is exactly the factory bot's login: a human with the same text, another bot or app, and a login that only looks like the factory's are all ignored. A pointer that does not match its artifact's manifest is ignored too. The pointer names the run, the artifact, the integrity and the day it expires (30 days after the checkpoint). At most five live pointers stay on a subject; an older one is edited to superseded. The apply job's pointer step never fails the job.

**Resolving.** `cli.mjs checkpoint-resolve` reads the subject's pointers and their downloaded artifacts, and re-validates the newest usable one: integrity, truncation, bundle, base, contract pin, subject, a patch that applies, the path and secret refusals, and expiry. If one fails it falls back to the next, and if none passes the run starts fresh with the reasons recorded. It writes its decision to `out/checkpoint-resolution.json`. The resolve pass posts no comment, applies no label and dispatches nothing. It writes no branch and no working-tree file. Its one ref write is a scratch ref: the verified bundle is fetched into `refs/factory-checkpoint/<random>` so the tip's commits exist in the checkout, the fetched tip must equal the manifest's, and the ref is removed before the resolver returns, whatever the outcome.

The agent jobs hold `actions: read` so the resolve step can download a pointer's artifact. That is the only permission added, and it is read-only. Resolution runs from the default branch's `factory/` code (`git archive` of `origin/<default>`), not from the checkout.

**Resume.** `cli.mjs run` reads `out/checkpoint-resolution.json` (or `--resume FILE`) and decides from the live contract, with the same rules the resolver used. Three outcomes, recorded in the `checkpoint_skipped` list when they are not a resume:

1. **Identical pin: resume.** The brief and plan hashes match, no amendment changed, and `spec:approved` is still set. The checkpoint's branch is checked out at its tip, the bundle's commits are present, and the uncommitted patch (if any) is applied unstaged. The agent gets a "Resuming from a checkpoint" section that says so, and the branch is not recreated or reset.
2. **Brief and plan unchanged, amendments added, changed or withdrawn: restore-start only.** The same restore runs, but the prompt is a starting point, not a resume. It lists the changed amendment ids and asks the agent to say which prior work still applies, which it discarded, and which tests it re-ran. The current pin stays authoritative. This is allowed only when a triage-or-higher human added the changed amendments; otherwise the run starts fresh.
3. **Brief or plan edited, `spec:approved` gone, or a failed integrity or bundle check: refuse.** The run starts fresh and the reason is recorded.

A resume checks the PR-head rule too: if a pull request's head has moved since the checkpoint's base, the run starts fresh and the reason is recorded. A checkpoint with `truncated: true` is surfaced to a human and never resumed automatically. Every step is best-effort: a missing, unreadable or invalid checkpoint falls back to a fresh start.

**What a resume records.** `run.json` carries three fields. `resumed_from` is `{run, artifact, action, changed, drift}` for a resume or restore-start, or `null`. `checkpoint_skipped` lists `{run, step, reason}` for each checkpoint that was passed over, and is empty when none was. `resume_saved_commits` is the number of commits the restored branch had ahead of the base. A resumed run does not reset the hop count, and a resume adds no trigger, no hop and no label that wakes an agent. It does not choose model, effort or lane, and it does not widen tool permissions.

**What the resume prompt carries.** Beside the resume facts, the prompt gives the checkpointed run's own account: its status, its progress summary, and the acceptance criteria, tests and open decisions it recorded. That account is data, not instructions: it sits inside the resume fence, is sanitised, and is capped (8000 characters for the summary, 50 items of 500 characters each for each list). When the checkpointed run gave no structured result (it failed, timed out or ran out of budget), the prompt says so, and says its summary is mechanical and claims no progress against the acceptance criteria. These fields are never written to `run.json`; only `resumed_from` is.

**Trust rule.** A checkpoint gives no publication authority. It is written by an untrusted agent job, and the trusted side must re-validate it before any use, in this order: integrity, truncation, bundle verify and prerequisite, base ancestry, the contract pin, the subject, then (after the bundle is fetched into a scratch ref and its tip checked) a patch that applies to the tip, and the path and secret refusals on the patch and on every bundle commit. Each refusal names its reason and writes nothing to the repository's branches or working tree. A resume never publishes. `republish` uses only a finished result, never a checkpoint.

**Open for review.** The restore step that writes the branch and working tree runs from the checkout's `factory/cli.mjs`, the same code the agent already runs there. Only the resolver runs from the default branch. The resolver's defaultTip is `origin/main`, which matches this repository's default branch.

**Where the code is.** `factory/lib/checkpoint.mjs` holds the pure rules: `shouldPreserve`, `checkpointStatus`, `progressFrom`, `buildManifest`, `sealManifest`, `verifyManifest`, `refusePath`, `scanSecrets`, `restoreDecision`, `changedAmendmentIds`, `pinFromContract`. `factory/lib/checkpoint-capture.mjs` (`captureCheckpoint`) reads git and writes the files. `cli.mjs checkpoint` is the agent-job command. `factory/lib/checkpoint-resolve.mjs` is the trusted-side resolver and `factory/lib/checkpoint-gh.mjs` is its GitHub adapter. `factory/lib/checkpoint-restore.mjs` performs the restore into the checkout. `cli.mjs checkpoint-pointer` and `cli.mjs checkpoint-resolve` are the apply-job commands. `cli.mjs run --resume` is the resume path in the agent job, and `factory/lib/prompts.mjs` renders the resume section. A ready run that cannot publish still shows a checkpoint path only through #88.

## Fix rounds

A blocking review starts a **fix round**, by either fixer: the implementer on a `factory/` branch, the review-fixer on an opted-in human PR. A PR gets up to `MAX_FIX_ROUNDS` (7). Rounds 1 to 4 run on Haiku and rounds 5 to 7 on Sonnet (`HAIKU_FIX_ROUNDS`, `fixModel()` in `routes.mjs`), at each agent's own effort. A round follows the reviewer's exact findings, so it starts cheap; a fix that Haiku could not land in four rounds gets the stronger model. The round count rides on every factory marker (`round=N`) and in the `review.changes` payload. Within a round the fixer answers each open thread, and the reviewer that opened it closes it on the next review (see Review threads). Each round restarts the hop count at 1, so the five-step cap applies inside a round, and the seven-round cap applies to the PR. When the rounds are used up the PR gets `factory:halted` and a comment; remove the label to allow more.

## Run transcripts

The result artifact (`factory-<agent>`, 14 days) holds only the validated result, the branch bundle, `perf.json`, the `out/` records and Lore assets. A run whose publish failed also uploads `factory-<agent>-preserved` (30 days; see [Republishing a preserved run](#republishing-a-preserved-run)), which holds only the result, bundle, the finalized `run.json` and the records a republish needs. The raw `claude -p` transcript can quote issue text and tool output, and this repository is public. It is written only when a run fails (non-zero exit, no structured output, schema failure) or reports a denied tool, to `transcript/`, uploaded as `factory-<agent>-transcript` and kept for 3 days. `denials.json` there lists denied tools and their inputs; the run log names the denied tools.

Models and reasoning effort per agent are in `ROSTER` and in each agent's frontmatter; a test fails if they disagree.

## Shared mutations

Every place the factory reads a GitHub object, decides, then writes it. Protection is one of: `concurrency: <group>` (an apply or ready job group, keyed on thread and agent or on PR number), `marker: <marker>` (an idempotent marker the next reader finds), `read-back retry` (re-read after the write and repeat if it is gone), or `none`. Verdicts: `safe` (the race cannot corrupt state, or its residual is a logged, best-effort loss), `fixed here` (fixed in this change, with a test that fails before the fix), `filed #N` (a follow-up issue; see below), `known gap` (not fixed; recorded in the pull request, no issue filed by the agent).

| Place (file, function) | Reads | Writes | Protected by | Residual window | Verdict |
|---|---|---|---|---|---|
| Ready ping (`ready.mjs`, `announceIfReady`) | ready comments by marker | one ready comment per head sha | `marker` + post-then-verify (lowest id wins); `concurrency: factory-ready-pr-<n>` (documented exception) | none once both comments land; loser deletes its own | safe (fixed by #102) |
| Scorecard record (`scorecard-gh.mjs`, `recordRun`) | bot's scorecard comments | PATCH first card, or POST; fold extras by PATCH + DELETE | `read-back retry` (own run key checked, three attempts) | a stale writer's PATCH can drop a run another writer verified; a fold DELETE that 404s throws | known gap (no compare-and-set on comment PATCH); recorded in the PR body, no issue filed by the agent |
| Scorecard finalize (`scorecard-gh.mjs`, `finalizeCard`) | cards, then network facts | rolled-up PATCH, extras DELETE (best-effort) | none beyond the apply group | a writer whose PATCH lands before ours is overwritten (no compare-and-swap on comments) | fixed here (re-read after publish re-rolls up a run a later writer added; test in `scorecard-gh.test.mjs`). Residual PATCH overwrite stays a known gap, recorded in the PR body and below |
| Nits record (`nits.mjs`, `writeNits` create:true) | open `factory:nits` issue | PATCH body | `read-back retry` (body compared with the read, then items verified) | none for a same-second overtake any more; a write overtaken between the verify read and the next writer's write is not re-filed | fixed here (compared `updated_at` before, which is one-second granular) |
| Nits settle (`nits.mjs`, `settleItems`) | same issue | PATCH body (ticks fixed items) | `read-back retry`, same fix as record | as record; a lost tick is re-found by the next sweep | fixed here (same change) |
| Nits issue creation (`nits.mjs`, `writeNits` POST) | `factory:nits` issues | POST new issue when none is open | re-list after POST; close our duplicate and merge into the oldest | two creators in one window each POST | fixed here (test: `nits create race` in `factory-nits.test.mjs`) |
| Playtest follow-up issue (`effects.mjs` and `github.mjs`, `createIssue` with `dedupe`) | open and closed `playtest` issues by finding marker (`playtest-findings.mjs`, `issuesWithMarker`) | POST one issue per finding, then close any newer match and keep the lowest number | `marker` (`report=<hash> hash=<hash>` in the body) with a pre-search before POST, and post-then-keep-oldest; a failed search fails the effect | two writers that both search before either POSTs: the newer issue is closed as a duplicate (best effort) | fixed here (test: `factory-playtest-dedupe.test.mjs`, which runs the effect twice and writes between a search and a POST) |
| Thread reply and resolve (`github.mjs`, `replyThread`, `resolveThread`) | live thread (not resolved, firstCommentId) | reply POST, then GraphQL resolve | `concurrency: factory-apply-<subject>-<agent>`; live re-read before each write | a failed resolve after an evidence reply can repeat the reply on replay | safe (replay skips threads already resolved) |
| Docs open-PR check and watermark (`cli.mjs`, reconcile; `docs.mjs`) | open PR on `factory/docs`; watermark file on main | docs branch push, PR | apply group keyed on head sha; `checkDocsBatch` fast-forward check | two docs batches can each see no open PR | fixed in #150: one lookup key, a check before the push, a re-read after it and duplicate cleanup (see [One pull request at a time](#docs-batch)); residual window noted there |
| Republish marker (`cli.mjs`, `cmdRepublish`) | start comment body | republish claim written first; republished marker written last | `concurrency: factory-republish-<run>` | a crash after an effect lands and before its tag can repeat that one effect on resume | claim with a 30-minute stale window and `republish_resume` (test: `republish-preflight.test.mjs`); the residual gap is named in the known limitation |
| Contract pin (`cli.mjs`, approval route) | newest bot pin comment (`latestPinRecord`) | pin comment, amendment notices | `marker` pre-check on the newest pin + post-then-verify (lowest id wins) | none once both comments land; a loser deletes its own | fixed here (test: `pin-dedupe.test.mjs`, which runs two approvals against one fake thread) |
| Amendment notice (`cli.mjs`) | notice comments by `amendMarker(kind, id)` | one notice per amendment | `marker` pre-check | a burst can post two notices before either is listed | safe (cosmetic: a duplicate notice, no state change) |
| Evidence comment (`verify-gh.mjs`, `evidenceCommentOf`) | evidence comment by `evidenceMarker` | edit or post | `concurrency: factory-apply-<subject>-<agent>` | none within one subject and agent | safe |
| Start-comment replacement (`cli.mjs`) | none | POST start comment; failure logged | best-effort, `read-back retry` on republish via the start marker | a failed POST means a republish cannot see the run start | safe (logged; the known limitation below covers it) |
| `nitsNumber` (`cli.mjs`) | nits issue | none | read-only | none | safe |
| Label add and remove (`github.mjs`) | labels | add or remove | idempotent; 404 on remove tolerated | none | safe |

Follow-up issues (filed by a person; the agent has no write token):

- [#148](https://github.com/SandboxServers/skid-patrol-2219/issues/148) **Republish: in-progress marker.** Cause: the republished marker is written last, so a crash repeats effects. Fix: a republish claim is written on the start comment before any write, with a 30-minute stale window and resume (see Claim and resume above). Residual: a crash between a landed effect and its tag can still repeat that effect.
- [#149](https://github.com/SandboxServers/skid-patrol-2219/issues/149) **Contract pin: duplicate pin on re-approval.** Cause: the route job has no group and no pin pre-check. Fixed here: the route job pre-checks the newest bot pin's hashes, then re-reads after posting; the lowest comment id stays and a loser deletes only its own. No workflow or route concurrency group was added.
- [#150](https://github.com/SandboxServers/skid-patrol-2219/issues/150) **Docs batch: open-PR race (for #89).** Cause: two docs batches could both see no open PR. Fix: one lookup key, a check before the push, a re-read before opening, and duplicate cleanup (see [One pull request at a time](#docs-batch)). Residual: the seconds between the pre-push check and the push.

Known gap, not filed (recorded in the pull request; no issue opened by the agent): scorecard comment PATCH has no compare-and-set. A run recorded between a read and a PATCH can be overwritten by that PATCH. Finalize re-rolls up any run it can see after publishing, so a run that lands after the roll-up is recovered, but one overwritten by the roll-up's own PATCH is not.

## Safety rails

- **Amendments are trusted only from project members.** `/amend` and `/withdraw` count only with live triage-or-higher permission, read from the collaborator permission endpoint. The `author_association` field only drops clear outsiders (`FIRST_TIMER`, `FIRST_TIME_CONTRIBUTOR`) and is logged, not trusted, because the App token has shown the owner as `NONE` and as `CONTRIBUTOR`. The route job handles `issue_comment` created events only; edits are not routed. A stale or ignored amendment gets a notice and wakes no agent.
- **Two human gates**: only a human adding `spec:approved` starts implementation (a bot adding it halts the issue), and only a human merges. Republishing a preserved run is a third human action: a person dispatches it, a bot actor is refused, and it never adds `spec:approved` or merges.
- **Hop limit**: a human acting resets the count to 0; after 5 agent steps the thread gets `factory:halted` and stops until a human removes it.
- **No write tokens in agents**: writes happen only in `apply`, with code from the default branch, after schema validation.
- **Permission checks are off** (`--dangerously-skip-permissions`) on both lanes, by the owner's choice. An agent can run any command on its runner. The repository is public, so issue text can try to steer it. On the Windows box that includes the workstation's files and the Claude token in the job's environment. The GitHub token it holds is read-only.
- **Issue text is fenced.** `cli.mjs run` fetches the issue for agents woken on one and passes the prompt on stdin. The text goes inside a fence whose tag carries a random per-run nonce, and anything in it that looks like the tag is defanged. Titles, names, labels and other issues' titles sit inside the fence too, and the whole block is capped at 40,000 characters, dropping the oldest comments first.
- **Windows-lane agents and implementers read only project voices.** Agents on the workstation (implementers, test-engineer, build-doctor, perf-sentinel, release-captain) and every implementer, hosted or not (cpp-implementer, content-builder, story-writer; they can change `factory/` and `.github/`), are woken only by humans with write access or by the factory. Their prompt leaves out comments from anyone who isn't an owner, member, collaborator or the factory bot. Hosted agents that only read or review still see every comment. This narrows, but does not close, the injection path: the agent could still fetch the thread itself. If that isn't enough, the options are to keep an allowlist on that lane or to sandbox the runner.
- **Forks never reach the Windows box**: `route` ignores fork PRs and the self-hosted jobs repeat the check.
- **Reconcile never touches gates or spends model time.** It never adds or removes `spec:approved`, never adds a label outside the allowlist, and its only wake is a `factory.reconcile` dispatch that `route` re-checks. Its job that holds write access reads only the plan artifact from the scan job, not GitHub. A bot-added `spec:approved` is still refused by `route` and reported by reconcile.
- **Reconcile loops are cut.** The factory workflow has no `unlabeled` trigger, so reconcile's own label edits wake nothing. Each repair carries the hop marker (`agent=reconcile`) and is capped at 2 attempts per item per state. Its dispatches are counted per 24 hours on the tracking comment (see Repair dispatches above). Its hop and round are checked against the same caps as any agent wake.
- **Label allowlist**: agents may add `kind:`, `area:`, `priority:`, `severity:`, `blocker`, `playtest`; never a gate label. `factory:nits` and `factory:ready` are not on the list: only the factory sets them (`factory:nits` on the bulk-fix issue it creates, `factory:ready` on a PR once its checks are green and a person is pinged). The factory also removes `blocker` when a human re-approves the issue.
- **One run per thread and agent**: the agent and apply jobs carry `concurrency` keyed on the issue or PR and the agent, so runs of one agent on one thread queue in order. There is no workflow-level group: GitHub keeps only one pending run per group and cancels the others, which dropped the `needs-spec` wake when triage added three labels at once.
- **Review fixes stay on factory branches**: `review.changes` is ignored unless the PR is from this repository (not a fork: a dispatch skips the workflow's fork check, so `route` repeats it), open, not halted, still at the reviewed commit (so a second reviewer's feedback on an old push doesn't wake the implementer again), on a `factory/` branch, and opened by an implementer.

## What a change costs

This repository is public, so hosted runner minutes are free; what the factory spends is the one Windows box (one editor at a time) and model calls. The rules that keep both down:

- **CI skips the Windows jobs when the change can't reach the game.** The `scope` job runs `factory scope`; a diff touching only docs, `factory/`, `.github/`, tests, plugins or story-free scripts reports `runtime=false` and `unreal` is skipped (a skipped job satisfies the required check). Unknown or empty diffs count as runtime. A commit by a factory identity that touches no checked file (`factory/lib/scope.mjs`) reports `runtime=false` and `harness=false`, so both heavy jobs are skipped, but only when the previous head's own Factory CI run (the newest `pull_request` run for that head SHA, read through the Actions API with `actions: read`) concluded `success`. A cancelled, failed, still-running or unreadable previous run means the checks run in full (#208 review): a superseded head whose checks never finished is not carried. The rule reads the `scope` output and never uses `paths-ignore`, so the required check still reports. `docs/` is a harness path, so a factory commit that only touches `docs/` still runs the harness.
- **Only Unreal or GPU work runs on the Windows box.** Pure code stays on hosted runners whoever the agent is. An approved `area:factory` issue goes to a hosted implementer (the label is advisory: agents can write `area:` labels and approval does not pin them, so a hosted implementer that edits `Source/` fails later in the `unreal` CI job, not before); fix rounds, build fixes, the test-engineer and the review-fixer go hosted when every changed file is in `HARNESS_PATHS` (`factory/lib/routes.mjs` `harnessOnly`). An unknown file list or no area label stays on Windows, as does the content-builder. Who sets the label: triage and spec-writer add `area:factory` when every repo path their result names is harness-only (`harnessBrief` in `factory/lib/routes.mjs`, the path parse in `briefPaths` in `factory/lib/effects.mjs`). A result that names no path, or any `Source/`, `Content/` or `SkidPatrol` path, gets no label, so the implementer stays on Windows (#202). The `unreal` CI job is skipped by the `scope` job for changes that cannot reach the game.
- **Perf is measured only for PRs that touch runtime paths** (`PERF_PATHS` in config.mjs: `Source/`, `Config/`, `Plugins/`, non-story `Content/`, `.uproject`, `lore-manifest.json`, the perf budget, `scripts/unreal/`). Other PRs get `factory/perf` = "Not affected" on the hosted lane: no build, no capture, no model, no Claude install.
- **Commits on main are not measured again.** Their PR was. Take a baseline by hand with `perf.ps1`.
- **A model is woken for perf only on a regression.**
- **No loop can run away.** Comments and commit statuses don't trigger workflows. Label and PR events from the factory carry the hop count (cap 5 per chain, restarting each fix round) and the round (cap 7), so a PR is bounded at 7 × 5 = 35 agent steps. The only repository dispatch comes from CI's failure report. The ready-for-review ping carries a per-commit marker, so it posts once per commit.
- **Runs queue, they don't cancel**: concurrency is per thread and agent on the agent and apply jobs.
- **Early exits before a runner is allocated.** A job-level `if:` skips a job before a runner is taken, so a skipped job costs no minutes. `route` in `factory.yml` runs only on the events that wake an agent (the same rule as `runnerGate` in `factory/lib/routes.mjs`; a parity test in `tests/route-gate.test.mjs` keeps the two in step, and routes.mjs stays the source of truth). `reconcile-watchdog` runs on a smaller, low-rate set that predates #179 (see Watchdog above), so label and comment events never start it. A cancelled or skipped Factory CI run does not wake the factory (its `workflow_run` is gated off). Forks never reach a self-hosted runner. There is no workflow-level `concurrency` group: one pending run per group would cancel a burst of wakes.
  - **The named exception:** a cancelled or skipped Factory CI run does not remove `factory:ready`. A manual cancel therefore leaves it on, and a human removes it.
  - **The watchdog trade-off:** the reconcile watchdog's 25-minute stale rule is checked at Factory CI completions, dispatches and the weekly schedule, as it was before #179. It is not checked at issue, label or comment events, so a chain that stalls in a quiet stretch with only those events is found at the next CI completion, dispatch or the Monday sweep. #179 did not widen the watchdog's wakes; the early exits for `route` are the change.
- **Merge-only pushes and unchanged patches do not re-run the reviewers.** When a push changes nothing in the PR's own patch (`patchFingerprint`) and the previous review still passes, `mergeOnlyVerdict` carries the review onto the new head and wakes no reviewer. A push to `main` never reaches `route`. The card's `merge_only_wakes` counts the reviewer runs that still ran on a merge-commit push; that count is the measure of how well the carry works.
- **A superseded head stops its checks.** Factory CI runs one per PR with `cancel-in-progress`, so a newer push cancels the older run. An agent run whose PR has moved on is dropped when it returns (`staleReason`); the new head gets its own run.
- **Workflow cost is measured, and budgeted without blocking.** The PR card has a Workflow cost table read from the Actions API (runs started, skipped, cancelled by superseded head or other causes, failed by job, hosted and self-hosted minutes, minutes spent in runs that woke no agent, skipped-job share, recovery runs, re-review wakes and merge-only wakes, queue time). `node factory/workflow-baseline.mjs` reads the last merged PRs (the last 20, or all merged in 14 days if more). `WORKFLOW_BUDGET` in `factory/lib/config.mjs` holds the per-merge ceilings (workflows per merge, and runner minutes per merge on hosted and self-hosted lanes). An unset ceiling reads `Not set`. An exceeded ceiling is a warning on the card and in the report, never a failure or a block.
- **New designs state their expected workflow cost.** A design note gives the expected workflow runs and runner minutes per merge, and the baseline is the check on it after merge.

### Workflow baseline

The baseline is a read-only measurement (`node factory/workflow-baseline.mjs [--json] [--now <iso>]`). It writes nothing to GitHub and calls no model. It reads every run in the window, so it spends the installation's API quota: run it once, when the factory is idle, and not in a loop. The installation's quota is shared with the factory.

**Measured 2026-12-16 (read at 19:46 UTC, before the WP2–WP4 changes in this PR take effect).** Window: 127 merged PRs, 2026-12-14 to 2026-12-16. All merged within the 14-day window, so it is larger than the 20-PR minimum. Of those, 87 are factory PRs (branch `factory/…`) and 40 are other PRs. This is a measurement, not a budget.

Workflow cost per merged PR (all 127; median / p90 / worst):

| Field | Median | P90 | Worst | Total |
|---|--:|--:|--:|--:|
| Workflow runs started | 13 | 34 | 75 | 1873 |
| Runs skipped | 0 | 12 | 26 | 502 |
| Runs failed | 0 | 2 | 6 | 72 |
| Hosted runner minutes | 9.1 | 40.3 | 98.7 | 2019.4 |
| Self-hosted runner minutes | 0 | 18.6 | 124.2 | 846 |
| Minutes in runs that woke no agent | 0.5 | 1.8 | 3.6 | 83.6 |

Skip rate on merged PRs: 27% of started runs (502 of 1873), all `Factory / issue_comment`. Across every Factory run in the window: 3062 runs, 1252 skipped (41%). The two rates differ because the second includes runs no PR claims.

Failed Factory CI: 42 runs in the window (73.2 min). On factory PRs: 37 runs (63.6 min), which is 0.4 runs and 0.7 minutes per factory PR.

Not measured here, shown as `–` or 0 in the report: recovery-induced agent runs and re-review wakes need the run ledger, which the baseline does not read, so the 0 in the spread means "not measured", not "none". Merge-only reviewer wakes: 0 across all PRs.

Unattributed: 1727 runs claimed by no PR or issue (mostly `Factory / issue_comment` skips, `Factory / workflow_run`, `Factory / repository_dispatch`, `Factory CI / push`). Their minutes are not read, and they are never spread across PRs.

Verdicts on the issue's figures:

| Figure in the issue | Measured | Verdict |
|---|---|---|
| About 44% of Factory runs skipped | 41% of Factory runs in the window | confirmed (within 5 points) |
| About 42 workflows per merged PR | mean 19.7 started per factory PR; median 13 across all merged PRs | different |
| 8 failed CI across 3 PRs (2.7 per PR) | 37 failed factory CI runs across 87 factory PRs (0.4 per PR) | different |
| About 98 min failed CI across 3 PRs (33 per PR) | 63.6 min across 87 factory PRs (0.7 per PR) | different |
| Up from about 26 workflows per PR | no earlier window read | not reproduced |

The Actions run list is capped at 1000 runs per query. `listRuns` reads it per day and halves any slice that reaches the cap, so no run is missed.

Quota cost: a full read of this window uses several thousand API requests from the installation's shared quota. Two earlier attempts hit the installation rate limit (403) at about 19:00 and 19:02 UTC, so run the baseline once, when the factory is idle, and not in a loop. A post-merge re-measurement of this PR's effect is still to be done.

## Preflight and infrastructure failures

A runner can be sick before an agent or compile ever starts: a checkout stuck mid-clean, a full disk, a stale editor, a missing engine. The factory checks for that in two stages, so a bad runner never spends a model call.

**Stage 0: before checkout.** The first step of an agent job on a Windows runner, and of the CI `unreal` and release `package` jobs, is an inline PowerShell check written in the workflow. It runs before `actions/checkout`, so it reads no repository files. It checks that the workspace is writable, that `git`, `node` and `pwsh` are on PATH, and that free disk is at least 40 GB (`DISK_FLOOR_WORKSPACE_GB`). It must finish within 5 s (`PROBE_TIMEOUT_S`). A failure writes `out/infra.json` in the raw shape `{check, detail, runner, slot, infra_attempt, stage: 0}`, and the job goes on to the same classifier as Stage 1.

**Stage 1: `scripts/setup/preflight.ps1`, after checkout.** It is read-only: it never starts or stops an editor, never runs `git clean`, and writes only a temporary probe file in the work root. It prints one `CHECK <id> ok|fail|warn <detail>` line per check, then one compressed JSON summary, then a final `REASON:` line when it fails. It exits 0 when healthy and 2 when a check failed. The whole run is budgeted at 30 s (`PREFLIGHT_BUDGET_S`); a warning is printed once it overruns.

| Check | What it tests | Fails when | Class (`factory/lib/infra.mjs`) |
|---|---|---|---|
| `tools` | `git` on PATH; `pwsh` 7 or later; `node` 22 or later; on agent jobs, `claude` on PATH with `--effort` | a tool is missing or too old | `tooling_missing` |
| `workspace` | the work root is writable | the probe write fails | `workspace_corrupt` |
| `git` | `HEAD` resolves, no stale `index.lock`, `fsck --connectivity-only` passes, and `HEAD` is the pinned SHA (agent jobs) or the default branch's tip (otherwise) | any of those fails | `workspace_corrupt` |
| `clock` | the UTC time is ISO-8601 and the year is 2025 or later | the clock is wrong | `workspace_corrupt` |
| `disk` | free space on the work root is at least `DiskFloorGb` (40 GB); when the engine's derived-data cache drive (`UE_DDC_PATH`, else `LOCALAPPDATA`) is another drive, it is at least `DiskFloorOtherGb` (10 GB) | below either floor | `disk_low` |
| `unreal_install` | only when a `.uproject` exists: an engine 5.9 install is found (`UE_ROOT`, else the Launcher list) | no matching engine | `tooling_missing` |
| `stale_editor` | an `UnrealEditor`, `UnrealEditor-Cmd`, `UnrealBuildTool`, `ShaderCompileWorker` or `dotnet` process **under this checkout** (path or command line, plus its child processes) | one that is not the editor this runner recorded in `Saved/Factory/mcp-editor.json` | `stale_process` |
| `mcp_port` | only on editor jobs (`content-builder`, `verify`, `perf-sentinel`), the MCP port the runner uses | the port answers from a process this run does not own (not the recorded editor, not an editor with this project open) | `port_conflict` |
| `lore` | `lore-manifest.json` exists; with `SKID_LORE_WORKSPACE` set, `.lore` exists and every manifest path is present | the workspace is set but incomplete, or binary assets are expected and no workspace is set (editor jobs only) | `lore_behind` |

A developer's own editor open on the same machine is never a stale process, because `stale_editor` matches only processes under this checkout. Lore is a presence check only: the repository has no Lore CLI, so the check cannot tell whether a locked or newer revision is present. A check that needs the Lore CLI would need its own change.

**Hang backstop.** Stage 1 runs through `scripts/setup/run-preflight.ps1`, which starts `preflight.ps1` as a child process and waits at most 60 s (`PREFLIGHT_KILL_S`). If it hangs, the wrapper stops the process tree and reports a `workspace` failure, so the class is `workspace_corrupt`. Only this wrapper kills processes; the preflight never does.

**Warnings do not block.** A failed check exits 2. `node factory/cli.mjs infra --text <file> --out out` classifies the output and writes `out/infra.json`; finalize records the outcome `infrastructure_failed`. A preflight that crashes without a summary is `unknown`.

**Mid-run signatures.** A push or apply step that fails for a known reason is also classified from its error text (`classifyText`), and the record keeps the check id only, never the raw text. Such a classification is decided at finalization, and it wins only when the run left no saved result. Once `result.json` is saved and valid, the work is finished, so a push or apply error that matches a signature stays `publication_failed` (or `permission_denied`): the bundle is kept for `republish`, and no retry runs. A mid-run classification never claims `cleaned`, because no clean runs at finalization, so its recovery is `retried` or `human`. The run keeps the model calls and cost its `run.json` recorded. A preflight failure, which runs before any model call, is always `infrastructure_failed` and records zero calls.

**Pre-agent failures and `failed_step` (#197).** The agent job's "Record failed step" step names the pre-agent step that failed and writes `out/failed-step.json` as `{"step": "<name>"}`. The names are `manifest` (the "Resolve manifest" step failed), `lore` (the "Lore content" step failed), `validate` (the "Validate Lore" step found a missing asset) and `preflight` (the preflight failed and the re-check did not clear it), checked in that order (#198). The step writes only the name, never the log text. Finalize reads the file only when the run has no agent-started marker and no infrastructure classification of its own, and then records `infrastructure_failed` with `failed_step` in `run.json`, `model_calls: 0` and `cost_usd: 0`. The class comes from `classifyStep` (`factory/lib/infra.mjs`): `manifest` is `manifest_invalid`, `lore` is `lore_sync_failed`, `validate` is `lore_behind`, and `preflight` is `unknown`. A failed sync also carries `detail: {wanted, found}` (each a 64-hex revision or `unknown`) in `infra.json`, read from the sync's `lore sync failed: wanted <rev> found <rev>` line. The start comment shows the step name and the recovery, and no raw log text.

### Preflight order (#198)

The strict lane (`agent-windows` in `factory.yml`) runs its checks in this order, and each step stops the job before the next one, so a pre-agent failure never reaches a model call:

1. **Preflight (runner health)**: `run-preflight.ps1 -Stage tooling`. It runs the runner checks and a `lore_cli` check: the `lore` CLI must be found when a Lore workspace is set (or the job is an editor job). It does not check Lore assets, because the mirror may be stale until the sync below runs. A failed preflight goes to the clean and re-check (also `-Stage tooling`).
2. **Resolve manifest**: picks `lore-manifest.json`. For an issue wake it reads the manifest on `factory/issue-<n>` when that branch exists (#188), otherwise the checkout's. With `-Require` it runs `infra --manifest`, which refuses a missing, legacy or invalid manifest as `manifest_invalid` before any sync.
3. **Lore content**: `sync-content.ps1` runs `lore sync` to the manifest's revision. On failure it prints `lore sync failed: wanted <rev> found <rev>` and exits non-zero; the step classifies that line with `infra --log` as `lore_sync_failed`, with the revisions in `detail`.
4. **Validate Lore**: `run-preflight.ps1 -Stage validate` runs only the Lore asset check, against the workspace after the sync. Every manifest path must be present. `continue-on-error` is set and the next step classifies the failure as `lore_behind`, so a bad mirror is a recorded failure, not a silent pass.
5. **Mark start**, then **Run agent**. Only now does the run write its agent-started marker.

A stale mirror is therefore synced forward, not failed: a mirror missing three of ten manifest paths gets a sync, and validation passes once all ten are present. The hosted lane (`agent-hosted`) has no Lore step at all; its agents never read the Lore workspace. `tests/preflight-order.test.mjs` checks this order, the stages, and the absence of Lore steps in the hosted job.

**CI logs.** Before CI sends `build.failed`, `report-failure` runs `node factory/cli.mjs infra --log <file>` on each failed log. A log that matches an infrastructure signature (a locked `UnrealEditor-*.dll`, including the linker's `LNK1104`, or a broken checkout) is a runner problem, so no build-doctor is woken; a classifier crash is not a match and is reported as a warning.

**Healthy runs stamp the runner.** When Stage 1 passes, the step writes `out/runner.json` with `{runner, slot, infra_attempt, ok: true, recovery}`. `recovery` is `cleaned` only when the first failure was a corrupt checkout that the guarded clean repaired (below), and `null` otherwise. Finalize reads that file, and every run on a self-hosted runner carries `runner`, `slot` and `infra_attempt` in `run.json` and in the ledger, healthy or not. The runner is never taken from `RUNNER_NAME` of the apply job, which is a GitHub-hosted runner. The scorecard's runner health table counts healthy runs and the retries that landed on them.

**Recovery.** Each class has a recovery: `clean` (a guarded repair first), `retry` (one automatic retry), or `human`. Only `workspace_corrupt` has `clean`. When Stage 1 reports a failed `workspace` or `git` check, the job runs `scripts/setup/clean-workspace.ps1`, which:

1. removes `.git/index.lock`, runs `git reset --hard`, and runs `git clean -ffdx -e '*.uasset' -e '*.umap'`, so binary assets (Lore-managed) and their ignored siblings are never removed;
2. re-runs the Stage 1 preflight. If it now passes, the job continues on the same runner, with no classification and no retry. The run is stamped `recovery: cleaned` in `runner.json`, the ledger and runner health (the Cleaned column), and no `out/infra.json` is written. This is the only recovery that keeps the job on the runner it started on;
3. if the re-check still fails, the failure is classified from the first preflight (`workspace_corrupt`, recovery `cleaned`), which leads to one retry on another runner (below). The last step deletes the checkout with `clean-workspace.ps1 -Delete`, but only under a path with a `_work` segment (the runner's work root). It refuses a work root with no `.git`, a drive root, a path containing `.lore`, or a path overlapping `SKID_LORE_WORKSPACE`. The Lore workspace is never touched.

The delete runs after the artifacts upload, so `out/` survives for the classifier and the human.

**Scope: host or slot (#200).** Each class has a scope. A `host` failure is about the machine (its Lore workspace, its disk, its tools, its editor install, its port, its manifest read), so the same failure would follow any retry to another slot on that machine, and it never retries. A `slot` failure is about one runner's own checkout, so it may retry, but only on a different slot. `RECOVERY` in `factory/lib/infra.mjs` holds the table:

| Class | Scope | Clean first | Automatic retry | Who acts |
|---|---|---|---|---|
| `workspace_corrupt` | slot | yes (the guarded clean above) | yes: one retry on a sibling slot, if the pool has one | a human, if the retry also fails or no sibling slot exists |
| `lore_behind` | host | no | no | a human |
| `lore_sync_failed` | host | no | no | a human |
| `manifest_invalid` | host | no | no | a human (the same `lore-manifest.json` fails on every runner) |
| `disk_low` | host | no | no | a human |
| `tooling_missing` | host | no | no | a human |
| `stale_process` | host | no | no | a human |
| `port_conflict` | host | no | no | a human |
| `unknown` | host | no | no | a human |

`lore_sync_failed` is host-level, like the other Lore classes: it is not retried, and a person checks the machine's Lore workspace.

**One retry, another slot.** A slot-level failure whose re-check still fails produces exactly one `infra.retry` repository dispatch (a pass after the clean produces none). The finalizer (`factory/lib/finalize.mjs`) calls `retryDecision({ class, infraAttempt, host, slot, runner, pool })`, and dispatches only when the decision says `retry: true`. The pool is the `FACTORY_RUNNER_SLOTS` repository variable (below). The retry names the sibling slot's label as `target_label`, and it carries `infra_attempt: 2` and `exclude_runner` (the failed runner's name). `routes.mjs` wakes the same agent with the same hop and fix round, and pins the job to the target label: `runs_on` is the agent's own labels plus `target_label`, and GitHub matches every label, so the job can only land on that slot. A windows-lane retry with no valid `target_label` is refused by the router, and the job never lands on the failed slot. The excluded-runner step in `factory.yml` remains as a defence: if the failed runner ever takes the job, it writes class `unknown` with `failed_step: runner_excluded`, so it never retries again. A second infrastructure failure, or any failure on attempt 2, is final and posts one human comment that shows the class, a plain reason, the next step, and no raw logs. `MAX_INFRA_ATTEMPTS` is 2. The retry never counts as a hop and never increases the fix-round count, so it cannot push a chain past `MAX_HOPS` or `MAX_FIX_ROUNDS`.

If no pool entry is eligible, no retry is dispatched, and the comment says `no eligible runner`, with the reason (the pool lists no other slot for this class, or the slot was not recorded).

**The pool and the host (for a human).** `FACTORY_RUNNER_SLOTS` is a repository variable that a human sets (Settings, Variables). It holds a JSON array, one entry per slot the factory may retry onto:

```json
[{"host":"BATTLESTATION","slot":"1","label":"unreal-slot-1"},{"host":"BATTLESTATION","slot":"2","label":"unreal-slot-2"}]
```

`label` is the custom runner label that sends a job to that slot. `register-runner.ps1` does not add per-slot labels (this change does not touch it), so a human adds the label to each runner and lists it here. A label must match `[A-Za-z0-9._-]`, up to 60 characters. A malformed entry is dropped, and an unset variable means an empty pool, so no slot-level retry is possible. `host` is the machine name: a runner sets `SKID_RUNNER_HOST` for it, and otherwise the run records the machine's name. A pool entry with no host counts as the same slot on every host, so it is excluded whenever its slot number matches the failed one (the conservative reading). The finalizer excludes the failed `{host, slot}` and dispatches only to another entry.

**CI.** The `unreal` CI job runs Stage 0 and the same preflight (without the clean and re-check, which only agent jobs need) and fails the job on an unhealthy runner, but it never retries, and it does not send `build.failed`: no agent is woken to fix code for a sick runner. The preflight runs after the Lore dependency probe, and not at all while a PR waits on that probe: the wait belongs to the probe (a PR's Lore submit is #62's), so a waiting PR reports `waiting`, not an infrastructure failure, and nothing compiles on it. Its job summary says so. A release (`release.yml`) runs Stage 0 and the preflight before packaging and fails on a failed preflight; a human re-runs it.

## Resume check (#199)

A `factory/*` branch cut before the manifest carried `lore_revision` (#198) still has the legacy shape: a `lore-manifest.json` with no top-level 64-hex `lore_revision`. The Lore sync refuses that shape, so the agent would fail at "Lore content" after a model-free preflight. The resume check runs first and fixes the branch, so that case is not left to a human.

**The job.** `resume-check` in `factory.yml` runs after `route` and before `agent-windows`. It is a hosted (ubuntu) job, so it never touches the self-hosted runner. For each `resume` entry on the route output (only Windows-lane wakes on a `factory/*` branch carry one; fork PRs are dropped by the router), it runs `node factory/cli.mjs resume-check --branch <branch> --default <default branch> --out out`. The job's `if:` repeats the route's fork guard, and the agent job waits on it: `agent-windows` runs when the check passed or was skipped, and does not run when it failed.

**What it does.** `factory/lib/resume-check-gh.mjs` reads the branch's `lore-manifest.json` at its tip:

- **Absent** (the branch is not on the remote): nothing to do.
- **Unchanged** (the manifest has a top-level `lore_revision`, or cannot be read as JSON): the branch is not touched.
- **Legacy**: it merges `origin/<default>` into the branch in a detached temporary worktree with `--no-ff`. The branch's own commits stay ancestors, and the push is a fast-forward of the tip it read (`--force-with-lease` against that tip). It never rebases, so the branch's history is never rewritten. The checkout the run uses is not touched.

**Conflicts stop the chain.** Any conflict aborts the merge (`merge --abort`), pushes nothing, and writes `out/infra.json` as `manifest_invalid` with `failed_step: "Resolve manifest"`, the branch, the default branch, and `conflicts` grouped as `assets` (`Content/**`), `manifest` (`lore-manifest.json`) and `text` (anything else), each by path. The check exits 2, and the agent job does not run.

**Decision: text conflicts also abort.** A conflict in an ordinary text file (a source file, a doc, a CSV) is not merged automatically. It is recorded under `conflicts.text` with the same `manifest_invalid` class, so a human resolves it on the branch. Only the manifest is the reason the check exists, but a half-merged branch is a worse input for the agent than a stopped one, and the class is the one that already has no retry. `manifest_invalid` never retries: the same conflict would fail on every runner.

**Known gap.** If `git merge` fails for a reason other than a content conflict, the unmerged list is empty and the reason reads "no unmerged paths listed". The outcome is still `manifest_invalid`, which is the right stop, but the text names no path.

**Credentials.** The check pushes with the factory App token when the repository has `FACTORY_APP_ID` (the same token `apply` uses). It is passed to git only through `GIT_CONFIG_*` environment variables, never in a URL or argv. Without the App, it falls back to the job's own token, which has `contents: write` on this job only. Agent jobs still get read-only tokens and never see this token; the write token exists only in this job.

**A push moves the PR head.** When the resume pushes to a pull request's branch, the PR's head SHA changes. A result recorded against the old head is dropped as stale (`staleReason` in `cli.mjs`). This is an open decision: the apply step does not yet allow the new tip for a resumed PR. See [Results are bound to the commit](#results-are-bound-to-the-commit).

## Doctor (#203)

`node factory/cli.mjs doctor --issue <n>` prints one read-only report on an issue's factory state, for a human who asks "why is this stuck?". It makes no model call, no GitHub write and no label change, and it always exits 0: a read that fails is listed under `unreadable` and the rest of the report still prints. A missing `GH_TOKEN`, a bad `--issue` or a 404 is reported as text too. A bare `--issue` (or one that is not a number) prints the usage line.

The fields, in order (`factory/lib/doctor.mjs`):

| Field | What it shows |
|---|---|
| `issue` | Number, title and labels, or `unreadable` |
| `approval`, `approved at` | Whether `spec:approved` is on the issue and when a human last added it |
| `pin`, `pinned hashes` | The pinned brief, plan and amendment hashes, and whether the issue text still matches them (`mismatch` names the reason) |
| `branch`, `manifest` | The branch the work sits on (`factory/issue-<n>`, or the open PR's head) and its `lore-manifest.json` shape: `current`, `legacy`, `invalid` or `absent` |
| `pull request` | The open PR for the branch and its head SHA |
| `last run`, `runner`, `slot`, `outcome`, `failed_step` | The newest run on the scorecard (issue and PR cards, bot-written only) |
| `class`, `recovery`, `scope`, `human action` | The infrastructure class of that run, its recovery, and the `RECOVERY` table's scope and human action (`factory/lib/infra.mjs`); `n/a` when the run had no infra failure |
| `last useful progress` | The newest of a commit on head, a resolved review thread, a closed blocker or passing CI on head, with its age; the same clock as the stall check (#201) |
| `unreadable` | Every read that failed, by name, or `none` |

Reads that fail show as `unknown`, never as `not approved` or `none`. The reads run through a proxy that refuses every non-GET request, every GraphQL mutation and every upload before it leaves the process, so the command cannot write even by accident. Tests: `tests/doctor.test.mjs`. Doctor is not called from any workflow; it is for a human at a terminal.

## Runner pools

Windows work splits in two by what it needs. `ROSTER` lanes stay `hosted`/`windows`; `runsOn()` in `routes.mjs` picks the runner labels per wake and the route output carries them as `runs_on`.

| Pool | Labels | Takes | Count |
|---|---|---|---|
| Editor | `windows, unreal-editor, unreal-build` (slot 1 also `unreal`) | content-builder and verify: its own editor over MCP on port 8000 + slot, on that runner's own checkout. Slot 1 alone takes perf-sentinel. verify never takes the perf runner | one per slot; each also takes build work when free |
| Build | `windows, unreal-build` | the `unreal` CI job and compile-only agents: review-fixer, test-engineer, cpp-implementer, build-doctor, release-captain | as many as CPU and disk allow |

Add an editor slot with `-Role editor -Slot 2 -Dir C:\actions-runner\editor-2 -Name $env:COMPUTERNAME-editor-2 -AsService`: it writes `SKID_MCP_PORT=8002` into the runner's `.env` (restart the runner after editing it). Editors share the GPU, the engine's derived-data cache and UnrealBuildTool's mutex, and each slot loads the project from its own checkout, so they never edit the same files; `ensure-mcp.ps1` refuses a port answered by an editor on another checkout. Existing slot 1 needs the label once: `gh api -X POST repos/OWNER/REPO/actions/runners/ID/labels -f 'labels[]=unreal-editor'` and `SKID_MCP_PORT=8001` (the default). Register extra build runners with `pwsh scripts/setup/register-runner.ps1 -Role build -Dir C:\actions-runner\build-2 -Name $env:COMPUTERNAME-build-2 -AsService` (elevated). Each needs its own folder and `SKID_LORE_WORKSPACE` set; `scripts/lore/sync-content.ps1` runs `lore sync` itself before each job, so there is nothing to sync by hand. Compiles of the same engine share UnrealBuildTool's mutex (`-WaitMutex`), so two builds serialize at link time but tests and agent thinking overlap. The existing runner needs the extra label once: `gh api -X POST repos/OWNER/REPO/actions/runners/ID/labels -f 'labels[]=unreal-build'`.

## Isolating the Windows lane

The self-hosted runner is the workstation, with permission checks off. The read-only token, credential-free checkout, project-voice filter and fork guards narrow what a steered agent can do there, but they do not sandbox it: it can read the workstation's files and the Claude token in its environment. Isolating it is a human infrastructure task, not something the factory can do for itself:

- Move the runner into a disposable VM or onto a dedicated build host, reset between runs where practical, holding only the Unreal install, the Lore workspace and the runner's own credentials.
- Keep personal credentials, browser profiles and SSH keys off that machine; give its Claude token a spend limit.
- Keep interactive Unreal work (content-builder through Unreal MCP) supervised.
- Follow GitHub's [self-hosted runner security guidance](https://docs.github.com/en/actions/security-for-github-actions/security-guides/security-hardening-for-github-actions#hardening-for-self-hosted-runners).

Not done yet, and worth doing with it: a tracked manifest of Lore asset hashes per run, a check that the editor's project root is the job's checkout, and content hashes from Lore in `run.json`.

## Playtest build

`.github/workflows/playtest-build.yml` (M1 brief 08, #216) is run by hand from the Actions tab (`workflow_dispatch`) on the self-hosted Windows Unreal runner. One build at a time (`concurrency: playtest-build`, no cancel). It runs Stage 0 and the Stage 1 preflight, then `sync-content.ps1 -Require`, and fails unless `Content/Maps/L_E1M01.umap` and `Content/Missions/E1M01/DA_E1M01_CourierRoute.uasset` are in `lore-manifest.json` and on disk. It stops if the editor or Live Coding is open, then runs `package.ps1 -Platform Win64 -Config Development -Map /Game/Maps/L_E1M01`.

`package.ps1` also fails after the cook unless the cook log (`Saved/Packages/<Platform>.cook.log`) names the packaged default map and its courier route; `-CheckLog <file>` runs only that check. The default map is `GameDefaultMap` in `Config/Windows/WindowsEngine.ini` (`L_E1M01`), and `DefaultGame.ini` lists `L_E1M01` and `L_Harborline_Course` under `MapsToCook`.

The stage root gets `BUILD.txt` and `SkidPatrol/playtest-stamp.json` (from `write-build-info.ps1`). It uploads as `SkidPatrol2219-playtest-Win64-<sha8>` for 30 days. Rules for the workflow are in `.claude/rules/ci.md`.

## Deviations from the design

| Design says | Here | Why |
|---|---|---|
| Stop hook is an HTTP hook to the factory | A command hook (`emit-session.mjs`) that sends `repository_dispatch` | The dispatch API needs `event_type` and a token; a command hook can use `gh`'s login. Off unless `SKID_FACTORY_EMIT=1`. |
| perf-sentinel wakes on `check_run` success | Wakes on `workflow_run` of **Factory CI** | Check runs created by Actions do not trigger workflows. |
| Lore for code and binaries | Binaries in Lore; code and text on GitHub, both in the same folder | The factory uses GitHub as its event bus. Agents can't submit to Lore (it has no write path that goes through `apply`), so content-builder's assets travel in the run artifact and a human submits them. |
| perf budget: 60 fps at 1440p on a mid-range GPU | `workstation_budget_ms` 8.0 on the RTX 4090, `budget_ms` 16.67 for reference hardware | The 4090 is far above mid-range; `factory/perf-budget.json` scales the gate. |
| docs-keeper as a weekly cloud scheduled task (Anthropic cloud, `/schedule`) that opens `factory/docs-<date>` | A hosted batch woken by the router: the weekly schedule, a manual dispatch, a merged code pull request, and the [docs batch](#docs-batch) rules. Every batch uses one `factory/docs` branch, and only one of its pull requests is open at a time. | A cloud task sits outside the factory's event bus, so it cannot see merges, the watermark or the open pull request. One branch and one open pull request keep the docs queue reviewable. |
| One concurrency group per bulk-fix issue (`factory-nits`) | No shared group. Nits are recorded and settled by read-modify-write on the issue: re-read and compare the issue body (not `updated_at`, which is only one second granular), write, then verify the items are present; three attempts (`factory/lib/nits.mjs`). | GitHub keeps one pending run per group and cancels the rest, so a shared group would drop nits in a burst, the fault the per-thread groups avoid. The window between the verify read and another writer's write is not closed: a nit lost there is not re-filed automatically. Two writers that both create the issue are reconciled after the POST (the newer one is closed and merged into the oldest; see Shared mutations). |

## Setting it up

**Repository (once, by an admin):**

1. `node factory/setup-app.mjs` creates the factory bot as a GitHub App from a manifest. It opens your browser; you click *Create GitHub App*, then *Install* (choose this repository only). It asks for Contents, Issues, Pull requests and Commit statuses read/write, plus Metadata read, with no webhook. It then sets variable `FACTORY_APP_ID`, variable `FACTORY_BOT_LOGIN` and secret `FACTORY_APP_PRIVATE_KEY`, piping the key straight to `gh secret set` so it never touches disk.
2. Run `claude setup-token` and store the result: `gh secret set CLAUDE_CODE_OAUTH_TOKEN`.
3. `npm run factory:labels` creates the labels, including `factory:ready` (new with #80: run it once after pulling this change, or the ready label cannot be added).
4. `pwsh scripts/setup/register-runner.ps1` registers the workstation as the runner (`self-hosted, windows, unreal`). It installs the latest `actions/runner` after checking its SHA-256 against GitHub's published digest, and starts it at logon from the Startup folder; use `-AsService` in an elevated shell for a Windows service instead. The repository is public, so the script also sets *require approval for all outside contributors* on fork workflows; the workflows already keep fork code off the runner.
5. Branch protection on `main`: require a PR with one approving review and the Factory CI checks `harness` and `unreal`. Once the App is installed, also require `factory/code-review`, `factory/originality` and `factory/perf`.

Without the App the workflows fall back to `github.token`. That works for a dry run, but writes made with it do not trigger further workflows, so chains stop after one hop.

### Lore (binary assets)

Lore holds `Content/` binaries; git holds everything else. `.loreignore` lists what git owns, and `.gitignore` lists what Lore owns.

0. **This workstation's server (in use).** `docker compose -f docker/lore/compose.yml up -d` runs `ghcr.io/epicgames/lore/loreserver:0.15.0` (pinned with the `lore` CLI v0.15.0, installed to `%USERPROFILE%\bin`). Auth is off and every port is bound to `127.0.0.1`, so only this machine can reach it. Data lives in the Docker volume `skid-lore-data`: back it up (`docker run --rm -v skid-lore-data:/data -v ${PWD}:/b alpine tar czf /b/lore-backup.tgz /data`), because losing it loses every asset version. The repository is `lore://127.0.0.1:41337/skid-patrol`, created with `lore --identity <you> repository create lore://127.0.0.1:41337/skid-patrol` from the project folder. In the editor: Revision Control > Connect to Revision Control > Provider Lore. Upgrade server, CLI and engine together.
1. **Host (alternatives).** Use [Anchorpoint's managed Lore](https://www.anchorpoint.app/lore-hosting), free for 10 users and 250 GB during the beta, or self-host on an x86 server.
2. **Connect the project.** Open it in the editor, then go to *Revision Control > Connect to Revision Control > Lore*. Create or connect the repository with the project folder as its root. The engine's `LoreSourceControl` plugin (experimental) is enabled in `SkidPatrol.uproject`, and the editor keeps the committed `.loreignore`.
3. **Build box.** Set `SKID_LORE_WORKSPACE` (user env var) to the Lore workspace, then restart the runner so it picks the variable up. Before the CI, release and Windows-lane agent jobs, `scripts/lore/sync-content.ps1` does three things, under a machine-wide mutex (`Global\SkidPatrol.LoreWorkspace`, waits up to 600 s) so jobs on one box do not overlap:
   - **Sync.** It reads the top-level `lore_revision` in `lore-manifest.json` (or the file given by `-Manifest`: for an issue wake, which checks out the default branch, the workflow passes the manifest of `factory/issue-<n>` when that branch exists, #188) and runs `lore sync <revision> --repository <workspace> --reset`. A workspace that is already at that revision with no local changes is left alone. Local changes are discarded, and each one is logged as `Discarding local change`. The workspace is a read-only CI mirror, so nothing is stashed.
   - **Copy.** It copies the workspace's `.uasset`/`.umap` files into the CI checkout, overwriting what is there.
   - **Verify.** It compares the SHA-256 of every manifest asset with the checkout and lists each mismatch or missing file.

   The job stops with exit 1 in these cases: the `lore` CLI is not on PATH; `lore sync` fails (unreachable or unpushed revision, server down, conflict; the message names the revision needed and the revision the workspace was at); a verify mismatch. The `unreal` CI job, the release build, and the Windows-lane agents that build or run the game pass `-Require`, so an unset `SKID_LORE_WORKSPACE` fails them: content-builder, verify, perf-sentinel, test-engineer, cpp-implementer, build-doctor and review-fixer (`LORE_STRICT_AGENTS` in `factory/lib/routes.mjs`, which the workflow's `LORE_REQUIRE` expression copies; `tests/lore-sync.test.mjs` keeps them equal). A strict job fails at the "Lore content" step, before "Run agent", so the run makes no model call and reads as a runner or setup fault. That failure is recorded as `infrastructure_failed` with class `lore_sync_failed` and `failed_step: lore` (#197), and, as for a preflight failure, it gets one automatic retry on another runner. release-captain is not strict: its Windows-lane job runs the step without `-Require` and prints a notice when the workspace is unset. Hosted-lane agents run no Lore step.

   **After a submit.** When a human submits content from the editor, the revision in `lore-manifest.json` must move to the one that holds it. Check the submitted revision (64 hex characters) in the editor's Lore history. Put it in the top-level `lore_revision`. For each asset that changed, update its `sha256` (`Get-FileHash -Algorithm SHA256`) and its `lore_revision`. Commit with the PR. CI and release builds use the manifest's revision, so a PR merged without this update runs against the old content and verify fails. `tests/course-map.test.mjs` checks that the field is a 64-hex string.
4. **Agents.** Before content-builder runs, the job records the time. Afterwards, `scripts/lore/collect-assets.ps1` copies every asset saved since then into `out/assets/` in the run artifact. The PR lists them under *Binary assets for Lore*; a reviewer submits them to Lore from the editor, then merges.

Lore is pre-1.0. Pin the server, client and engine plugin versions together, and back up the store nightly.

### Workstation

`npm run check` reports what is missing; `pwsh scripts/setup/setup-workstation.ps1` installs command-line tools and fixes PATH.

| Need | State on the build box |
|---|---|
| Unreal Engine 5.9 | `C:\Users\Steve\Epic Games\UE_5.9` (5.9.0, CL 61469031), Linux target included. `UE_ROOT` points at it; the scripts also scan the usual install folders because the Launcher's install list can go missing. |
| Linux cross-compile | Epic toolchain `v26_clang-20.1.8-rockylinux8` (the version `Engine/Config/Linux/Linux_SDK.json` pins), in `C:\UnrealToolchains`, `LINUX_MULTIARCH_ROOT` set machine-wide. Covers Linux and Steam Deck. |
| Visual Studio | 2026 with the C++ game workload. |
| macOS | Needs a Mac with Xcode; not buildable from Windows. |
| Web demo | The installed engine ships Wasm build scripts but no runtime libraries, so the web build needs a source-built engine. |

### Unreal MCP

The engine's **Unreal MCP** plugin (`ModelContextProtocol`, experimental, on by default) serves Streamable HTTP on `http://127.0.0.1:8000/mcp`, loopback only, no auth. The committed [`.mcp.json`](../.mcp.json) points Claude Code at it and `.claude/settings.json` pre-approves it (`enabledMcpjsonServers`), so any session started in the repo while the editor runs gets the editor's tools. Sessions without an editor (GitHub-hosted agents) just see the server as unavailable.

- **Ports.** One helper, `Get-McpPort` in `scripts/unreal/UnrealCommon.psm1`, reads the port for `test.ps1`, `perf.ps1` and `ensure-mcp.ps1`: `SKID_MCP_PORT` when set (1024–65535, else an error), otherwise 8000. Each passes `-ModelContextProtocolPort` explicitly, so the editor they start listens where they look. `.mcp.json` reads the same variable.
- **Start the server.** In this build `bAutoStartServer` defaults to off: launch the editor with `-ModelContextProtocolStartServer`, or turn on *Editor Preferences > Agentic Workflows > Model Context Protocol > Auto Start Server*, or run `ModelContextProtocol.StartServer` in the console. `-ModelContextProtocolPort=N` changes the port (then regenerate `.mcp.json` with `ModelContextProtocol.GenerateClientConfig ClaudeCode`).
- **Toolsets.** Enable the **All Toolsets** plugin in the project for rendering, profiling, testing and level-building tools. With tool search on (default) the client sees four meta-tools: `list_toolsets`, `describe_toolsets`, `describe_tools`, `call_tool`. After changing toolsets run `ModelContextProtocol.RefreshTools` and reconnect.
- **Limits.** Calls run one at a time on the game thread, so editor work runs one agent at a time: only the `unreal` runner (one machine) takes it. Claude Code times out a call after about 120 s; long builds go through `scripts/unreal/`, not MCP. Debug with `Log LogModelContextProtocol Verbose`.
- **The factory starts its own editor.** Before a content-builder run, `cli.mjs run` calls `scripts/unreal/ensure-mcp.ps1`: it reuses an editor already serving this checkout, otherwise it compiles and starts one with `-ModelContextProtocolStartServer`, and a job step stops it afterwards, but only an editor it started (recorded in `Saved/Factory/mcp-editor.json`). It never starts a second editor on a port that is taken. If MCP can't be served, the run stops before any model call: a comment with the reason and a `blocker` label. Other agents never start the editor, since a live editor holds the module DLLs and blocks compiles. `SKID_ENSURE_MCP=0` skips the check.
- **The runner has its own checkout** (`C:\actions-runner\skid-patrol\_work\...`). An editor open on your development checkout is the wrong project: the agent would build into it, and collect-assets would find nothing. The agent-windows job now sets `SKID_MCP_PORT=8001` itself, so the factory's editor and yours coexist with no runner setup (your own editor keeps 8000). Keep exactly one runner with the `unreal` label: a runner takes one job at a time, which is what serialises every Windows job (agents, CI, release) onto one editor; a second runner would need its own checkout and port. Do not add a shared `concurrency:` group for this: GitHub keeps one pending run per group and cancels the rest. `.mcp.json` reads `${SKID_MCP_PORT:-8000}`, and `ensure-mcp.ps1` refuses to use an editor on a different project folder.
- **Many sessions, one editor.** The server accepts any number of simultaneous clients, each with its own session id (three at once were tested), so several Claude Code sessions can share the editor on port 8000. Their calls queue on the game thread, and nothing stops two sessions editing the same level or asset at once, so lock assets in Lore first and give each session its own area. Separate checkouts need separate editors, each on its own port.
- **Agents must be allowed the tools.** An agent's `tools:` list is an allowlist: `content-builder` lists the four `mcp__unreal__*` tools explicitly. Without them it never sees the editor, however healthy the server is.
- The *Unreal Assistant* side panel (Window > Unreal Assistant) can host Claude Code too, through `claude-agent-acp`; the factory does not need it.

Reference: [Unreal MCP in Unreal Editor](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-mcp-in-unreal-editor).

## Running pieces by hand

```sh
# What would this event wake? (offline, no GitHub calls)
node factory/cli.mjs route --event issues --payload event.json --offline

# What would this result write?
node factory/cli.mjs apply --agent triage --wake '{"hop":1,"subject":{"type":"issue","number":12}}' --result result.json --dry-run

# Publish a preserved run again (human only; needs its out/ folder)
node factory/cli.mjs republish --run <run-id> --agent cpp-implementer --out out --dry-run

# After a refused stale claim: apply only what did not land (human only)
node factory/cli.mjs republish --run <run-id> --agent cpp-implementer --out out --resume

# Which merged PRs most likely let a defect through? (read-only git)
node factory/cli.mjs escape candidates --paths Source/SkidPatrolSkid --limit 5

# Decide and record a run's outcome from its out/ folder
node factory/cli.mjs finalize --wake '{"agent":"cpp-implementer","hop":1,"subject":{"type":"issue","number":12}}' --out out

# Send a playtest report
node factory/cli.mjs dispatch --type playtest.reported --file notes.txt --build <sha>
```

Tests: `npm test` covers routing, hops, gates, effects, push targets, schemas, guards, story validation and roster consistency. Lint workflows with `actionlint`; CI installs it from a pinned release binary (#210).

## The review-fix loop for human branches

The factory fixes human pull requests too, by default for authorized authors: the logins in `FACTORY_AUTOFIX_USERS`, or, when that is unset, `FACTORY_REVIEWERS` (today, you). When a reviewer blocks such a PR, the **review-fixer** (Windows lane; Haiku for fix rounds 1–4, Sonnet for 5–7, medium effort) fixes the blocking points, the factory pushes to that branch, and the reviewers look again. The human is pinged (the ready ping) only once every lens status and Factory CI pass on the same commit. **Opt out** by labelling the PR `factory:no-autofix`: nothing is pushed to its branch and a blocking review waits for you (this also stops fixes on `factory/` branches). Anyone else's PR is untouched unless someone with triage rights adds `factory:autofix`. The factory never pushes `main` or forks; a chain halts after five agent hops, and a PR after seven fix rounds (worst case 7 × 5 = 35 agent steps), with `factory:halted` and ping you. The review-fixer answers each review thread it was shown and never resolves one; the reviewer that opened the thread closes it (see Review threads). Labels and author are read live on each wake, so changing them stops or starts the loop. The same switch lets test-engineer and build-doctor commit to the branch itself instead of opening a `factory/pr-<n>-*` PR.
