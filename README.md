# Skid Patrol 2219

A free, non-commercial top-down hoverskid shooter in Unreal Engine 5.9, set in the rain-soaked port city of Port Halcyon. It is a spiritual successor to *Traffic Department 2192* by P-Squared Productions, and is not affiliated with them.

**Now:** M1, the cockpit prototype ([plan](docs/milestones/M1.md)). The goal is one packaged Windows build of a single mission, **E1M01 Right of Way**: a 60–90 second chase on the Harborline docks that you can win, lose and retry with one key.

**Playtest question:** on a second attempt, does a first-time player try the other route, or deliberately fly a turn better?

## Play the current build

Nothing is flyable yet. Each issue in the [M1 plan](docs/milestones/M1.md) updates this section when it lands.

| | |
|---|---|
| Launch (editor) | `"<UE_5.9>\Engine\Binaries\Win64\UnrealEditor.exe" SkidPatrol.uproject -game` (after the test course lands it boots straight into it, with no map argument) |
| Launch (package) | unzip the playtest artifact, run `SkidPatrol.exe` |
| Controls (Classic, the first handling test) | W/S thrust/reverse · A/D turn · Shift boost-drift · R reset · Esc quit |
| Controls (Modern, coming next) | WASD or left stick: move relative to the camera · mouse or right stick: aim |
| Required content | binary assets live in Lore, not git. The Lore revision each build needs is recorded in `lore-manifest.json` (added with the test course) |

## Build and test

You need Windows, Unreal Engine 5.9, Visual Studio 2022 and PowerShell 7. Run `npm run check` to verify the workstation.

```
pwsh -NoProfile -File scripts/unreal/build.ps1                      # compile the editor target
pwsh -NoProfile -File scripts/unreal/test.ps1 -Filter SkidPatrol    # Unreal automation tests
pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Win64    # a Development package
npm test                                                            # harness and factory tests
```

## How this is built

- [Design](docs/design/README.md): the world, cast, missions and roadmap.
- [CLAUDE.md](CLAUDE.md): conventions, modules and the definition of done.
- [Factory](docs/factory.md): GitHub issues wake Claude agents that write the specs, code, tests and reviews. A human approves every spec and merges every pull request.

## Credits

Inspired by *Traffic Department 2192* (1994) by P-Squared Productions. Its genre, structure and tone inspire this game; its names, story, art and music are not used.
