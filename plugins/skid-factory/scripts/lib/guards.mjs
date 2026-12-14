// Pure guard rules used by guard-edits.mjs (and its tests).

export const STORY_DIR = 'Content/Data/Story/';
export const SCENE_TOOL = 'plugins/skid-factory/skills/write-scene/scene.mjs';
const BINARY_RE = /\.(uasset|umap)$/i;

/** Why an Edit/Write to this repo-relative path is refused, or null. */
export function editVerdict(rel) {
  if (!rel) return null;
  if (BINARY_RE.test(rel)) return `${rel} is a binary Unreal asset. Change it in the editor (through Unreal MCP), not as a file.`;
  if (rel.startsWith(STORY_DIR)) return `${rel} is story data. Write scenes with /write-scene; its scene.mjs validates and writes the rows.`;
  return null;
}

// Shell fragments that can write files. Reads (cat, grep, git diff) stay allowed.
const WRITEISH = [
  />>?\s*[^\s&|]/, /\btee\b/, /\bsed\s+(?:-\w+\s+)*-i/, /\b(?:cp|mv|rm|truncate|dd|install|touch)\s/, /\bperl\s+-\w*i/,
  /\b(?:Set|Add|Clear)-Content\b/i, /\bOut-File\b/i, /\b(?:New|Copy|Move|Remove|Rename)-Item\b/i, /\[(?:System\.)?IO\.File\]::/i,
  /\bnode\s+(?:-e|--eval)\b/, /\bpython[\d.]*\s+-c\b/,
];

const splitSegments = (cmd) => cmd.split(/;|&&|\|\||\n/).map((s) => s.trim()).filter(Boolean);
const isGitSegment = (seg) => /^git\s/.test(seg);
const isSceneTool = (seg) => new RegExp(`^node\\s+(?:\\S*/)?${SCENE_TOOL.replace(/[./]/g, '\\$&')}\\b`).test(seg) && !/>/.test(seg);

/** Why a shell command is refused, or null. Checks each ;/&&/|| segment separately. */
export function commandVerdict(cmd) {
  if (!cmd) return null;
  for (const seg of splitSegments(cmd.replace(/\\/g, '/'))) {
    const story = seg.includes(STORY_DIR);
    const binary = /\.(?:uasset|umap)\b/i.test(seg);
    if (!story && !binary) continue;
    if (isGitSegment(seg)) continue; // version control of these files is fine
    if (story && !binary && isSceneTool(seg)) continue;
    if (!WRITEISH.some((re) => re.test(seg))) continue;
    return binary
      ? 'That command writes a binary Unreal asset. Change .uasset/.umap files in the editor, through Unreal MCP.'
      : `That command writes story data directly. Use /write-scene (node ${SCENE_TOOL}) instead.`;
  }
  return null;
}
