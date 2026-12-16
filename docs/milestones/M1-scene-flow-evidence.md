# M1 scene flow evidence (PR #174, issue #155)

Measured on the workstation (RTX 4090) on 2026-12-16, in a detached worktree of `factory/issue-155` at 2ea3739 plus the fixes in this commit. The 10 `.uasset`/`.umap` files the build needs were copied from the main checkout's Lore workspace; none is committed.

## What was NOT done

- **No packaged Win64 build.** `scripts/unreal/package.ps1 -Platform Win64` failed at once: UnrealBuildTool reports "Unable to build while Live Coding is active" (the user's open editor holds it). Closing that editor was out of bounds. Every run below used `UnrealEditor-Cmd.exe -game` (cooked-free, editor binaries), not a packaged build and not a clean machine. A human must run the package step and one smoke launch.
- **No recorded interactive playtest.** The scripted playtest is the Automation tests below, run headless with `-nullrhi`. No screen capture was made (`capture.ps1` is still switched off, #86).
- The post-scene line count was not observed in a live run: reaching it needs a win, and no input script plays one. It comes from the data file and the `LineCounts` test.

## Scene line counts

Dialogue.csv, rows for E1M01 by Mature flag: pre 6 (all base), post 7 base plus 1 mature-only. So post is 7 mature-off and 8 mature-on.

`SkidPatrol.Game.SceneFlow.LineCounts` passes (asserts pre 6/6, post 7 off, and the mature-on count).

Live run, `UnrealEditor-Cmd.exe SkidPatrol.uproject /Game/Maps/L_E1M01 -game -nullrhi -ExecCmds=Quit -ini:Game:[/Script/SkidPatrolCore.SkidPatrolSettings]:bMatureContent=<False|True>`, new log line in `StartMission`'s `BeginSceneFor`:

```
LogSkidGameMode: Scene E1M01_pre: 6 lines (mature off)
LogSkidGameMode: Scene E1M01_pre: 6 lines (mature on)
```

## Scripted playtest (Automation)

`scripts/unreal/test.ps1 -Filter SkidPatrol` (port 8123): **248 passed, 0 failed, 0 not run** (39 warnings, pre-existing). Scene-flow cases, all Success:

| Step | Test |
|---|---|
| start (briefing holds the run) | SkipPreEndsSceneAndReleasesRun, GameModeGatesRun |
| win (post scene starts, held) | GameModeGatesRun |
| loss, no scene | GameModeGatesRun (loss block) |
| retry, no briefing | RetrySkipsPre, RetrySkipsPreInGame |
| skip | SkipPreEndsSceneAndReleasesRun, SkipPostEndsSceneOnce, SkipWhenIdleIsNoop, MashInputsNeverStick |
| restart/focus | RestartMidScene, FocusLost |
| new this commit | NewRunHeldDuringScene, ScriptedInputSkipsBriefing |

## Fixes in this commit

1. `ASkidPatrolPlayerController::SetScriptedInputSource` now skips a briefing already on screen. Scripted input ignores the advance and skip keys, so the capture hook attaching mid-briefing held the run forever. Test: ScriptedInputSkipsBriefing.
2. `ASkidPatrolGameMode::StartIntercept` holds the new run while a scene is active, so its end releases the current run. Test: NewRunHeldDuringScene.
3. Added the `Scene <name>: <n> lines` log line.

## Perf vs `factory/perf-budget.json`

`scripts/unreal/perf.ps1`, 2560x1440, 60 s, `-game` windowed, real RHI, port 8123. Budget: p95 <= 8.0 ms (workstation), 16.67 ms (target).

| Map | Gameplay frames | avg ms | p95 ms | max ms | hitches (>=33.3) | verdict |
|---|---|---|---|---|---|---|
| /Game/Maps/L_Harborline_Course | 3598 (2 excluded) | not recorded here | 3.4 | 14.11 | not recorded here | within 8.0 |
| /Game/Maps/L_E1M01 | 3598 (2 excluded) | 2.51 | 3.09 | 14.38 | 0 | within 8.0 |

Caveats: nobody advanced input, so the E1M01 capture ran with the run held under the briefing (and the panel up). It does not cover flight, the debrief or the results screen. The 4090 says nothing about a mid-range GPU beyond the headroom. Other runner slots may have been loading the GPU; this was not checked.
