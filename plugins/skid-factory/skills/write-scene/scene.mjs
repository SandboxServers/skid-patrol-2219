#!/usr/bin/env node
// The story pipeline. The only sanctioned writer of Content/Data/Story/**.
// Story tables are CSV in Unreal's DataTable import format (first column "Name" = row name).
//
//   node scene.mjs validate                         check every table
//   node scene.mjs show  --scene E1M01_pre          print a scene
//   node scene.mjs write --scene E1M01_pre --file rows.json   replace a scene's lines (or --stdin)
//   node scene.mjs upsert --table Characters --file row.json  add/replace one row (Characters|Factions|Missions)
//
// rows.json for write: [{ "speaker": "Rhea", "line": "...", "mood": "cold", "mature": false }, ...]

import { readFileSync, writeFileSync, existsSync, mkdirSync } from 'node:fs';
import { join, resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '../../../..');
export const STORY = join(ROOT, 'Content', 'Data', 'Story');
const DENYLIST = join(ROOT, 'docs', 'originality', 'denylist.json');

export const TABLES = {
  Factions: ['Name', 'DisplayName', 'Color', 'Description'],
  Characters: ['Name', 'DisplayName', 'Faction', 'Role', 'Portrait', 'Bio'],
  Missions: ['Name', 'Episode', 'Index', 'Type', 'Title', 'District', 'Objective', 'Twist', 'PreScene', 'PostScene'],
  Dialogue: ['Name', 'Scene', 'Seq', 'Speaker', 'Line', 'Mood', 'Mature'],
};
export const MISSION_TYPES = ['Intercept', 'ConvoyEscort', 'Defend', 'Pursuit', 'HeavySortie', 'Recon', 'Strike', 'AceDuel', 'Boss'];
export const MAX_LINE = 280;
const SCENE_RE = /^E[1-3]M\d{2}_(pre|post)$|^HUB_[A-Za-z0-9_]+$/;

// ---------- CSV (RFC 4180) ----------
export function parseCsv(text) {
  const rows = [];
  let row = [], field = '', q = false;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (q) {
      if (c === '"' && text[i + 1] === '"') { field += '"'; i++; }
      else if (c === '"') q = false;
      else field += c;
    } else if (c === '"') q = true;
    else if (c === ',') { row.push(field); field = ''; }
    else if (c === '\n' || c === '\r') {
      if (c === '\r' && text[i + 1] === '\n') i++;
      row.push(field); rows.push(row); row = []; field = '';
    } else field += c;
  }
  if (field !== '' || row.length) { row.push(field); rows.push(row); }
  return rows.filter((r) => !(r.length === 1 && r[0] === ''));
}
const cell = (v) => `"${String(v ?? '').replace(/"/g, '""')}"`;
export const toCsv = (header, records) => [header.map(cell).join(','), ...records.map((r) => header.map((h) => cell(r[h])).join(','))].join('\r\n') + '\r\n';

export function readTable(name, dir = STORY) {
  const p = join(dir, `${name}.csv`);
  if (!existsSync(p)) return { header: TABLES[name], records: [] };
  const [header, ...rows] = parseCsv(readFileSync(p, 'utf8').replace(/^﻿/, ''));
  return { header, records: rows.map((r) => Object.fromEntries(header.map((h, i) => [h, r[i] ?? '']))) };
}
function writeTable(name, records, dir = STORY) {
  mkdirSync(dir, { recursive: true });
  writeFileSync(join(dir, `${name}.csv`), toCsv(TABLES[name], records));
}

// ---------- originality denylist ----------
export function loadDenylist(path = DENYLIST) {
  try { return JSON.parse(readFileSync(path, 'utf8')).terms ?? []; } catch { return []; }
}
export function deniedTerms(text, terms) {
  const t = String(text).toLowerCase();
  return terms.filter((term) => new RegExp(`\\b${term.toLowerCase().replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}\\b`).test(t));
}

// ---------- validation ----------
export function validateAll(tables, terms) {
  const errs = [];
  for (const [name, header] of Object.entries(TABLES)) {
    const t = tables[name];
    if (t.header.join(',') !== header.join(',')) errs.push(`${name}: header must be ${header.join(',')}`);
    const seen = new Set();
    for (const r of t.records) {
      if (!r.Name) errs.push(`${name}: row with empty Name`);
      if (seen.has(r.Name)) errs.push(`${name}: duplicate row ${r.Name}`);
      seen.add(r.Name);
      for (const [k, v] of Object.entries(r)) {
        const hit = deniedTerms(v, terms);
        if (hit.length) errs.push(`${name}.${r.Name}.${k}: uses off-limits TD2192 expression: ${hit.join(', ')}`);
      }
    }
  }
  const chars = new Set(tables.Characters.records.map((r) => r.Name));
  const factions = new Set(tables.Factions.records.map((r) => r.Name));
  for (const c of tables.Characters.records) if (c.Faction && !factions.has(c.Faction)) errs.push(`Characters.${c.Name}: unknown faction ${c.Faction}`);
  for (const d of tables.Dialogue.records) {
    if (!chars.has(d.Speaker)) errs.push(`Dialogue.${d.Name}: unknown speaker ${d.Speaker}`);
    if (!SCENE_RE.test(d.Scene)) errs.push(`Dialogue.${d.Name}: bad scene id ${d.Scene}`);
    if (d.Line.length > MAX_LINE) errs.push(`Dialogue.${d.Name}: line longer than ${MAX_LINE} characters`);
    if (!d.Line.trim()) errs.push(`Dialogue.${d.Name}: empty line`);
    if (!['True', 'False'].includes(d.Mature)) errs.push(`Dialogue.${d.Name}: Mature must be True or False`);
  }
  const scenes = new Set(tables.Dialogue.records.map((d) => d.Scene));
  for (const m of tables.Missions.records) {
    if (!MISSION_TYPES.includes(m.Type)) errs.push(`Missions.${m.Name}: Type must be one of ${MISSION_TYPES.join(', ')}`);
    if (!m.Twist.trim()) errs.push(`Missions.${m.Name}: every mission needs a distinct objective or twist`);
    for (const s of [m.PreScene, m.PostScene]) if (s && !scenes.has(s)) errs.push(`Missions.${m.Name}: scene ${s} has no dialogue yet`);
  }
  return errs;
}

/** Build Dialogue records for one scene from simple rows. */
export function sceneRecords(scene, rows) {
  if (!SCENE_RE.test(scene)) throw new Error(`scene id ${scene} must look like E1M01_pre, E1M01_post or HUB_<Name>`);
  if (!Array.isArray(rows) || !rows.length) throw new Error('rows must be a non-empty array');
  return rows.map((r, i) => ({
    Name: `${scene}_${String(i + 1).padStart(3, '0')}`,
    Scene: scene,
    Seq: String(i + 1),
    Speaker: r.speaker,
    Line: String(r.line ?? '').trim(),
    Mood: r.mood ?? '',
    Mature: r.mature ? 'True' : 'False',
  }));
}

export function loadAll(dir = STORY) {
  return Object.fromEntries(Object.keys(TABLES).map((n) => [n, readTable(n, dir)]));
}

// ---------- CLI ----------
function argv() {
  const a = { _: [] };
  const v = process.argv.slice(2);
  for (let i = 0; i < v.length; i++) v[i].startsWith('--') ? (a[v[i].slice(2)] = v[i + 1]?.startsWith('--') || v[i + 1] === undefined ? true : v[++i]) : a._.push(v[i]);
  return a;
}
const input = (a) => JSON.parse(a.stdin ? readFileSync(0, 'utf8') : readFileSync(a.file, 'utf8'));

function main() {
  const a = argv();
  const terms = loadDenylist();
  const tables = loadAll();
  const fail = (errs) => { console.error(errs.join('\n')); process.exit(1); };

  switch (a._[0]) {
    case 'validate': {
      const errs = validateAll(tables, terms);
      if (errs.length) fail(errs);
      const d = tables.Dialogue.records;
      console.log(`Story OK: ${tables.Characters.records.length} characters, ${tables.Missions.records.length} missions, ${new Set(d.map((r) => r.Scene)).size} scenes, ${d.length} lines, ${d.reduce((n, r) => n + r.Line.split(/\s+/).length, 0)} words.`);
      break;
    }
    case 'show': {
      for (const r of tables.Dialogue.records.filter((r) => r.Scene === a.scene)) console.log(`${r.Speaker}${r.Mood ? ` (${r.Mood})` : ''}: ${r.Line}`);
      break;
    }
    case 'write': {
      const fresh = sceneRecords(a.scene, input(a));
      const next = { ...tables, Dialogue: { ...tables.Dialogue, records: [...tables.Dialogue.records.filter((r) => r.Scene !== a.scene), ...fresh] } };
      const errs = validateAll(next, terms).filter((e) => !e.startsWith('Missions.'));
      if (errs.length) fail(errs);
      writeTable('Dialogue', next.Dialogue.records.sort((x, y) => x.Name.localeCompare(y.Name)));
      console.log(`Wrote ${fresh.length} lines to scene ${a.scene}.`);
      break;
    }
    case 'upsert': {
      const name = a.table;
      if (!['Characters', 'Factions', 'Missions'].includes(name)) fail([`--table must be Characters, Factions or Missions`]);
      const row = input(a);
      const rec = Object.fromEntries(TABLES[name].map((h) => [h, String(row[h] ?? '')]));
      const next = { ...tables, [name]: { ...tables[name], records: [...tables[name].records.filter((r) => r.Name !== rec.Name), rec] } };
      const errs = validateAll(next, terms).filter((e) => e.startsWith(`${name}.${rec.Name}`) || e.startsWith(`${name}:`));
      if (errs.length) fail(errs);
      writeTable(name, next[name].records.sort((x, y) => x.Name.localeCompare(y.Name)));
      console.log(`Upserted ${name}.${rec.Name}.`);
      break;
    }
    default:
      console.error('usage: scene.mjs <validate|show|write|upsert> ...');
      process.exit(64);
  }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
