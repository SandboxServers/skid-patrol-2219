---
name: new-mission
description: Scaffold a new Skid Patrol 2219 mission - the Missions row, its pre/post scene stubs and a design brief - from a mission type and a twist.
argument-hint: <E1M04> <type> "<title>" "<twist>"
allowed-tools: Read, Grep, Glob, Write, Bash(node plugins/skid-factory/skills/write-scene/scene.mjs *)
---
# New mission

Mission types: Intercept, ConvoyEscort, Defend, Pursuit, HeavySortie, Recon, Strike, AceDuel, Boss. 15 missions per episode, 45 in all; each must carry **one new objective or twist** (design doc, Story).

The id is `E<episode>M<index>`, E1M01 to E3M15, matching `SkidMissionId.h`; Episode and Index in the row must agree with it.

1. Read `Missions.csv` to see neighbours; check the twist is not already used.
2. **Scenes first.** Write `<id>_pre` and `<id>_post` with the write-scene skill (a line or two each, marked for the story writer if you are not writing them yet). Each needs at least one line with `"mature": false`. The mission row is refused until both scenes exist.
3. Fill `template.json` from this folder (non-empty Title, Objective and Twist; `PreScene` = `<id>_pre`, `PostScene` = `<id>_post`), then `node plugins/skid-factory/skills/write-scene/scene.mjs upsert --table Missions --file <filled.json>`. Rerunning it replaces the row.
4. Write `docs/missions/<id>.md` from `brief.md`: objective, twist, enemies (by `docs/enemies/` id), district, fail states, par time, what the player learns.
5. `scene.mjs validate` must pass.
