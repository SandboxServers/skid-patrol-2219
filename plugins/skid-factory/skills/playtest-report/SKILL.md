---
name: playtest-report
description: File raw playtest notes into the factory. Sends a playtest.reported event so the playtest-analyst turns them into issues.
argument-hint: <notes file or pasted notes> [build/commit]
allowed-tools: Read, Bash(node factory/cli.mjs dispatch *), Bash(git rev-parse *)
---
# Playtest report

1. Collect the notes as plain text. Keep the tester's own words; add who played, which build (`git rev-parse --short HEAD` if it is the local build), hardware and session length.
2. Save them to a scratch file and send:
   `node factory/cli.mjs dispatch --type playtest.reported --file <notes.txt> --build <sha>`
   This needs `gh` logged in with access to the repo.
3. Tell the user the event was sent; the playtest-analyst opens issues labelled `playtest` within a few minutes.
