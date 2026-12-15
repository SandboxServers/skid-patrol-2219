Play E1M01's scenes in the packaged build, and add the false sign at the fork

**Kind:** systems · **Area:** story · **Milestone:** M1, issue 7 of 8 ([plan](../M1.md)) · **Needs:** issues 5 and 6

As a player, a short, skippable exchange teaches me the pulse. One misleading sign at the fork tests whether I learned it, the debrief acknowledges what Rhea knew, and a failed run gets a clear retry prompt.

**Scope**
- **Production story path.** The current CSV importer is a test helper. For M1:
  - stage the four story CSVs as packaged non-asset content;
  - read them with Unreal's file APIs into DataTables the game owns, and keep them alive while rows are in use;
  - reuse `LinesForScene`.
  A cook-time import can replace this later.
- **Scene flow.** `E1M01_pre` plays before the run, but not on a retry. `E1M01_post` plays after a win. A failed run shows the cause and the retry key.
- **The false sign.**
  - At the fork, a sign switches to point the wrong way partway through the chase.
  - The gate pulse stays true, with its own icon and rhythm, so it reads with the sound off and without relying on color.
  - It is bound to the route in the small hand-authored map binding from issue 5.

**Done when**
- The package loads the right dialogue on a machine with no source tree (the PR records how this was checked).
- Skip never gets stuck.
- With mature content on or off, the clue is shown.
- Tests cover loading the staged tables and the order of the scenes.

**Out of scope:** hangar, other missions, voice, localization.
