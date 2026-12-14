#!/usr/bin/env node
// PreToolUse: content goes through the editor and the story pipeline, never raw file writes.
import { readInput, projectDir, repoPath, block } from './lib/hook.mjs';
import { editVerdict, commandVerdict } from './lib/guards.mjs';

const input = readInput();
const ti = input.tool_input ?? {};
const why = input.tool_name === 'Bash' || input.tool_name === 'PowerShell'
  ? commandVerdict(ti.command)
  : editVerdict(repoPath(ti.file_path ?? ti.notebook_path, projectDir(input)));
if (why) block(why);
