Make the patrol skid flyable in the Harborline test course

**Kind:** systems · **Area:** skid · **Milestone:** M1, issue 2 of 8 ([plan](../M1.md)) · **Needs:** issue 1 merged and its Lore content submitted

As a first-time player, I can launch the Windows Development build and immediately see which way the skid is facing. I can fly a figure eight around the two pylons, reverse into the marked box, boost around the bend and reset in place.

**Scope**
- **Pawn and adapter.** A patrol skid pawn and a movement adapter go in `SkidPatrolSkid`; input binding goes in `SkidPatrol`.
  - Set `DefaultPawnClass` in the existing game mode.
  - Reuse the existing camera and `FSkidMovementModel`. The model stays testable without a world: the adapter turns its velocity into a swept move of the collision root on a fixed hover plane.
- **Wall contact.** After a blocking hit, project velocity along the surface so it slides and never builds up against the wall. Boost must not tunnel through a barrier.
- **Controls.** Use Enhanced Input, with Classic controls explicitly selected for this test: W/S thrust/reverse, A/D turn, Shift boost-drift, R reset, Esc quit.
  - Keep the `ControlScheme=Modern` default setting in place for issue 3's comparison; this course overrides it, labelled on screen.
- **Display.** A cyan skid with a readable silhouette (blockout is fine), a nose marker, a separate velocity arrow, the speed, and a one-line controls hint.
- **Missing dependency.** If the map or its manifest is missing, stop and report exactly which one, rather than building a stand-in.

**Done when**
- **Packaged launch.** A clean Win64 Development package boots with no editor and no map argument. Record the build SHA and the map's Lore revision in the PR.
- **Possession and movement.** The controller owns exactly one skid. Forward, reverse and wall sliding work, and boost cannot cross a barrier.
- **Reset.** Ten resets leave one pawn, one binding per action and zero residual velocity.
- **Tests.** Automation tests cover possession, fixed altitude, contact at boost speed, the wall slide, reverse and reset (`SkidPatrol.Skid.Pawn.*`, `SkidPatrol.Game.Possession.*`). The PR names the tests it actually ran and their result.
- **Evidence.** The PR carries a short capture or a written manual result of the packaged build. A skipped packaged launch stays open as a playtest item; it does not count as done.

**Out of scope:** enemies, dialogue, final art, new modules, new agents, other platforms.
