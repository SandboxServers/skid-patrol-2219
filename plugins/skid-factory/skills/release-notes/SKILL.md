---
name: release-notes
description: Draft player-facing release notes and itch.io/Steam update text for the range between two tags or since the last tag.
argument-hint: [from-tag] [to-ref]
allowed-tools: Read, Grep, Bash(git log *), Bash(git tag *), Bash(gh pr list *), Bash(gh issue list *)
---
# Release notes

1. Range: `git tag --sort=-creatordate` for the last tag; default `to` is `HEAD`.
2. Gather `git log --no-merges <from>..<to>`, merged PRs and closed issues in that window.
3. Write, in player language:
   - **New**, **Changed**, **Fixed**, **Known issues**.
   - A short store update post for itch.io/Steam.
4. Every store post credits Traffic Department 2192 (P-Squared Productions) as the inspiration, says the game is free and non-commercial, and uses none of TD2192's names, art or music.
