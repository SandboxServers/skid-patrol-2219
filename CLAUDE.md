# Skid Patrol 2219

A free, non-commercial spiritual successor to *Traffic Department 2192*: a top-down hoverskid shooter in Unreal Engine 5.9, set in the rain-soaked port city of Port Halcyon. Lt. Rhea Castellan flies for the Halcyon Transit Authority's interdiction wing against the Corvid Choir. Three episodes of 15 missions (45 total), each with a distinct objective, and a dialogue scene before and after every mission. Targets: Windows, Linux, Steam Deck, macOS and a web demo.

Full design: [`docs/design/README.md`](docs/design/README.md). How the factory is built: [`docs/factory.md`](docs/factory.md). Current milestone: `factory/milestone.json`.

## Build and test

| What | Command |
|---|---|
| Harness / factory tests | `npm test` |
| Validate story data | `npm run story:validate` |
| Originality scan | `npm run originality` |
| Compile (editor target) | `pwsh -NoProfile -File scripts/unreal/build.ps1` |
| Compile one module, fast | `pwsh -NoProfile -File scripts/unreal/build.ps1 -Module SkidPatrolCore -Fast` |
| Automation tests | `pwsh -NoProfile -File scripts/unreal/test.ps1 -Filter SkidPatrol` |
| Summarise playtest runs | `node scripts/playtest/summarise.mjs <folder>` |
| Perf capture | `pwsh -NoProfile -File scripts/unreal/perf.ps1` |
| Package a platform | `pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Win64` |
| Lint workflows | `actionlint` |
| Workstation check | `npm run check` |

The Unreal scripts find the engine through `UE_ROOT`, then the Launcher's install list and the usual install folders (5.9 preferred). Unreal MCP: `.mcp.json` points at the editor's server on `127.0.0.1:${SKID_MCP_PORT:-8000}/mcp`. `test.ps1`, `perf.ps1` and `ensure-mcp.ps1` read the same port through `Get-McpPort` (`SKID_MCP_PORT`, else 8000); the factory's editor slots set their own port (see `docs/factory.md#unreal-mcp`). Start the editor with `-ModelContextProtocolStartServer`. With no `.uproject` yet they print a notice and exit 0.

## Module map

Gameplay is C++ in small modules under `Source/`; Blueprints only for mission scripting and one-off events.

| Module | Owns |
|---|---|
| `SkidPatrol` | Game module shell, game mode, player controller, camera (near top-down, 10–15° tilt), intercept run, courier, gate marker, false sign and wayfinding cues, scene flow (pre- and post-scene, holds the run), HUD, scene panel and results screen, capture-hook game adapter (`Private/Capture/`), playtest recorder (`USkidPlaytestRecorder`, one run summary per attempt) |
| `SkidPatrolCore` | Shared types, data assets, save game, settings (incl. mature-content toggle), capture-hook types (`Capture/`), playtest record type and JSON (`Playtest/`) |
| `SkidPatrolSkid` | Hoverskid movement: thrust, boost-drift, collision, damage, hull component |
| `SkidPatrolWeapons` | Weapons, projectiles, loadouts |
| `SkidPatrolAI` | Choir AI on State Tree: drones, gang skids, turrets |
| `SkidPatrolMissions` | Mission runtime: objectives (intercept, courier route with false-sign tuning, lane rule), twists, scripting hooks, scoring |
| `SkidPatrolStory` | Reads story DataTables (`USkidStoryStore` loads the four CSVs; `Data/Story` is staged non-UFS in packages); scene player; hangar hub |

Story content (factions, characters, missions, dialogue) is data in `Content/Data/Story/*.csv`, never code. Change it only with `/write-scene` (a hook blocks other edits).

Tests are Unreal Automation tests named `SkidPatrol.<Module>.<Feature>.<Case>` in each module's `Private/Tests/`. Harness tests are `node:test` files in `tests/`.

## Definition of done

1. The behaviour in the issue's brief works, and each acceptance criterion has a test or a written playtest step.
2. `build.ps1` compiles with no new warnings; the touched modules' tests pass (`require-tests` hook enforces this before an agent finishes).
3. Story changes pass `story:validate` and the originality check.
4. Perf stays inside `factory/perf-budget.json` (60 fps at 1440p on a mid-range GPU with Lumen Lite + MegaLights; the workstation's RTX 4090 budget is scaled to match).
5. Pull request reviewed with no blocking comments; a human merges.

## Originality guardrails

TD2192 is CC BY-ND 3.0. Its genre, structure and tone are free to use; its expression is not.

- **Never**: the title or the "Traffic Department" name; Velasquez, her father or any named TD2192 character; Vulthaven, Seche, Kolor, the Vultures; any line of its script; its specific chain of plot events; its sprites, portraits, skid designs or maps; its music.
- **Free**: top-down hoverskid combat; scenes around missions; a flawed lead; allies who die for good; a civil force turned resistance; three episodes; intercept/escort/defend missions.
- Write every scene fresh. `docs/originality/denylist.json` lists blocked terms; the `/originality-check` skill and the originality-reviewer agent check beats as well as words.
- Credit TD2192 and P-Squared Productions as the inspiration in every release.

## Assets and version control

- `.uasset`/`.umap` change only in the Unreal Editor (or through Unreal MCP); a hook blocks writing them as files.
- **Two version-control systems share the project folder:**
  - **Lore** holds binary assets: `Content/**/*.uasset`, `*.umap`, plus raw art and audio. Use the editor's Lore plugin (Revision Control > Lore) to sync, lock and submit them.
  - **Git (GitHub)** holds code and text: `Source/`, `Config/`, the story CSVs, docs and the factory. The factory needs GitHub as its event bus.
  - `.gitignore` and `.loreignore` keep the two apart. Never add binaries to git.
- Lore is pre-1.0 and its locks are advisory, so lock an asset before you edit it.
- Factory agents can't submit to Lore. content-builder lists its assets under `lore_assets`; the run artifact carries them; a human submits them from the editor before merging.
- CI and release builds take content from the build box's Lore workspace (`SKID_LORE_WORKSPACE`, see `scripts/lore/sync-content.ps1`).

## The harness (`plugins/skid-factory`)

Enabled for this repo by `.claude/settings.json`.

- **Hooks**: SessionStart loads milestone, last CI result and blockers. PreToolUse blocks binary-asset and story edits. PostToolUse on `Source/**` runs clang-format and a fast module compile. SubagentStop/TaskCompleted require the touched tests to pass. Stop can post a session summary to the factory (`SKID_FACTORY_EMIT=1`).
- **Skills**: `/new-mission`, `/new-enemy`, `/write-scene`, `/originality-check`, `/build-platform`, `/playtest-report`, `/release-notes`.
- **Agents**: the factory roster in `plugins/skid-factory/agents/`; each sets model and effort.

Hook switches: `SKID_FAST_COMPILE=0` skips the post-edit compile; `SKID_REQUIRE_TESTS=0` skips the test gate.

## The factory (`factory/`, `.github/workflows/factory-*.yml`)

GitHub is the event bus. Issues, labels, pull requests, CI results and `repository_dispatch` events wake agents; each agent's structured output becomes comments, labels, PRs and statuses through `factory/cli.mjs apply`. Agents never hold a write token.

Flow: issue → **triage** → `needs-spec` → **spec-writer** (→ `needs-plan` → **architect** for systems (→ sub-issues for oversized work)) → `spec:ready` → **human adds `spec:approved`** → implementer (cpp / content / story) → PR → **test-engineer**, **code-reviewer**, **originality-reviewer** → Factory CI → perf capture (**perf-sentinel** only on a regression) / **build-doctor** → **human merges**. A blocking review or perf regression on a `factory/` PR sends `review.changes`, which wakes the implementer to fix it on the same branch; on a human's PR, tests and build fixes arrive as a `factory/pr-<n>-*` PR into that branch. Tags `v*` wake **release-captain**; playtest reports wake **playtest-analyst**.

Approval pins the brief, the plan and any `/amend` amendments by hash; later runs get them whole and stop if any was edited. Results for a PR that moved are dropped. Each run writes `run.json` telemetry.

Safety: a chain stops after 5 hops, and a PR after 7 fix rounds (`factory:halted`); only humans can approve specs or merge; forks never reach the self-hosted runner; only the factory GitHub App's bot can continue a chain.

Dry-run any step locally: `node factory/cli.mjs apply --agent triage --wake '<json>' --result result.json --dry-run`.

## Conventions

- Windows workstation; scripts are PowerShell 7 (`pwsh`) and Node 22 ESM with no npm dependencies.
- Agent branches are `factory/<name>`; humans use anything else.
- Keep the code portable to Unreal Engine 6: data-driven, thin engine coupling.
