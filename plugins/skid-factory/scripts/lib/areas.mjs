// Map changed files to the test suites that cover them.

const HARNESS_RE = /^(factory|plugins|scripts|tests|\.github|\.claude|\.claude-plugin)\//;

/** Unreal C++ module for a repo-relative path under Source/, or null. */
export function moduleOf(rel) {
  const m = /^Source\/([^/]+)\//.exec(rel ?? '');
  return m ? m[1] : null;
}

/**
 * Automation test prefix for a module: tests are SkidPatrol.<Short>.<Feature>.<Case>,
 * where Short drops the "SkidPatrol" prefix (SkidPatrolCore -> Core) and the game shell is "Game".
 */
export function testPrefixFor(mod) {
  const short = String(mod).replace(/^SkidPatrol/, '') || 'Game';
  return `SkidPatrol.${short}`;
}

/** Which suites must pass for this set of changed files. */
export function areasFor(files) {
  const modules = new Set();
  let harness = false;
  let story = false;
  for (const f of files) {
    const mod = moduleOf(f);
    if (mod) modules.add(mod);
    if (HARNESS_RE.test(f) || f === 'package.json') harness = true;
    if (f.startsWith('Content/Data/Story/')) story = true;
  }
  return { harness, story, modules: [...modules].sort() };
}

/** Agents whose stop must wait for green tests (they edit code or content). */
export const EDITING_AGENTS = ['cpp-implementer', 'content-builder', 'story-writer', 'test-engineer', 'build-doctor', 'review-fixer', 'general-purpose'];

export function isEditingAgent(agentType) {
  if (!agentType) return true; // main thread / TaskCompleted: always check
  const bare = String(agentType).split(':').pop();
  return EDITING_AGENTS.includes(bare);
}
