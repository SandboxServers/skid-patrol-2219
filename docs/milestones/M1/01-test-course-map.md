Harborline test course: a game map the build boots into

**Kind:** content · **Area:** maps · **Milestone:** M1, issue 1 of 8 ([plan](../M1.md))

As a first-time player, when I launch the game, I land straight on a rain-dark Harborline dock with no menu. I can see two pylons to fly a figure eight around, a long wall to slide along, a tight bend and a marked box to reverse into.

**Scope**
- An explicitly named game map, `/Game/Maps/L_Harborline_Course`, built in the editor through Unreal MCP. It needs a PlayerStart, simple lighting and blockout geometry only:
  - two pylons about 40 m apart;
  - a straight wall at least 60 m long;
  - one tight bend, about a 12 m radius;
  - a 6 x 10 m braking box marked on the ground.
- Set `GameDefaultMap` and `EditorStartupMap` in `Config/DefaultEngine.ini` to the map.
- Point `reference_map` in `factory/perf-budget.json` at it, so the perf capture measures the course players fly. Leave `require_capture` alone; a human flips it after merge.
- Add `lore-manifest.json` at the repo root: for each binary asset, its path, its SHA-256 and the Lore revision it was submitted in. Asset paths go under `lore_assets` in the result, so a human can submit them.
- A world-level automation test (`SkidPatrol.Game.Course.*`) that loads the map and finds the PlayerStart, the pylons, the wall and the box by tag.

**Done when**
- `-game` with no map argument opens the course.
- The test passes.
- The manifest lists every asset the map needs. A clean checkout plus a Lore sync to the listed revision restores the course.

**Out of scope:** the skid, input, enemies, final art, PCG.
