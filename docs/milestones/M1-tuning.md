# M1 tuning: camera, boost bleed, control scheme

Issue 42 (Classic vs Modern controls, frame-rate independent simulation). This page records the defaults, the console
knobs that change them, and what each number was based on. Where a value is provisional, it says so.

## Console variables

| Variable | Default | What it does |
|---|---|---|
| `skid.Controls.Scheme <Classic\|Modern>` | (project setting) | Sets the scheme on the live controller. Same effect as Tab and the `ControlScheme` setting. |
| `skid.Skid.BoostBleedSeconds` | `-1` | Seconds for the boosted speed cap to fall back to `MaxSpeed`. `-1` uses the skid's `Params.BoostBleedSeconds`. `0` is abrupt (shipped behaviour). |
| `skid.Camera.LookAhead` | `0` | Turns camera look-ahead on (`1`) or off (`0`). |
| `skid.Camera.LookAheadSeconds` | `0.25` | Lead in seconds of the skid's velocity. |
| `skid.Camera.LookAheadMaxCm` | `600` | Largest look-ahead offset, in cm. |
| `skid.Camera.LookAheadSmoothSeconds` | `0.3` | Time constant of the smoothing that follows the lead. |
| `skid.Camera.LogTopDistance` | (command) | Logs the live top-of-screen ground distance, the aspect ratio, speed and the warning time. |

## Camera

- Height is 2600 cm and tilt is 12 degrees from vertical (the design keeps it between 10 and 15). Horizontal FOV is 90 degrees.
- **Top-of-screen distance.** This is how far ahead of the skid, on the ground, the top-centre of the view reaches. It tells
  the player how much of the course they can see coming. It is measured from the **skid**, not from the (possibly led) camera
  target, so look-ahead shows up as extra reach.
- **How these were measured.** Every number below is **helper-computed**: `TopOfScreenGroundDistance` fed with the view that
  `ComputeView` builds (2600 cm, 12 degree tilt, 90 degree horizontal FOV, ground at Z 0), printed by test
  `SkidPatrol.Game.Camera.TopGroundDistanceLookAhead`. They are not live viewport readings. `skid.Camera.LogTopDistance` prints
  the live value for a real window; compare the two before trusting either on a particular display. The look-ahead rows use
  the steady-state lead at 3600 cm/s: 3600 x 0.25 s = 900 cm, capped at 600 cm. The smoothing (0.3 s) means the lead takes
  about that long to build after boost starts.
- **Warning time** is the distance divided by 3600 cm/s, the boosted cap. It is arithmetic, not a measured reaction time.

| Aspect | Speed | Fixed: top distance | Fixed: warning | Look-ahead: top distance | Look-ahead: warning |
|---|---|---|---|---|---|
| 16:9 | rest | 1736 cm | 0.48 s | 1736 cm | 0.48 s |
| 16:9 | 3600 cm/s | 1736 cm | 0.48 s | 2336 cm | 0.65 s |
| 32:9 | rest | 813 cm | 0.23 s | 813 cm | 0.23 s |
| 32:9 | 3600 cm/s | 813 cm | 0.23 s | 1413 cm | 0.39 s |

- Straight down (tilt 0, 16:9) the analytic value is 2600 x 9/16 = **1462.5 cm**, which the same helper reproduces within 1 cm
  (test `SkidPatrol.Game.Camera.TopGroundDistance`). These values replace the 17 m and 8 m estimates in `M1.md`.
- **Look-ahead** lead is velocity x 0.25 s, capped at 600 cm, smoothed with a 0.3 s time constant, and frame-rate independent.
  It follows velocity, not heading. At rest it adds nothing. At boost speed it adds the full 600 cm, worth +0.17 s of warning.
- **Chosen default: fixed camera** (`skid.Camera.LookAhead = 0`), provisional. Rationale: look-ahead buys 0.16 to 0.17 s of
  warning, which matters most at 32:9, but it pushes the skid off-centre and has not been flown yet, so it stays an opt-in arm
  until the M1 playtest (issue 8) rates it at 16:9 and 32:9.

## Boost bleed

- Shipped behaviour is **abrupt**: when boost is released the speed cap drops to `MaxSpeed` on the next step. The default
  `BoostBleedSeconds` is **0**, so nothing changes until a playtest picks a value.
- With bleed above 0, the cap falls linearly from `MaxSpeed × BoostMultiplier` to `MaxSpeed` over the bleed time, and the
  skid can keep its speed while it slows. Test arms: 0, 0.3 and 0.6 s.
- Measured by `SkidPatrol.Skid.Bleed.ReachesCapInTime` (log category `LogSkidBleedTest`): full throttle with boost for 1 s
  (3600 cm/s), then boost released with throttle still held. Speed is sampled every 0.05 s over a common 0.7 s window.
  These are model numbers, not playtest observations.

| Time after release | 0 s (abrupt) | 0.3 s | 0.6 s |
|---|---|---|---|
| 0.05 | 2400 | 3400 | 3500 |
| 0.10 | 2400 | 3200 | 3400 |
| 0.15 | 2400 | 3000 | 3300 |
| 0.20 | 2400 | 2800 | 3200 |
| 0.25 | 2400 | 2600 | 3100 |
| 0.30 | 2400 | 2400 | 3000 |
| 0.35 | 2400 | 2400 | 2900 |
| 0.40 | 2400 | 2400 | 2800 |
| 0.45 | 2400 | 2400 | 2700 |
| 0.50 | 2400 | 2400 | 2600 |
| 0.55 | 2400 | 2400 | 2500 |
| 0.60 | 2400 | 2400 | 2400 |
| 0.65 | 2400 | 2400 | 2400 |
| 0.70 | 2400 | 2400 | 2400 |
| Distance in 0.7 s (cm) | 1680 | 1855 | 2035 |
| Carried further than abrupt (cm) | 0 | +175 | +355 |

  Speeds are cm/s. The cap reaches 2400 at the bleed time, within one step. A bleed does not cost distance: it carries the
  skid 1.75 m (0.3 s) or 3.55 m (0.6 s) further than the abrupt cut over that window.
- **Chosen default: 0 (abrupt)**, provisional. Rationale: the bleed carries the skid further after release, which works
  against stopping in the braking box, and nobody has flown the feel yet, so the shipped behaviour stays until the M1
  playtest compares 0, 0.3 and 0.6 s.
- The CVar is read per simulation step, so changing it in the console takes effect on the next step. Test:
  `SkidPatrol.Skid.Bleed.ConsoleOverride`.

## Control scheme

- Default: **Modern** (`ControlScheme`, project setting), **provisional**. Classic is the course override in
  `ASkidPatrolGameMode` (`bOverrideControlScheme = true`), so this course starts in Classic until the override is removed.
- Tab and the setting both switch the scheme mid-run. A switch keeps velocity, heading, position and the boost cap, clears
  held input, and holds the aim. Tests: `SkidPatrol.Game.Controls.*`.
- Classic is unchanged apart from fixed-step simulation and the bleed. Modern uses camera-relative WASD and a hull that turns
  toward the intent. Aim (cursor or right stick) only moves the reticle; it never steers.
- **What was and was not run.** Automated: scheme switching, held keys, state preservation, aim and rate agreement
  (`SkidPatrol.Game.Controls.*`, `SkidPatrol.Skid.Modern.*`). **Not run:** nobody has flown the figure eight, the braking box
  or the hairpin in either scheme in this issue. There are no lap times and no handling notes yet. Do not read the Modern
  default as an observation.
- **Chosen default: Modern**, provisional. Rationale: the issue ships Modern as the setting's default until the human playtest
  (issue 8) compares both schemes on the same course. Record lap times and notes there, and move this page's provisional
  values to confirmed ones. The M1 gate says "pick the default from observation".

## Simulation rate

- The skid runs on a fixed 1/120 s step with leftover time carried into the next frame. A frame runs at most 30 steps; any
  excess is discarded with one warning (`sim catch-up clamped`).
- Presentation interpolates between the last two sim poses, so 30 to 144 FPS looks smooth without changing the simulation.
- Rate agreement is tested at 30, 60, 120 and 144 FPS: `SkidPatrol.Skid.FixedStep.*` and `SkidPatrol.Skid.Modern.RateAgreement`.
  Positions agree within 10 cm and headings within 0.1 degrees.
