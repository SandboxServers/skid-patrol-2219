Compare Classic and Modern controls on the same course, at any frame rate

**Kind:** systems · **Area:** skid · **Milestone:** M1, issue 3 of 8 ([plan](../M1.md)) · **Needs:** issue 2

As a player, I can switch control schemes and repeat a slalom, the braking box and the hairpin while keeping a marker in sight. In both schemes I can see my heading and my momentum.

**Scope**
- **Modern.** WASD or left stick gives movement intent relative to the camera; mouse or right stick aims independently.
  - Intersect the cursor ray with the hover plane, so rooftop height never pulls the aim off target.
  - Keep analog magnitude, normalize diagonals, and hold the last valid aim inside the stick dead zone.
  - Hull heading, velocity and aim stay three separate values.
- **Classic.** The existing rotate-and-thrust path, with reverse. Both schemes share the same speed and drift tuning, so the comparison is fair.
- **Switching.** A key or setting switches schemes mid-run with no stuck input.
- **Fixed-step simulation.** The movement adapter advances the model on a fixed simulation step:
  - it carries the leftover time between frames;
  - it bounds catch-up work after a hitch;
  - input sampling and camera presentation stay per frame.
- **Experiments**, recorded in `docs/milestones/M1-tuning.md` with the chosen defaults:
  - fixed camera vs modest look-ahead in the direction of travel, at 16:9 and 32:9;
  - log the actual top-of-screen ground distance;
  - abrupt vs short bleed-off when boost is released at full speed.

**Done when**
- Aiming across the screen never rotates Modern travel intent.
- Changing schemes leaves no stuck input.
- An automation test drives the same input script through the adapter at 30, 60, 120 and 144 FPS:
  - one second of full throttle from rest, then one second of full throttle with full right steer and drift;
  - integer frame counts;
  - final positions agree within 10 cm with no obstacles;
  - a 100 ms hitch in the middle still passes.

**Out of scope:** remapping menus, gamepad UI, aim assist.
