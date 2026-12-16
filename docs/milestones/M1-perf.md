# M1 perf: integrated E1M01 (courier, gate, results screen)

Issue #106, part 2. Credit: this is measurement of the Harborline intercept built for Skid Patrol 2219.

## Status: partly measured

One integrated capture of `/Game/Maps/L_E1M01` was taken with `scripts/unreal/perf.ps1 -Map /Game/Maps/L_E1M01`: a `-game` run at 2560x1440 that records a fixed **3600 frames** (`-csvCaptureFrames=$Seconds*60` with `t.MaxFPS 0`, so the capture is frame-bound, not time-bound), with no input, on the authored `DA_E1M01_CourierRoute`. The skid sits still, so this is the **idle loss** scenario: the courier, gate marker, false sign and run state are live, the courier reaches the gate and the run ends in a loss within the capture. The other two scenarios are not measured (reasons below). Nothing was carried over from the synthetic route.

### Reference values

| Item | Value | Source |
|---|---|---|
| Course-only p95, Harborline course alone (no courier, gate or results screen) | 2.99 ms | Issue #106 body (earlier capture, not re-run here) |
| Workstation budget (`workstation_budget_ms`) | 8.0 ms | `factory/perf-budget.json` |
| Mid-range target (`budget_ms`, 60 fps) | 16.67 ms | `factory/perf-budget.json` |
| Hitch threshold (`hitch_ms`) | 33.3 ms | `factory/perf-budget.json` |
| Provisional rise over the course-only baseline (25 %) | 3.74 ms (2.99 x 1.25) | Issue #106 brief, provisional |

### Table: integrated E1M01

Gameplay frames only (the load frame and one warm-up frame are excluded; 3598 gameplay frames). At the 2.93 ms average frame time those frames span only about 10.5 s of game time, so this row covers the **approach to the first part of the run, not a 60 s run**: the idle loss (which ends the run) is not necessarily reached inside the capture. Read it as an upper-bound sample of the early route, not a whole-run figure.

| Scenario | Captures | p50 (ms) | p95 (ms) | p99 (ms) | Max (ms) | Hitches (>= 33.3 ms) | Headroom to 8.0 ms | Headroom to 16.67 ms |
|---|---|---|---|---|---|---|---|---|
| Clean win | not measured | - | - | - | - | - | - | - |
| Idle loss | 1 | 2.86 | 3.59 | 4.02 | 31.59 | 0 | 4.41 ms | 13.08 ms |
| Destroyed loss | not measured | - | - | - | - | - | - | - |

Resolution: 2560x1440. GPU: NVIDIA GeForce RTX 4090. Commit: `8979658` plus the uncommitted branch work for this issue (the capture ran on the working tree that the commit for this change records). Build: editor `-game`, Development.

Comparison (on that early-route sample only; it does not establish the whole-run figure): idle-loss p95 3.59 ms is under 8.0 ms and 16.67 ms, and **under the provisional 3.74 ms (+25 % over the 2.99 ms course-only baseline)** by 0.15 ms. It is 0.60 ms (20 %) above the course-only figure. The 3.74 ms rule is provisional and the idle scenario does not fire or take damage, so the clean win and destroyed loss must still be checked against it.

### Frame breakdown (idle loss, gameplay frames)

| Cost | avg (ms) | p95 (ms) |
|---|---|---|
| Render thread | 3.30 | 3.56 |
| GPU | 2.55 | 3.09 |
| Game thread | 1.63 | 1.85 |

The three costs are the render thread, the GPU and the game thread, in that order; the frame time (avg 2.93 ms) is set by the render thread. The CSV only carries the thread split, so there is no per-pass breakdown of what the render thread spends. Game-thread, render-thread and GPU maxima (491.99, 1343.5 and 56.12 ms) come from the load frame and the first frames, and are excluded from the gameplay max of 31.59 ms by the warm-up rule; the gameplay max is one frame, with 0 hitches over 33.3 ms.

### Why two scenarios are not measured

1. **Clean win and destroyed loss need scripted input.** `perf.ps1` launches `-game` and records frames; it cannot fly the skid or destroy it. The capture hook that would replay inputs and end a run is built (#85) and, since #86, calibrated and switched on (`$HookBuilt` is true in `scripts/unreal/capture.ps1`), but this measurement predates it and has not used it. Without a scripted run a win needs a pilot (a person flying the route) and a destroyed loss needs enemy fire the E1M01 level does not yet have. Both stay not measured, with no figure estimated.
2. **Idle loss is the only unattended scenario.** It runs because doing nothing is a loss on this route.

### What a miss would mean

- p95 over 8.0 ms on the workstation, or over 16.67 ms on the mid-range target: a miss against `factory/perf-budget.json`. Follow-up required. Idle loss: not a miss.
- p95 more than 3.74 ms (25 % over the 2.99 ms course-only baseline): a miss against the provisional rule. Idle loss: not a miss (3.59 ms). Whether the rule is the right one is a human decision.

### Factory gate note

`factory/perf-budget.json` has `require_capture: false` and `reference_map` is still `/Game/Maps/L_Harborline_Course`. This change does not touch either; a human should decide when to point them at `L_E1M01` and require the capture (see follow-up 6).

## Follow-ups

Proposed, not yet filed. The factory agents cannot create issues, so these need filing by a human or a later factory run.

4. **Integrated clean win and destroyed loss captures not measured.** Needs the capture hook switched on (#86) or a person flying the run, and enemy fire for the destroyed loss. Gates the full 8.0 ms, 16.67 ms and 25 % checks. Issue link: _to be filed_.
6. **Decide whether `require_capture` should be true** and `reference_map` `L_E1M01` for M1, so a missing scene fails the perf gate instead of passing. Owner decision. Issue link: _to be filed_.

## Raw captures

`Saved/Perf/latest.json` is produced by `scripts/unreal/perf.ps1` and is not committed. `Saved/` is in `.gitignore`.
