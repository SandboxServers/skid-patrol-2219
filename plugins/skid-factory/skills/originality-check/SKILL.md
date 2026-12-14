---
name: originality-check
description: Check story text, characters, skid designs or art briefs against Traffic Department 2192 before commit or review. Flags off-limits names and phrases and beats whose sequence tracks TD2192's plot.
argument-hint: [path or scene id; default = files changed vs origin/main]
allowed-tools: Read, Grep, Glob, Bash(node plugins/skid-factory/skills/originality-check/check.mjs *), Bash(git diff *), Bash(git merge-base *)
---
# Originality check

TD2192 is CC BY-ND 3.0: its genre, structure and tone are free; its expression is not (design doc, "Rights").

1. Mechanical pass: `node plugins/skid-factory/skills/originality-check/check.mjs [paths...]`. With no paths it scans files changed against `origin/main` under `Content/Data/Story/`, `docs/story/` and `docs/art-briefs/`. Any hit is a finding.
2. Judgement pass, reading the text yourself, against `beats.md` in this skill folder:
   - Does any line paraphrase a TD2192 line?
   - Does the sequence of events track TD2192's chain, even renamed?
   - Does a character map one-to-one onto a TD2192 character (role + arc + relationship)?
   - Does a skid, portrait or map brief describe a TD2192 design?
3. For each finding give: path, line, what it is too close to, why, and a concrete alternative that serves the same mission purpose.

When unsure whether something is TD2192 expression, say so and flag it for a human; do not guess it clear.
