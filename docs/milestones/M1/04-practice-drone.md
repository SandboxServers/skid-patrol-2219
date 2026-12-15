One satisfying hit: a practice drone that shows shields, armour, heat and destruction

**Kind:** systems · **Area:** weapons · **Milestone:** M1, issue 4 of 8 ([plan](../M1.md)) · **Needs:** issue 2

As a player, I shoot a stationary practice drone and see it respond to every hit. The feedback tells shield hits, armour hits, overheat and destruction apart, and I can see why my gun stopped firing and when it will fire again.

**Scope**
- **Wiring.** One primary fire action. The game module connects `FSkidWeaponHeat`, hit resolution and `FSkidDamageModel`, and the HUD reads that same gameplay state rather than a copy.
- **Feedback.** Immediate and simple: a hit flash, a different response for shield and armour, a heat bar with an overheat lock, a destruction burst, and one short original audio cue per event.
- **Fixed-step cadence.** Heat and cooldown advance on the same bounded fixed step as movement, or carry elapsed time through due events. They never drop the part of a frame beyond a cooldown.

**Done when**
- **Destruction.** One destroyed drone emits exactly one completion event, and later hits don't count.
- **Damage model.** Shields recover after a quiet interval; armour stays lost.
- **Reset** clears heat, cooldown, damage and transient visuals.
- **Cadence test.** Hold fire for ten seconds, calling `TryFire` once at each frame's start and then ticking by 1/FPS. At 30, 60, 120 and 144 FPS, accepted shots must be identical, and the first overheat must fall within one simulation step.

**Out of scope:** loadouts, more weapons, moving targets, enemy fire.
