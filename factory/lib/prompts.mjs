// What each headless agent run is told, and which tools it may use.
// Role instructions live in plugins/skid-factory/agents/<agent>.md; this adds the event.

const READ = ['Read', 'Grep', 'Glob', 'Bash(git log *)', 'Bash(git diff *)', 'Bash(git show *)', 'Bash(git status *)'];
const GH_READ = ['Bash(gh issue view *)', 'Bash(gh issue list *)', 'Bash(gh search issues *)', 'Bash(gh pr view *)', 'Bash(gh pr diff *)', 'Bash(gh release list *)'];
const EDIT = ['Edit', 'Write', 'Bash(git checkout *)', 'Bash(git switch *)', 'Bash(git add *)', 'Bash(git commit *)', 'Bash(git restore *)', 'Bash(git rm *)', 'Bash(git mv *)'];
const UNREAL = ['Bash(pwsh -NoProfile -File scripts/unreal/*)', 'Bash(clang-format *)'];
const HARNESS = ['Bash(npm test*)', 'Bash(node --test *)'];
const SCENE = ['Bash(node plugins/skid-factory/skills/write-scene/scene.mjs *)'];

/** --allowedTools per agent. Runs use --permission-mode dontAsk, so anything else is denied. */
export const TOOLS = {
  'triage': [...READ, ...GH_READ],
  'spec-writer': [...READ, ...GH_READ, 'WebFetch', 'WebSearch'],
  'architect': [...READ, ...GH_READ],
  'cpp-implementer': [...READ, ...GH_READ, ...EDIT, ...UNREAL, ...HARNESS],
  'content-builder': [...READ, ...GH_READ, ...EDIT, ...UNREAL, 'mcp__unreal'],
  'story-writer': [...READ, ...GH_READ, ...SCENE, 'Bash(git checkout *)', 'Bash(git switch *)', 'Bash(git add *)', 'Bash(git commit *)'],
  'test-engineer': [...READ, ...GH_READ, ...EDIT, ...UNREAL, ...HARNESS],
  'code-reviewer': [...READ, ...GH_READ],
  'originality-reviewer': [...READ, ...GH_READ],
  'perf-sentinel': [...READ, ...UNREAL, 'mcp__unreal'],
  'build-doctor': [...READ, ...GH_READ, ...EDIT, ...UNREAL, ...HARNESS],
  'playtest-analyst': [...READ, ...GH_READ],
  'release-captain': [...READ, ...GH_READ],
};

const subjectLine = (s) => ({
  issue: `issue #${s.number}`,
  pr: `pull request #${s.number} (branch \`${s.headRef}\`, head ${s.headSha?.slice(0, 12)})`,
  tag: `tag \`${s.tag}\``,
  commit: `commit ${s.headSha?.slice(0, 12)}`,
  none: 'no subject',
}[s.type] ?? JSON.stringify(s));

const TASK = {
  'triage': (s) => `Triage ${subjectLine(s)}. Read it with \`gh issue view ${s.number} --comments\`. Look for duplicates with \`gh search issues\` in this repository.`,
  'spec-writer': (s) => `Write the design brief for ${subjectLine(s)}. Read it with \`gh issue view ${s.number} --comments\`.`,
  'architect': (s) => `Plan modules and tests for ${subjectLine(s)}. The approved brief is in its comments: \`gh issue view ${s.number} --comments\`.`,
  'cpp-implementer': (s) => `Implement ${subjectLine(s)}. Brief and plan are in its comments. Create branch \`factory/issue-${s.number}\` from the default branch, commit there, and do not push.`,
  'content-builder': (s) => `Build the content for ${subjectLine(s)}. Create branch \`factory/issue-${s.number}\`, commit there, and do not push.`,
  'story-writer': (s) => `Write the scenes for ${subjectLine(s)} with the write-scene skill. Create branch \`factory/issue-${s.number}\`, commit there, and do not push.`,
  'test-engineer': (s) => `Add Unreal Automation tests for ${subjectLine(s)}. You are on its branch. Commit the tests; do not push.`,
  'code-reviewer': (s) => `Review ${subjectLine(s)}. Read the diff with \`gh pr diff ${s.number}\`.`,
  'originality-reviewer': (s) => `Review ${subjectLine(s)} for originality against the guardrails. Read the diff with \`gh pr diff ${s.number}\`.`,
  'perf-sentinel': (s) => `Measure frame time on the reference scene for ${subjectLine(s)} with \`pwsh -NoProfile -File scripts/unreal/perf.ps1\`.`,
  'build-doctor': (s, d) => `The build failed for ${subjectLine(s)} at stage \`${d?.stage ?? 'unknown'}\`. Log excerpt:\n\n\`\`\`\n${String(d?.log_tail ?? '').slice(-6000)}\n\`\`\`\n\nDiagnose it, fix it on this branch, commit, and do not push.`,
  'playtest-analyst': (s, d) => `Turn this playtest report into issues. Build: ${d?.build ?? 'unknown'}.\n\n${String(d?.notes ?? '').slice(0, 20000)}`,
  'release-captain': (s) => `Draft the release notes and store text for ${subjectLine(s)}. Compare against the previous tag with \`git log\`.`,
};

export function buildPrompt(agent, { subject, hop, event, data }) {
  const task = TASK[agent];
  if (!task) throw new Error(`no prompt for agent ${agent}`);
  return [
    `Factory event: ${event}. You are step ${hop} of at most 5 before a human must act.`,
    task(subject, data),
    'Finish by returning the structured result the schema asks for. The factory applies it to GitHub; you have no GitHub write access.',
  ].join('\n\n');
}
