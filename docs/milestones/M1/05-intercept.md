Turn the course into a winnable, losable intercept

**Kind:** systems · **Area:** missions · **Milestone:** M1, issue 5 of 8 ([plan](../M1.md)) · **Needs:** issues 3 and 4

As a player, I chase a Choir courier toward a floodgate, read the gate marker, choose the main channel or the service-lane cut, and win or fail. I see the reason immediately, and one key restarts the same run without replaying anything.

**Scope**
- **The courier.**
  - It follows one authored route through the course (a spline or waypoints in a small hand-authored binding).
  - The main channel is safe but leaves less time; the service lane saves time for a pilot who can drift its bend.
  - Once the plain chase works, add one telegraphed disruption on the existing State Tree dependencies: a visible warning, with a chance to avoid it.
- **The objective.** It lives in `SkidPatrolMissions`; `SkidPatrol` translates world events into it.
  - Outcomes: stop the courier before the gate (success), or the courier escapes or the player is destroyed (failure).
  - One terminal transition settles simultaneous events in a fixed order: player destroyed, then gate crossed, then intercept.
- **The results screen.**
  - It shows time, armour lost and the existing grade.
  - Feed `FSkidMissionResult` the real objective counts, the normalized armour loss and a measured course par. The default 300 s par would give every 90-second clear full marks.
- **Retry.** One input restarts with fresh state. `MakeNextMissionState` stays reserved for linked sorties.

**Done when**
- Doing nothing loses; competent play wins; player destruction ends the run.
- An automation test settles each tie exactly once.
- Twenty restarts in a row leave no stray timers, actors, score or objective markers.
- It all runs with no dialogue.

**Out of scope:** dialogue, the false sign (issue 7), more enemies, target selection.

**Playtest step P5: restart soak** (packaged build, not the editor)
1. Before the first retry, copy the `ListTimers()` log.
2. Restart the same intercept twenty times in a row, with the retry input.
3. After the twentieth restart, copy the `ListTimers()` log again.
4. The two logs must list the same active timers. Also check that no leftover actors or objective markers from earlier runs are on the course.
