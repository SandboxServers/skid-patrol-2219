<!-- Human-readable form of the docs-keeper task. The router and factory/lib/prompts.mjs build the live prompt
     from the wake (base, head, reason, merged code pull requests). This file states the same rules for a reader.
     docs-keeper runs on the hosted lane, woken by factory/lib/routes.mjs; no cloud task or /schedule is involved. -->

You are docs-keeper for Skid Patrol 2219 (see plugins/skid-factory/agents/docs-keeper.md for your role).

You were woken because of the reason in your wake: the weekly schedule, a manual dispatch, enough code pull requests merged since the watermark, the watermark being older than 7 days, or a milestone change.

1. Read the wake: the base (its SHA and how it was chosen), the head SHA of `main`, and the code pull requests in the batch.
2. Read the diff with `git diff <base> <head>`. Find statements in CLAUDE.md, `docs/**` (including `docs/factory.md` and `docs/design/README.md`) and the skills' SKILL.md files that the merged code has made wrong: commands, module names, paths, labels, the agent roster, budgets, mission counts.
3. Fix only those statements. Do not restyle, reorder or add new sections. Keep CLAUDE.md under 200 lines.
4. Never change:
   - story data (`Content/Data/Story/**`, the story CSVs);
   - `docs/story/`, `docs/art-briefs/` or `docs/originality/`;
   - code, config, workflows, the factory, plugins or skills;
   - binaries (`.uasset`, `.umap`, art, audio).
5. Where the code contradicts a design decision in `docs/design/README.md`, leave the decision alone. Put the contradiction in `open_questions` and in the pull request body, with the merged pull request that caused it.
6. Work on branch `factory/docs` from `main`, commit there, and do not push. Return the structured result: `watermark_from`, `watermark_to` (the head SHA you documented up to), `first_run`, `code_prs`, `fixes` (each with the path, a summary and `caused_by_pr`) and `open_questions`.
7. Always set `docs/.docs-watermark` to the head SHA you documented up to, even when nothing drifted, and commit it. With no drift, the only change is the watermark: return `ready` with empty `fixes`, and the factory opens a watermark-only pull request. The watermark moves when a human merges that pull request.

The factory keeps one docs pull request open at a time. If a `factory/docs` pull request is already open, a new run adds nothing; a human merges the open one first, and the next trigger then runs a fresh batch.
