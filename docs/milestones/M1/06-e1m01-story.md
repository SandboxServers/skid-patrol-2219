E1M01 Right of Way: pre and post scenes and the mission row

**Kind:** story · **Area:** story · **Milestone:** M1, issue 6 of 8 ([plan](../M1.md)) · Can run alongside issues 2–5

**Scope**
- **Scenes first**, through `/write-scene`, then the mission row through `/new-mission` (which now enforces that order).
- **`E1M01_pre`** (skippable, under 30 seconds read aloud). Dispatch hands Rhea an intercept: a courier on a Transit clearance heading for the Harborline floodgate. Pick cuts in: the route signs on that stretch have been tampered with, so don't trust them. The clue the player needs is that the gate itself carries a pulse the Choir can't fake, and the true route follows it.
- **`E1M01_post`.** Pick asks how Rhea knew which way the courier would go before Dispatch did. She deflects. It changes no campaign state; it is a seed for her buried past, nothing more.
- **Mature content.** Keep the essential clue in lines that are not marked mature, so the scene still teaches it with mature content off.
- **The `E1M01` row:** Type `Intercept`, District Harborline, Title "Right of Way", with the objective (stop the courier before the floodgate) and the twist (the signs lie; the pulse doesn't) stored as data.
- **Originality.** Run `/originality-check` on both scenes. Every line is fresh, using the project's own cast (Rhea, Pick, Dispatch); nothing from TD2192.

**Done when**
- `npm run story:validate` and `npm run originality` pass.
- A reader who sees only `E1M01_pre`, with mature content off, can say how to tell the true route.
