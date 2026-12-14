---
name: new-enemy
description: Scaffold a new Choir enemy - a design sheet with stats and behaviour, the State Tree task list, and the C++/data stubs the cpp-implementer will fill.
argument-hint: <EnemyId> "<one-line role>"
allowed-tools: Read, Grep, Glob, Write
---
# New enemy

Choir enemies are rewired drones, gang skids and turrets. AI runs on State Tree in C++ (`Source/SkidPatrolAI/`); tuning lives in data, not code.

1. Copy `sheet.md` from this folder to `docs/enemies/<EnemyId>.md` and fill it: role, silhouette (readable top-down at 1440p), stats, attack pattern, tells, counterplay, which missions use it.
2. Name the State Tree tasks and conditions it needs. Reuse existing ones from `Source/SkidPatrolAI/` where they exist; list new ones explicitly.
3. Open an issue (`gh issue create --label kind:systems --title "Enemy: <EnemyId>"`) linking the sheet, so the factory specs and builds it.

Keep designs original: no TD2192 enemy skid designs or names.
