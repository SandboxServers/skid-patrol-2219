# M1 perf: integrated E1M01 (courier, gate, results screen)

Issue #106, part 2. Credit: this is measurement of the Harborline intercept built for Skid Patrol 2219.

## Status: Not measured

No integrated E1M01 capture was taken. Nothing in this file is a measurement. Each blank cell is a value a capture would fill, not a result.

### Why it was not measured

1. **No integrated E1M01 map.** `Content/Maps` in this workspace holds only `L_Harborline_Course.umap` (the course-only map) and a `Course` folder. There is no E1M01 level with the courier, gate and results screen placed.
2. **No authored courier route.** `/Game/Missions/E1M01/DA_E1M01_CourierRoute` is absent from the workspace (see `M1-par-sweep.md`, route table). Without it, the integrated scenario cannot be built.
3. **Editor MCP unreachable.** `scripts/unreal/perf.ps1` drives the editor through the Unreal MCP server on `127.0.0.1:${SKID_MCP_PORT:-8000}`. In this run the MCP connection was refused (ECONNREFUSED), and the editor's MCP port (8001) returned no response. No editor session was reachable, so no capture could start.
4. **Capture hook not wired to the E1M01 run.** The gameplay capture must cover the courier, the gate and the results screen live, in three scenarios: a clean win, an idle loss and a destroyed loss. The hook is not connected to an E1M01 run, because there is no run to connect it to (points 1 to 3).

Because of these, no p50, p95, p99, max or hitch count exists for the integrated map.

### Reference values (from the issue, not re-measured here)

| Item | Value | Source |
|---|---|---|
| Course-only p95, Harborline course alone (no courier, gate or results screen) | 2.99 ms | Issue #106 body (earlier capture, not re-run here) |
| Workstation budget (`workstation_budget_ms`) | 8.0 ms | `factory/perf-budget.json` |
| Mid-range target (`budget_ms`, 60 fps) | 16.67 ms | `factory/perf-budget.json` |
| Hitch threshold (`hitch_ms`) | 33.3 ms | `factory/perf-budget.json` |
| Provisional rise over the course-only baseline (25 %) | 3.74 ms (2.99 × 1.25) | Issue #106 brief, provisional |

### Table: integrated E1M01 (not measured)

| Scenario | Captures | p50 (ms) | p95 (ms) | p99 (ms) | Max (ms) | Hitches (≥ 33.3 ms) | Headroom to 8.0 ms | Headroom to 16.67 ms |
|---|---|---|---|---|---|---|---|---|
| Clean win | not measured | — | — | — | — | — | — | — |
| Idle loss | not measured | — | — | — | — | — | — | — |
| Destroyed loss | not measured | — | — | — | — | — | — | — |

Resolution: 2560×1440 is the budget target, but no capture was taken at it. GPU: not recorded, no capture. Commit: the capture would be taken on the commit that adds this PR (`factory/issue-106`, HEAD at time of writing: `fc34264`), but no capture ran, so no commit is attributed to a result.

Course-only comparison row, carried from the issue: p95 2.99 ms. Integration cost: not measured.

### Frame breakdown (not measured)

Game, render and GPU split for the top three integration costs: not measured.

### What a miss would mean

- p95 over 8.0 ms on the workstation, or over 16.67 ms on the mid-range target: a miss against `factory/perf-budget.json`. Follow-up required.
- p95 more than 3.74 ms (25 % over the 2.99 ms course-only baseline): a miss against the provisional rule. Follow-up required. Whether this counts as a miss is an open question for a human (see the brief's open question on the perf threshold).

None of these can be assessed without a capture.

### Factory gate note

`factory/perf-budget.json` has `require_capture: false`. While it is false, a missing reference scene reports "Not measured" and passes. This means the perf gate will pass without measuring the integrated map. The brief said not to change `require_capture` or `reference_map` in this change, so this is left as is; a human should decide when to set it to true (see follow-up 4).

## Follow-ups

Proposed, not yet filed. The factory agents cannot create issues, so these need filing by a human or a later factory run.

4. **Integrated E1M01 perf capture not measured.** Needs: the E1M01 level with courier, gate and results screen; `DA_E1M01_CourierRoute` in the Lore workspace; an editor MCP session on the factory port; and the capture hook wired to the E1M01 run. Gates the 8.0 ms, 16.67 ms and 25 % checks. Issue link: _to be filed_.
5. **Re-run the par sweep on the authored route** once the courier route is in the Lore workspace (also in `M1-par-sweep.md`). Issue link: _to be filed_.
6. **Decide whether `require_capture` should be true** for the M1 Harborline and E1M01 scenes, so a missing scene fails the perf gate instead of passing. Owner decision. Issue link: _to be filed_.

## Raw captures

`Saved/Perf/latest.json` is produced by `scripts/unreal/perf.ps1` and is not committed. `Saved/` is in `.gitignore`.
