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
- **Top-of-screen distance.** This is how far ahead of the skid the top edge of the view reaches on the ground. It tells the
  player how much of the course they can see coming.
  - Helper-computed, not sampled. `TopOfScreenGroundDistance` at 2600 cm, 12 degree tilt and 90 degree horizontal FOV gives
    about **1737 cm at 16:9** and about **813 cm at 32:9** (test `SkidPatrol.Game.Camera.TopGroundDistance`, tolerance 10 cm).
  - Straight down (tilt 0, 16:9) the analytic value is 2600 × 9/16 = **1462.5 cm**, which the same test checks within 1 cm.
  - These are not live viewport readings. `skid.Camera.LogTopDistance` prints the live value for a real window. Compare the two
    before trusting either on a particular display.
- **Warning time** (`warn_s` in the log) is the top-of-screen distance divided by 3600 cm/s, the boosted cap. At 16:9 that is
  about **0.48 s**; at 32:9 about **0.23 s**. This is arithmetic on the helper numbers, not a measured reaction time.
- **Look-ahead** defaults to **off** (`skid.Camera.LookAhead = 0`). It is provisional. Turn it on for the M1 playtest and
  compare. The lead is velocity × 0.25 s, capped at 600 cm, smoothed with a 0.3 s time constant. It is frame-rate independent.

## Boost bleed

- Shipped behaviour is **abrupt**: when boost is released the speed cap drops to `MaxSpeed` on the next step. The default
  `BoostBleedSeconds` is **0**, so nothing changes until a playtest picks a value.
- With bleed above 0, the cap falls linearly from `MaxSpeed × BoostMultiplier` to `MaxSpeed` over the bleed time, and the
  skid can keep its speed while it slows. Test arms: 0, 0.3 and 0.6 s.
- Cap curves and distance lost come from the `Bleed.ReachesCapInTime` log lines (category `LogSkidBleedTest`). The
  cap reaches 2400 cm/s at the bleed time, within one step. Those figures are from the test run, not from a playtest.
- The CVar is read per simulation step, so changing it in the console takes effect on the next step. Test:
  `SkidPatrol.Skid.Bleed.ConsoleOverride`.

## Control scheme

- Default: **Modern** (`ControlScheme`, project setting), **provisional**. Classic is the course override in
  `ASkidPatrolGameMode` (`bOverrideControlScheme = true`), so this course starts in Classic until the override is removed.
- Tab and the setting both switch the scheme mid-run. A switch keeps velocity, heading, position and the boost cap, clears
  held input, and holds the aim. Tests: `SkidPatrol.Game.Controls.*`.
- Classic is unchanged apart from fixed-step simulation and the bleed. Modern uses camera-relative WASD and a hull that turns
  toward the intent. Aim (cursor or right stick) only moves the reticle; it never steers.
- **Lap times** for the figure eight, the braking box and the hairpin are **pending the human playtest** (issue 8). Record
  them there and move this page's provisional values to confirmed ones. The M1 gate says "pick the default from observation".

## Simulation rate

- The skid runs on a fixed 1/120 s step with leftover time carried into the next frame. A frame runs at most 30 steps; any
  excess is discarded with one warning (`sim catch-up clamped`).
- Presentation interpolates between the last two sim poses, so 30 to 144 FPS looks smooth without changing the simulation.
- Rate agreement is tested at 30, 60, 120 and 144 FPS: `SkidPatrol.Skid.FixedStep.*` and `SkidPatrol.Skid.Modern.RateAgreement`.
  Positions agree within 10 cm and headings within 0.1 degrees.
