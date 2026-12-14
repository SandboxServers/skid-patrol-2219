---
name: write-scene
description: Write or revise a Skid Patrol 2219 dialogue scene (pre/post-mission or hangar hub), a character, a faction or a mission row in the story data tables. The only sanctioned way to change Content/Data/Story/**.
argument-hint: <scene id, e.g. E1M03_pre> [what happens]
allowed-tools: Read, Grep, Glob, Bash(node plugins/skid-factory/skills/write-scene/scene.mjs *)
---
# Write a scene

Story lives as CSV DataTables in `Content/Data/Story/` (Factions, Characters, Missions, Dialogue). Direct edits there are blocked by a hook; every change goes through `scene.mjs`, which validates speakers, scene ids, line length and the TD2192 denylist (`docs/originality/denylist.json`) before writing.

## Steps
1. Read `.claude/rules/story-voice.md`, the mission row (`Missions.csv`) and the scenes either side (`node plugins/skid-factory/skills/write-scene/scene.mjs show --scene E1M02_post`).
2. Decide what the scene changes. Every beat should change what the next mission asks of the player, or what the player believes about Rhea.
3. Draft rows as JSON in a scratch file:
   ```json
   [{ "speaker": "Dispatch", "line": "Skyway Nine's gone quiet. That's never good.", "mood": "dry" },
    { "speaker": "Rhea", "line": "Quiet I can work with.", "mood": "cold", "mature": false }]
   ```
   `speaker` must be a `Characters` row Name. Set `mature: true` on lines that only play with the mature-content toggle on.
4. Write: `node plugins/skid-factory/skills/write-scene/scene.mjs write --scene E1M03_pre --file <scratch.json>` (replaces the whole scene).
5. New character / faction / mission: `... scene.mjs upsert --table Characters --file row.json` with the table's columns (see `TABLES` in scene.mjs).
6. Validate everything: `... scene.mjs validate`. Then run the originality-check skill on the scene.

Scene ids: `E<episode>M<two-digit mission>_pre|_post`, or `HUB_<Name>` for hangar conversations.
