A playtest build anyone can unzip and run

**Kind:** chore · **Area:** release · **Milestone:** M1, issue 8 of 8 ([plan](../M1.md)) · **Needs:** issue 7, and a Lore workspace on the build box (`SKID_LORE_WORKSPACE`)

**Scope**
- A manually triggered workflow (`workflow_dispatch`, no tag, no release) that runs `scripts/unreal/package.ps1 -Platform Win64` on the self-hosted runner and uploads a zip artifact.
- The zip includes a `BUILD.txt` with:
  - the git SHA and the `lore-manifest.json` hash;
  - the engine version and the tuning preset;
  - the controls, and the playtest question from `factory/milestone.json`;
  - the TD2192 / P-Squared Productions inspiration credit.
- The game writes a local run summary per attempt (time, outcome, cause, route taken, retries) to `Saved/Playtest/`, so the playtest can be read back afterwards.

**Done when**
- From a fresh unzip on a machine with no Unreal install, the build starts, retries and exits cleanly (the PR records the result).
- The artifact name carries the short SHA.
- The workflow follows `.claude/rules/ci.md`: pinned actions, `permissions: {}`, the fork guard, and no event text in `run:`.

**Out of scope:** store uploads, signing, other platforms.
