# Skid Patrol 2219 — a Traffic Department 2192 spiritual successor

*Design document · Dec 14, 2026 · Steven*

> How the repository implements the harness and factory described here, and where it departs from this document, is in [`docs/factory.md`](../factory.md).

## Summary

Build **Skid Patrol 2219** (working title) in Unreal Engine 5.9: an original top-down hoverskid shooter that captures what made *Traffic Department 2192* unforgettable, and pairs it with the combat people remember TD2192 having. It is a free, non-commercial fan project, built solo with Claude Code, for Windows, Linux, macOS, Steam Deck and the web. Ship episode one first as a free demo, the way P-Squared shipped TD2192's first episode as shareware.

- **The heart:** a hard heroine the game never excuses, permanent losses, a big text-first script, iconic skids and a driving soundtrack. Same spirit; every name, line and note new.
- **The fix:** tight controls, smarter enemy AI, a distinct objective in every mission, and story beats that change the cockpit (implant glitches in episode two, squad command in episode three).
- **The look:** a real 3D city at night, lit with MegaLights and Lumen Lite, with a one-key Classic mode that renders it like a 1994 VGA game.
- **The build:** Claude Code working in the editor through Unreal MCP, all story in data tables, Lore for version control.
- **The line:** TD2192's names, script, art and music are off limits under its license; its genre, structure and tone are not.

## Why TD2192 is remembered

People remember TD2192 for Marta Velasquez and her story, not for the shooting. Every retrospective lands in the same place: the writing and the lead carried a game whose combat was thin. The remake has to protect the first and fix the second.

### What players loved

- **A protagonist you could not ignore.** Velasquez is abrasive, vengeful and often cruel, and the game never excuses it. PC Gamer's Crapshoot column called her a memorable, unusually unsympathetic heroine and told readers to play it for her and the story ([PC Gamer][pcg]).
- **A story with real consequences.** Her father is killed by Vultures in sight of home base; she is sabotaged by a colleague, rebuilt as a half-cyborg, kills her own wingwoman in a berserk rage, and ends up in command of a force that half deserts her ([PC Gamer][pcg], [Obscuritory][obs]). Allies die. Nothing resets.
- **Volume and ambition.** Every mission has a scene before and after it, roughly 50,000 words across 60 missions ([Wikipedia][wiki]). It reads like a pulp novel delivered between sorties.
- **A cast around the hangar.** A sparring dispatcher, a robot bartender, a smarmy agent she punches out: small recurring faces that made the base feel lived in ([PC Gamer][pcg]).
- **The music.** MobyGames reviewers and Obscuritory both single out the soundtrack ([MobyGames][moby], [Obscuritory][obs]). Part of it was written by a 13-year-old Owen Pallett, credited as Michael Pallett-Plowright ([Wikipedia][wiki]).
- **The skids.** Ship designs were a standout; fans still build Lego models of them ([PC Gamer][pcg], [Wikipedia][wiki]).

### What memory smooths over

- Loose controls, no dedicated reverse, and a two-step missile launch ([MobyGames][moby]).
- Enemy AI that circles predictably; most of the 60 missions play alike, and the opening and closing missions are functionally identical ([PC Gamer][pcg]).
- After the first episode, new music, cutscenes and gameplay twists stop arriving ([Obscuritory][obs]).
- The story never changes what you do in the cockpit: Velasquez becomes a commander, but you never command anyone ([PC Gamer][pcg]).
- A rushed ending and a weak final boss ([MobyGames][moby], [Obscuritory][obs]).

**The design rule this sets:** a new story with the same nerve, a new cast as sharp, skids as iconic, and a cockpit as good as people remember TD2192's being. *Every story beat should change what the next mission asks of you.*

## The original game

TD2192 is a 1994 DOS top-down shooter: 60 story missions across three episodes, flown in a hoverskid over a war-torn city.

| Item | Detail |
|---|---|
| Release | April 30, 1994; preview demo April 3, 1994 ([Wikipedia][wiki]) |
| Developer | P-Squared Productions; published by Safari Software, distributed by Epic MegaGames ([Wikipedia][wiki]) |
| Design | John Pallett-Plowright, Robert A. Allen, Michael Pallett-Plowright |
| Writing | Christopher Perkins |
| Art | Samuel Goldstein, Bruce Hsu, John Pallett-Plowright, Michael Taylor |
| Music | Robert A. Allen; tracks by John and Michael (Owen) Pallett-Plowright |
| Episodes | Alpha: Process of Elimination · Beta: Cyborg Psychosis · Gamma: Ultimatum, 20 missions each ([MobyGames][moby]) |
| Setting | Vulthaven, on the desert planet Seche, 2192; its moon Kolor appears later ([Wikipedia][wiki], [Obscuritory][obs]) |
| Mission types | Stop Vulture patrols, escort supply trucks; one helicopter mission and a scripted crash in Alpha ([Obscuritory][obs]) |
| Navigation | A compass to the next target plus a minimap; the small viewport made the minimap essential ([Obscuritory][obs]) |
| Mature content | Profanity and innuendo, with a toggle at start to turn it off ([Wikipedia][wiki]) |
| License | Freeware under CC BY-ND 3.0 since 2007 ([Wikipedia][wiki]) |

**The world in one line:** the Vultures, a mob-like gang of skid pilots, control Seche's trade and media, and the Traffic Department, holding the largest remaining stock of vehicles, weapons and pilots, became the last resistance ([Obscuritory][obs]).

**The arc in one line:** Alpha is a war story, Beta turns Velasquez into a cyborg and a killer, Gamma puts her in charge of what is left, ending as a half-cyborg ruler of the planet ([Obscuritory][obs], [PC Gamer][pcg]).

> **Open question:** the exact weapon list, skid classes and wingman roster are not documented in the sources opened here. Playing the freeware release (episode by episode) and logging every weapon, enemy type and mission objective is milestone 0's first task.

## Rights: an original game in TD2192's spirit

Skid Patrol 2219 is an original game. It takes TD2192's genre, structure and tone, which anyone may use, and none of its expression, which the license protects. No license is sought.

**What the license allows.** TD2192 is under CC BY-ND 3.0 ([Wikipedia][wiki]). Anyone may copy and redistribute the original, even commercially; but if you remix, transform or build upon it, you may not distribute the result ([Creative Commons][cc]). A remake with the same characters and story is that kind of adaptation. A Creative Commons license is non-exclusive, so the copyright holders can still grant a separate license on their own terms. This is general information, not legal advice; a short consult with an IP lawyer before any public release is worth the money.

### Free to use: ideas, genre and structure

- Top-down hoverskid combat with momentum, radar and compass
- A story told in dialogue scenes before and after missions
- A flawed, unsympathetic lead; allies who die for good
- A civil force turned last-ditch resistance army
- Three episodes, the first released free
- Intercept, escort and defend missions

### Off limits: TD2192's expression

- The title *Traffic Department 2192* and the Traffic Department name
- Velasquez, her father, and every other named character
- Vulthaven, Seche, Kolor and the Vultures
- Any line of the script, and its specific chain of plot events
- Sprites, portraits, skid designs and maps
- The music, including re-recordings, covers and quotes

### Guardrails

- Write every scene fresh, never with TD2192's script open beside the draft.
- Design skids and characters from new reference, not from the original sprites.
- Check each episode outline against TD2192's plot before writing scenes; change any beat that reads as a copy.
- Play the original freely for research. Unmodified copies may be shared, so the project page can link to it as the inspiration ([Creative Commons][cc]).
- Credit TD2192 and P-Squared Productions as the inspiration on the title screen and the store page.

## Story and characters

Write an original story with TD2192's nerve: a lead you can't fully like, a war that costs her almost everyone, and a fall that changes how you fly. Every name here is a working name from the browser prototype.

### The spirit to keep

- **A lead the game never excuses.** TD2192's heroine stuck with players because she was hard to like ([PC Gamer][pcg]). Ours earns that reaction her own way.
- **Consequences that stick.** Allies die and stay dead; nothing resets.
- **Volume.** A full scene before and after every mission, as TD2192 had ([Wikipedia][wiki]).
- **A mature-content toggle** at start, as the original offered ([Wikipedia][wiki]).

### The story (working draft)

- **Setting.** Port Halcyon, a storm-wracked coastal megacity in 2219. The Halcyon Transit Authority runs the skyways. When the Corvid Choir, a cult that rewires drones with a broadcast "song", seizes the traffic grid, Transit's interdiction wing is the only armed force left.
- **Lead.** Lt. Rhea Castellan, the wing's best pilot and its least trusted. She grew up inside the Choir and still carries the neural implant they gave her as a child. Abrasive and secretive, she will burn anyone to keep that past buried.
- **Cast.** Capt. Ilya Odegard, her commander, quietly selling patrol routes to the Choir. Sgt. "Pick" Okafor, the signals tech who becomes her only friend. The Cantor, the Choir's voice on every channel. A dispatcher and a hangar crew chief who give the base its life.
- **Episode one, *The Song*.** A war story: Rhea hunts Choir relays district by district while the Cantor taunts her with what she used to be.
- **Episode two, *Feedback*.** Her implant wakes. The Choir starts reading her position through it, and a squad dies because of it. Her secret comes out, and the wing turns on her.
- **Episode three, *Last Broadcast*.** Odegard's betrayal breaks the Authority. Rhea takes command of whoever will still fly with her and takes the fight to the Choir's Spire.

### Presentation

- **A hangar hub** between missions: dispatch desk, bar, briefing room, hangar. Optional conversations add texture; required ones carry the plot.
- **Wingmen with records:** names, portraits, personalities and service records on the hangar board. Who you lost stays on it.
- **Story that changes the cockpit:** the implant adds HUD layers, and in episode two it glitches the controls whenever the Choir pushes in. Episode three gives you squad orders.
- **Text-first dialogue:** portrait, name, line, with subtle portrait animation. Voice acting optional, later.
- **Pacing:** 15 missions per episode, 45 total, each with a distinct objective, and a multi-phase finale; reviewers found TD2192's later missions repetitive and its ending rushed ([Obscuritory][obs], [MobyGames][moby]).

## Gameplay design

The cockpit keeps the original's drift-and-shoot feel and fixes every complaint reviewers logged: controls, AI, repetition, and a story that never touched the action.

| TD2192 complaint | Skid Patrol answer |
|---|---|
| Loose controls, no dedicated reverse ([MobyGames][moby]) | Two schemes: Classic (rotate and thrust) and Modern (twin-stick). Dedicated reverse and a boost-drift on both. The skid floats, but it answers. |
| Two-step missile launch ([MobyGames][moby]) | One button per weapon slot; seekers lock on the target nearest your aim. |
| AI that drives in circles ([PC Gamer][pcg]) | Choir pilots fly in packs with roles (striker, flanker, ace), use cover, break off when damaged and call reinforcements. Built on Unreal's State Tree. |
| Most missions alike ([PC Gamer][pcg]) | Every mission carries one new objective or twist. |
| Small viewport, minimap carries the play ([Obscuritory][obs]) | Wider view with speed-driven zoom; compass and minimap kept as homage and navigation. |
| You never command, even as commander ([PC Gamer][pcg]) | Wingman orders from episode two on; squad loadouts and who flies in episode three. |

### Mission types

Intercepts and escorts echo TD2192; the rest extend them.

1. **Intercept:** catch a Choir drone pack before it reaches a district.
2. **Convoy escort:** keep supply haulers alive through ambush points.
3. **Defend:** hold a depot or relay tower through waves.
4. **Pursuit:** chase a fleeing ace through civilian traffic without hitting it.
5. **Heavy sortie:** a slower gunship with its own handling model.
6. **Recon:** reach a point undetected, sensors on, weapons cold.
7. **Strike:** hit a fortified Choir broadcast site with ground defences.
8. **Ace duel:** a named Choir pilot, one on one.
9. **Boss:** multi-phase encounters at each episode's close.

**Skids and loadouts.** Several skid classes (light interceptor, standard patrol, heavy gunship) and a hangar loadout screen: primary guns, a secondary slot (seekers, mines, EMP) and a utility slot (shield booster, decoys). TD2192's weapon roster gets logged in milestone 0 as a reference for feel, not as a list to copy.

**Damage and consequence.** Shields regenerate, armour does not; damage carries between linked missions. Lost wingmen stay lost. Difficulty settings change enemy accuracy and numbers, never the story.

**Lane rule for intercepts.** The target courier flies its own lane, apart from both player lanes (the main channel and the service lane). A shot counts only when the shooter shares the courier's lane, or when the courier is on the final straight (the last 350 m of its route). Being in range does not change this: a pilot in an adjacent lane at 60 m cannot hit a courier that is still off the straight. The 60 m range is a separate check.

## Visual direction and modern graphics

Build Port Halcyon as a real 3D city seen from a near-top-down camera, then light it like a night war zone. The read stays 1994: a skid in the middle, the city scrolling under it. The 2026 render is what you see in that frame.

### Look

- **Port Halcyon at night.** Rain-slick concrete, sodium streetlights, Transit cyan against Choir magenta, storm haze off the sea.
- **Camera.** Narrow field of view with 10 to 15 degrees of tilt, so buildings have sides and shadows; zooms out with speed.
- **Skids as heroes.** Ship designs were TD2192's standout ([PC Gamer][pcg]). Ours need the same character from new designs: hover glow, thrust wash on wet roads, damage states, paint per pilot.
- **Classic mode.** A one-key toggle to a 320×200 VGA-palette post-process with scanlines: same game, rendered as memory, using our own assets.

### Unreal features and what each does for this game

| Feature | Status | Use in the game |
|---|---|---|
| MegaLights: many dynamic shadowed lights at roughly fixed cost | Production-ready in 5.8 ([Epic forums][ue58]) | Every streetlight, neon sign, muzzle flash, tracer and burning wreck casts real light and shadow |
| Lumen Lite: global illumination about 2× faster than Lumen high quality | Beta in 5.8 ([Guru3D][guru]) | Explosions light up alleys; fires bounce colour off walls, at 60 fps on mid-range hardware |
| Nanite with faster culling in 5.9 ([Epic][ue59]) | Production | Dense rooftop detail (vents, antennas, wreckage) at no LOD-authoring cost |
| Niagara particles | Production | Sparks, debris, sand storms, rain, shield hits, the cyborg HUD glitch |
| Dynamic Wind, reacting to explosions ([Epic][ue59]) | Experimental in 5.9 | Awnings, cables, palms and litter blown back by blasts and skid wash |
| Fog screen-space scattering ([Epic release notes][ue58rn]) | Experimental in 5.8 | Searchlights and headlights cutting through dust and smoke |
| Substrate Toon Shading ([Epic release notes][ue58rn]) | Experimental in 5.8 | Optional stylised look for portraits and the hangar hub |
| Procedural Content Generation (PCG) | Production since 5.7 | City districts generated from hand-drawn road layouts, then dressed by hand |
| Browser builds via WebAssembly and WebGPU | Experimental in 5.9; source build, C++ project, best in Chrome ([Epic][ue59]) | A playable demo of episode one on a web page, as the shareware release was in 1994 |

Browser builds use the mobile renderer ([Epic][ue59]), so the web demo will not have MegaLights or Lumen; Classic mode is the natural fit there.

**Performance target:** 60 fps at 1440p on a mid-range GPU with Lumen Lite and MegaLights on; a scalability preset with both off for the Steam Deck class.

## Technical architecture and AI workflow

Build on Unreal Engine 5.9 (released December 10, 2026) with Claude Code working inside the editor through Unreal MCP; you stay the director and playtester.

![Build pipeline: you direct Claude Code, which works in the Unreal Engine 5.9 project through Unreal MCP; the project is versioned in Lore and built for every platform](img/build-pipeline.svg)

**How Claude works in the editor.** The Unreal Assistant runs Claude Code, Codex, Cursor or OpenCode in an editor side panel, and deep-links to every Blueprint or Material node the agent changed ([Epic][ue59]). Unreal MCP launches with the editor, keeps agent sessions alive across restarts, shows the agent viewport screenshots, and adds toolsets for rendering, profiling, testing and level building ([Epic][ue59]). It runs tool calls one at a time on the game thread, so one agent drives the editor at a time ([Epic docs][mcp]).

**Project layout.**

- Gameplay in small C++ modules: skid movement, weapons, Choir AI (State Tree), mission runtime. Blueprints only for mission scripting and one-off events, so logic stays reviewable in diffs.
- All story content in data tables: every line of dialogue, character, faction and mission definition. Writing stays editable without touching code, and the code stays portable to Unreal Engine 6.
- One PCG graph per district type, fed by hand-drawn road layouts.

**Version control: Lore.** Epic's open-source, MIT-licensed system for code plus large binary assets, at v0.12 in late October 2026 and still pre-1.0 ([Assembla][lore]). Unreal 5.9 adds an experimental Lore plugin to the editor ([Epic][ue59]). Host it yourself on an x86 server, or use Anchorpoint's managed Lore, free for the first 10 users and 250 GB while Lore is in beta ([Anchorpoint][anchor]). Fallback: Perforce, free up to five users ([Assembla][lore]).

**Hardware.** A Windows workstation with a current GPU runs the editor and Claude Code side by side. The web demo needs a source build of the engine and a C++ project ([Epic][ue59]).

**Platforms.** Windows is the reference build; every other target gets its own scalability preset.

| Platform | How it gets built | Rendering | Notes |
|---|---|---|---|
| Windows | On the dev workstation | Full: MegaLights, Lumen Lite | Reference platform for tuning |
| Linux | Cross-compiled from Windows with Epic's Linux toolchain | Full | The same build serves Steam Deck |
| Steam Deck | Linux build plus a Deck preset | Lumen Lite and MegaLights reduced or off, 800p target | Test on the device every milestone |
| macOS | GitHub Actions macOS runner with Xcode, or a friend's Mac | Metal, scaled presets | An Unreal install is large; if hosted runners run short on disk, register a friend's Mac as a self-hosted runner |
| Web | Source-built engine, C++ project, WebAssembly and WebGPU, mobile renderer ([Epic][ue59]) | Classic mode | Best in Chrome; the episode one demo lives here |

As a free release, it can go out on itch.io and as a free game on Steam. A Steam page also lets Steam Deck owners install it directly.

## AI SDLC harness

Package the whole harness as one Claude Code plugin, `skid-factory`, kept in the game repo, so your desk, GitHub Actions and cloud scheduled tasks all load the same agents, skills and hooks. A plugin can hold skills, subagents, hooks and MCP servers and installs as one unit; installed at project scope, it is enabled for everyone working in the repository through the committed `.claude/settings.json` ([Claude Code docs: plugins][cc-plugins]).

| Extension point | What it does | How Skid Patrol uses it |
|---|---|---|
| `CLAUDE.md` and `.claude/rules/` | Standing instructions loaded every session; keep each CLAUDE.md under 200 lines, and use rules with a `paths` field that load only when matching files are touched ([memory][cc-memory]) | Root CLAUDE.md: build commands, module map, definition of done, the originality guardrails. Path rules: `Source/**` for Unreal C++ conventions, `Content/Data/Story/**` for the voice guide, `.github/**` for CI conventions |
| Subagents | Own context window, system prompt, tool list, model, permission mode, preloaded skills, scoped hooks, persistent memory, optional git-worktree isolation and background running; up to three levels of nesting and at least 20 running at once ([subagents][cc-sub]) | The factory roster below: one definition per role, each with only the tools that role needs, worktree isolation for anything that edits code |
| Skills | A `SKILL.md` with frontmatter; only the description sits in context until invoked, scripts run without loading; custom commands have merged into skills ([skills][cc-skills]) | `/new-mission`, `/new-enemy`, `/write-scene`, `/originality-check`, `/build-platform`, `/playtest-report`, `/release-notes`. Each bundles templates and helper scripts |
| Hooks | 36 lifecycle events; command, HTTP, MCP-tool, prompt and agent hook types; exit code 2 blocks on events that can block ([hooks][cc-hooks]) | Guardrails and event emission (next table) |
| MCP servers | Tools from outside Claude Code; Unreal MCP gives editor control, screenshots, profiling and testing toolsets ([Epic][ue59]) | Unreal MCP on the Windows workstation; GitHub's tools in CI |
| Headless mode and Agent SDK | `claude -p` with JSON or schema-checked output, `--bare` for fast scripted starts, permission modes such as `auto` and `dontAsk`, `--permission-prompts none` for unattended runs ([headless][cc-headless]) | Every factory worker on the build box is a `claude -p` run whose structured result becomes the next event |
| GitHub Actions | `claude-code-action@v1`: `@claude` mentions, or a `prompt` that can be a skill or plugin skill, on any GitHub event or schedule ([GitHub Actions][cc-gha]) | Issue triage, PR review, originality review, nightly reports |
| Cloud scheduled tasks | Saved prompt plus repositories, fired by schedule, API call or GitHub event, on Anthropic's cloud; research preview ([scheduled tasks][cc-routines]) | Repo-only chores that need no Unreal: weekly backlog grooming, design-doc drift checks |
| Agent teams | A lead plus teammates with a shared task list and direct messaging; experimental, off by default, and not available in `-p` runs ([agent teams][cc-teams]) | Interactive pushes at your desk only, such as a design, code and test trio building one mission |

### Hooks that run the guardrails

| Hook event | Check | Effect |
|---|---|---|
| `SessionStart` | Load current milestone, last CI result and open blockers | Every session starts with the factory's state |
| `PreToolUse` on Edit and Write | Block direct edits to binary `.uasset` and `.umap` files and to `Content/Data/Story/**` outside `/write-scene` | Content goes through the editor and the story pipeline, never raw file writes |
| `PostToolUse` on Edit to `Source/**` | Run clang-format and a fast compile of the touched module | Errors land in Claude's next turn |
| `TaskCompleted`, `SubagentStop` | Tests for the touched module must pass | Exit 2 refuses "done" until they do |
| `Stop` (HTTP hook) | POST a summary of the session to the event bus | Desk sessions become factory events too |

**Lanes.** Unreal needs the Windows workstation and its GPU, so anything that opens the editor, compiles the game or profiles it runs there as a GitHub self-hosted runner. Text-only work (triage, review, docs, story drafts) runs on GitHub-hosted runners or cloud scheduled tasks. Use a subscription token (`CLAUDE_CODE_OAUTH_TOKEN`) for the Action, which Pro, Max, Ultra, Team and Enterprise plans support ([GitHub Actions][cc-gha]).

**Three rules that keep the chain safe.**

1. GitHub does not trigger workflows from commits made with the default `GITHUB_TOKEN`, so agents must push as the Claude GitHub App or a custom app token for the next stage to fire ([GitHub Actions][cc-gha]).
2. The Action rejects bot actors unless listed in `allowed_bots` ([GitHub Actions][cc-gha]). List only the factory's own app, and give every event a hop counter so no chain runs more than five steps without you.
3. A `claude -p` run without `--bare` executes the repository's hooks and MCP servers with no trust prompt ([headless][cc-headless]); the build box runs only branches from your own repository, never forks.

## Event-driven software factory

GitHub is the event bus: issues, labels, pull requests and check runs are the events, and `repository_dispatch` carries the custom ones (`build.failed`, `playtest.reported`). Each event wakes one agent, the agent's output is the next event, and nothing reaches `main` or a store without you.

![Software factory: nine stages from issue to release, two human gates (approve the spec, merge) and two feedback loops (build.failed, playtest.reported)](img/software-factory.svg)

The dashed lines are the feedback loops: a failed build goes back to the implementer, and every playtest becomes new issues.

### Agent roster

| Agent | Woken by | Lane | Model | Produces |
|---|---|---|---|---|
| triage | `issues.opened` | GitHub-hosted | Haiku | Labels, duplicates closed, `needs-spec` |
| spec-writer | label `needs-spec` | GitHub-hosted | Sonnet | Design brief as an issue comment |
| architect | brief on a systems issue | GitHub-hosted | Opus | Module plan and test plan |
| cpp-implementer | label `spec:approved` | Windows box, worktree | Haiku | Pull request with code and tests |
| content-builder | label `spec:approved` on content issues | Windows box, Unreal MCP | Sonnet | Levels, PCG graphs, Blueprints in a PR |
| story-writer | label `spec:approved` on story issues | GitHub-hosted | Opus | Dialogue rows in the story data tables |
| test-engineer | `pull_request.opened` | Windows box | Sonnet | Unreal Automation tests for the change |
| code-reviewer | `pull_request.synchronize` | GitHub-hosted | Sonnet | Inline review comments |
| originality-reviewer | PR touching `Content/Data/Story/**` or art briefs | GitHub-hosted | Sonnet | Pass, or a blocking comment naming the too-close beat |
| perf-sentinel | `check_run` success on the game build | Windows box, Unreal MCP | Sonnet | Frame-time report against budget |
| build-doctor | `build.failed` | Windows box | Sonnet | Diagnosis and a fix commit on the same PR |
| playtest-analyst | `playtest.reported` | GitHub-hosted | Sonnet | One issue per finding, linked to the build |
| release-captain | tag `v*` | macOS and Windows runners | Sonnet | Packages, changelog, store text drafts |
| docs-keeper | hosted batch: weekly schedule, manual dispatch, or merged code PRs past a threshold or age ([docs batch](factory.md#docs-batch)) | GitHub-hosted | Sonnet | PR on `factory/docs` updating `docs/` and CLAUDE.md to the merged code |

Models are starting points: subagents accept `sonnet`, `opus`, `haiku`, `fable` or a full model ID ([subagents][cc-sub]). Tune by cost and quality once runs pile up; `--output-format json` reports each run's estimated cost ([headless][cc-headless]).

### Quality gates

| Gate | Who | Passes when |
|---|---|---|
| Spec approval | You | You add `spec:approved` |
| Build and tests | CI | Game compiles for Windows and Linux; automation tests pass |
| Performance | perf-sentinel | Frame time within budget on the reference scene |
| Review | code-reviewer, originality-reviewer | No blocking comments open |
| Merge | You | You merge; branch protection allows no one else |
| Release | You | You publish the drafted release to itch.io and Steam |

**Where it starts.** Milestone 0 builds the plugin skeleton, CLAUDE.md and the triage, spec-writer and code-reviewer agents. Each later milestone adds the agents its work needs, so the factory grows with the game instead of before it.

## Audio and music

The soundtrack is one of the three things people remember ([MobyGames][moby], [Obscuritory][obs]), so it gets the same care as the story.

- **An original score in the 1994 spirit:** driving synth and guitar, written fresh. No re-recordings, covers or quotes of TD2192's music; the license rules them out.
- **Classic mode** plays tracker-style arrangements of the same themes; modern mode plays the full score.
- **Adaptive music in MetaSounds.** Each mission theme has patrol, contact and crisis layers that cross-fade on threat level, with stingers for kills and wingman losses.
- **Radio chatter.** Dispatch and wingmen talk during missions in short barks, so the cast lives in the cockpit and not just between sorties.
- **Solo route:** compose in a tracker or DAW, or commission one composer for the three main themes and arrange the rest.

## Roadmap

Ship the way TD2192 did: episode one first as a free demo, then episodes two and three ([MobyGames][moby]).

![Roadmap: five phases, each closed by a gate — research and rights, cockpit prototype, vertical slice, episode one, episodes two and three](img/roadmap.svg)

Phases are drawn equal; as a solo build with Claude Code, no dates are set yet. Milestone 0 costs only play time and writing.

## Risks and open questions

The biggest risk is scope for one developer; the second is drifting too close to the original.

| Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|
| Scope: 45 missions and a novel-length script, as TD2192's ran about 50,000 words ([Wikipedia][wiki]) | High | Years of work for one developer | Ship episode one first, as TD2192 shipped its first episode as shareware ([MobyGames][moby]) |
| Too close to TD2192: names, plot beats or designs | Low if the guardrails hold | A takedown request | Rights guardrails; check each episode outline against the original before writing scenes |
| Unreal Engine 6 lands mid-project; early access expected in 2027 ([PC Gamer][pcg59]) and Verse becomes its core language ([GamesBeat][gb]) | High | Migration work | Build on 5.9; keep gameplay logic in data and small C++ modules; evaluate UE6 at early access |
| Unreal MCP, browser builds and the Lore plugin are experimental in 5.9 ([Epic][ue59]) | High | Tooling breaks between versions | Pin engine and plugin versions; treat AI tooling as accelerant, not dependency |
| Lore is pre-1.0: APIs can still change, and file locking is advisory only ([Assembla][lore]) | Medium | Lost time, not lost work | Pin server, CLI and client versions together; nightly backups of the store |
| Nostalgia gap: it plays better but feels less like 1994 | Medium | The heart goes missing | Classic mode; playtest with people who played TD2192 |

**Decided:**

- **Rights:** an original spiritual successor; no license sought.
- **Release:** free and non-commercial; no sales, no paid tiers.
- **Team:** solo, building with Claude Code; collaborators welcome but not planned for.
- **Platforms:** Windows, Linux, macOS, Steam Deck and web.

## Sources

**The original game**

- [Traffic Department 2192 — Wikipedia][wiki]
- [Crapshoot: Traffic Department 2192 — PC Gamer][pcg]
- [Traffic Department 2192 — MobyGames][moby]
- [Traffic Department 2192 — Obscuritory][obs]
- [CC BY-ND 3.0 deed — Creative Commons][cc]

**Unreal Engine and tooling**

- [Unreal Engine 5.9 is now available — Epic Games][ue59]
- [Unreal Engine 5.9 is here — PC Gamer][pcg59]
- [Unreal Engine 5.8 released — Epic forums][ue58]
- [Unreal Engine 5.8 release notes — Epic][ue58rn]
- [Unreal Engine 5.8 debuts Lumen Lite and production-ready MegaLights — Guru3D][guru]
- [Unreal MCP in Unreal Editor — Epic docs][mcp]
- [Verse, Lore and Unreal Engine 6 — GamesBeat][gb]
- [Lore vs Perforce — Assembla][lore]
- [Hosted Lore version control — Anchorpoint][anchor]

**Claude Code harness**

- [Plugins overview — Claude Code docs][cc-plugins]
- [Subagents — Claude Code docs][cc-sub]
- [Skills — Claude Code docs][cc-skills]
- [Hooks reference — Claude Code docs][cc-hooks]
- [Memory and CLAUDE.md — Claude Code docs][cc-memory]
- [Run Claude Code programmatically — Claude Code docs][cc-headless]
- [Claude Code GitHub Actions — Claude Code docs][cc-gha]
- [Scheduled tasks — Claude Code docs][cc-routines]
- [Agent teams — Claude Code docs][cc-teams]

[wiki]: https://en.wikipedia.org/wiki/Traffic_Department_2192
[pcg]: https://www.pcgamer.com/crap-shoot-traffic-department-2192/
[moby]: https://www.mobygames.com/game/dos/traffic-department-2192
[obs]: https://obscuritory.com/?p=5126
[cc]: https://creativecommons.org/licenses/by-nd/3.0/
[ue59]: https://www.unrealengine.com/news/unreal-engine-5-9-is-now-available
[pcg59]: https://www.pcgamer.com/hardware/unreal-engine-5-9-is-here-and-surprise-surprise-its-stuffed-with-generative-ai-tools-although-games-can-run-in-web-browsers-now-so-thats-pretty-cool/
[ue58]: https://forums.unrealengine.com/t/unreal-engine-5-8-released/2729274
[ue58rn]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-5-8-release-notes
[guru]: https://guru3d.com/story/unreal-engine-58-debuts-lumen-lite-and-productionready-megalights/
[mcp]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-mcp-in-unreal-editor
[gb]: https://gamesbeat.com/how-epic-games-plans-to-unify-its-developer-and-creator-ecosystems-using-verse-lore-and-unreal-engine-6-exclusive/
[lore]: https://get.assembla.com/blog/lore-vs-perforce/
[anchor]: https://www.anchorpoint.app/lore-hosting
[cc-plugins]: https://code.claude.com/docs/en/plugins/overview.md
[cc-memory]: https://code.claude.com/docs/en/memory.md
[cc-sub]: https://code.claude.com/docs/en/sub-agents.md
[cc-skills]: https://code.claude.com/docs/en/skills.md
[cc-hooks]: https://code.claude.com/docs/en/hooks.md
[cc-headless]: https://code.claude.com/docs/en/headless.md
[cc-gha]: https://code.claude.com/docs/en/github-actions.md
[cc-routines]: https://code.claude.com/docs/en/routines.md
[cc-teams]: https://code.claude.com/docs/en/agent-teams.md
