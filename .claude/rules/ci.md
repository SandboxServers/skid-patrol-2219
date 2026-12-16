---
paths:
  - ".github/**"
  - "factory/**"
---
# CI and factory conventions

- Pin third-party actions to a full commit SHA with a version comment; first-party `actions/*` may use a major tag.
- Default `permissions: {}` at the top of each workflow; grant per job, least privilege.
- Agent jobs get **read-only** tokens. Writes happen only in the separate `apply`/`push` steps with the factory App token, never inside `claude -p`. Factory runs use `--dangerously-skip-permissions` (owner's decision), so the read-only token and credential-free checkout are the boundary: never put a write token in an agent job's env.
- Self-hosted (`[self-hosted, windows, unreal]`) jobs must guard: `github.event.pull_request.head.repo.full_name == github.repository` (or not a PR). Never run fork code there.
- Routing lives in `factory/lib/routes.mjs`, not in workflow `if:` expressions. Workflows call `node factory/cli.mjs route` and fan out on its output.
- Never interpolate `${{ github.event.* }}` text (titles, bodies, branch names) into `run:` scripts; pass through `env:`.
- Every agent hop carries the hop marker; `MAX_HOPS` is 5 per chain, and the count restarts at 1 each fix round (`round=N` in the marker; `MAX_FIX_ROUNDS` is 7, so a PR is bounded at 35 steps). Every marker you write must carry the current round. Do not add a path that wakes an agent without going through `route`.
- `concurrency:` on the agent and apply jobs, keyed on the issue/PR and agent. Exception: the `ready` job is keyed on the PR number alone (`factory-ready-pr-<n>`) so the readiness check serializes per PR; it has no agent. Never at workflow level: one pending run per group means a burst of labels cancels wakes.
- Run `actionlint` and `npm test` before pushing workflow changes.
