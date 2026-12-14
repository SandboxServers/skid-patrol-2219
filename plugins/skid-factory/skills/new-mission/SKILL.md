---
name: new-mission
description: Scaffold a new Skid Patrol 2219 mission - the Missions row, its pre/post scene stubs and a design brief - from a mission type and a twist.
argument-hint: <E1M04> <type> "<title>" "<twist>"
allowed-tools: Read, Grep, Glob, Write, Bash(node plugins/skid-factory/skills/write-scene/scene.mjs *)
---
# New mission

Mission types: Intercept, ConvoyEscort, Defend, Pursuit, HeavySortie, Recon, Strike, AceDuel, Boss. 15 missions per episode, 45 in all; each must carry **one new objective or twist** (design doc, Story).

1. Read `Missions.csv` to see neighbours; check the twist is not already used.
2. Fill `template.json` from this folder, then `node plugins/skid-factory/skills/write-scene/scene.mjs upsert --table Missions --file <filled.json>`.
3. Write stub scenes `<id>_pre` and `<id>_post` with the write-scene skill (a line or two each, marked for the story writer if you are not writing them yet).
4. Write `docs/missions/<id>.md` from `brief.md`: objective, twist, enemies (by `docs/enemies/` id), district, fail states, par time, what the player learns.
5. `scene.mjs validate` must pass.
