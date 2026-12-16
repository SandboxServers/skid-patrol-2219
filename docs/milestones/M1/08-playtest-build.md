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

**Carried over from issue 7 (PR 174), found on 2026-12-16** (a packaged Win64 build of that branch was built and launched by hand)
- The package's default map is `L_Harborline_Course`, which has no scenes. `L_E1M01` is not cooked into the package: launching with `/Game/Maps/L_E1M01` fails with "The package to load does not exist on disk". The build must cook `/Game/Maps/L_E1M01` (add it to the maps to cook) and boot into it (`GameDefaultMap` in `Config/DefaultEngine.ini`, or a packaged-only override). This needs PR 175 (issue 163) merged first, because the map and `DA_E1M01_CourierRoute` come from there.
- Issue 7's evidence doc lists what it could not do. Do them here, on the real E1M01 package, and record the results in the PR: a recorded interactive playtest (mash skip, advance and retry through the pre-scene and post-scene; lose once and check the cause text and the retry key), and the live post-scene line count (6 pre; 7 post with mature content off, 8 on).
- Packaging needs the editor closed or Live Coding off, otherwise `package.ps1` fails.
- Windows firewall asks to allow the packaged exe on first launch; the playtest machine should allow it or the first launch looks hung behind the dialog.

**Done when**
- From a fresh unzip on a machine with no Unreal install, the build starts, retries and exits cleanly (the PR records the result).
- The artifact name carries the short SHA.
- The workflow follows `.claude/rules/ci.md`: pinned actions, `permissions: {}`, the fork guard, and no event text in `run:`.

**Out of scope:** store uploads, signing, other platforms.
