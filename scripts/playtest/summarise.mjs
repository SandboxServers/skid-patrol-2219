#!/usr/bin/env node
// Reads playtest run summaries (schema 2, written by FSkidPlaytestWriter) and prints a table, the attempt each
// mission was first won on, and the route the player took on the second attempt compared with the first.
//
//   node scripts/playtest/summarise.mjs <folder> [<folder>...]
//
// Each folder is one participant's Saved/Playtest folder. Only *.json files are read. A file with any schema other
// than 2 (or none) is rejected and the run stops with exit 1, so an old or newer summary never reaches the table.

import { readdirSync, readFileSync } from 'node:fs';
import { basename, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const SCHEMA = 2;
const OUTCOMES = ['won', 'lost', 'abandoned'];
const CAUSES = ['none', 'player_destroyed', 'gate_crossed', 'time_out', 'quit'];
const ROUTES = ['unknown', 'main', 'service'];
const SCHEMES = ['classic', 'modern'];
const KEYS = ['schema', 'mission', 'outcome', 'cause', 'route', 'retries', 'time_seconds', 'pre_skipped', 'post_skipped', 'scheme', 'scheme_switches'];
const MISSION_RE = /^E[1-3]M(0[1-9]|1[0-5])$/;

function fail(name, message) {
  throw new Error(`${name}: ${message}`);
}

function oneOf(name, key, value, allowed) {
  if (!allowed.includes(value)) fail(name, `${key} "${value}" is not one of ${allowed.join(', ')}`);
  return value;
}

/** Parses one run summary. Throws on any schema other than SCHEMA, a missing key, or an unknown spelling. */
export function parseSummary(text, name = 'run summary') {
  let obj;
  try {
    obj = JSON.parse(text);
  } catch (err) {
    fail(name, `not JSON (${err.message})`);
  }
  if (!obj || typeof obj !== 'object' || Array.isArray(obj)) fail(name, 'not a JSON object');
  if (!('schema' in obj)) fail(name, `no schema; need schema ${SCHEMA}`);
  if (obj.schema !== SCHEMA) fail(name, `schema ${JSON.stringify(obj.schema)} is not supported; need schema ${SCHEMA}`);
  for (const key of KEYS) if (!(key in obj)) fail(name, `missing key "${key}"`);
  if (typeof obj.mission !== 'string' || !MISSION_RE.test(obj.mission)) fail(name, `mission "${obj.mission}" is not E1M01..E3M15`);
  if (!Number.isInteger(obj.retries) || obj.retries < 0) fail(name, 'retries must be a whole number of 0 or more');
  if (!Number.isInteger(obj.scheme_switches) || obj.scheme_switches < 0) fail(name, 'scheme_switches must be a whole number of 0 or more');
  if (typeof obj.time_seconds !== 'number' || !Number.isFinite(obj.time_seconds) || obj.time_seconds < 0) fail(name, 'time_seconds must be a number of 0 or more');
  if (typeof obj.pre_skipped !== 'boolean' || typeof obj.post_skipped !== 'boolean') fail(name, 'pre_skipped and post_skipped must be true or false');
  return {
    mission: obj.mission,
    outcome: oneOf(name, 'outcome', obj.outcome, OUTCOMES),
    cause: oneOf(name, 'cause', obj.cause, CAUSES),
    route: oneOf(name, 'route', obj.route, ROUTES),
    retries: obj.retries,
    timeSeconds: obj.time_seconds,
    preSkipped: obj.pre_skipped,
    postSkipped: obj.post_skipped,
    scheme: oneOf(name, 'scheme', obj.scheme, SCHEMES),
    schemeSwitches: obj.scheme_switches,
  };
}

/** Reads every *.json in one participant's folder. The participant is the folder's name. */
export function loadFolder(folder) {
  const participant = basename(resolve(folder));
  const files = readdirSync(folder).filter((f) => f.endsWith('.json')).sort();
  return files.map((file) => {
    const name = `${participant}/${file}`;
    return { participant, file, ...parseSummary(readFileSync(join(folder, file), 'utf8'), name) };
  });
}

/**
 * Rows in participant, mission, attempt order (attempt = retries + 1), and one line per participant and mission with
 * the first win and the second-attempt route.
 */
export function summarise(records) {
  const rows = records
    .map((r) => ({ ...r, attempt: r.retries + 1 }))
    .sort((a, b) => a.participant.localeCompare(b.participant) || a.mission.localeCompare(b.mission) || a.attempt - b.attempt || a.file.localeCompare(b.file));

  const groups = new Map();
  for (const row of rows) {
    const key = `${row.participant}\u0000${row.mission}`;
    if (!groups.has(key)) groups.set(key, { participant: row.participant, mission: row.mission, attempts: [] });
    groups.get(key).attempts.push(row);
  }

  const missions = [...groups.values()].map((g) => {
    const won = g.attempts.find((a) => a.outcome === 'won');
    const first = g.attempts.find((a) => a.attempt === 1);
    const second = g.attempts.find((a) => a.attempt === 2);
    let route;
    if (!second) route = { result: 'no second attempt' };
    else if (!first) route = { result: 'no first attempt' };
    else if (first.route === 'unknown' || second.route === 'unknown') route = { result: 'unknown' };
    else route = { result: first.route === second.route ? 'same' : 'changed', from: first.route, to: second.route };
    return {
      participant: g.participant,
      mission: g.mission,
      attempts: g.attempts.length,
      firstWinAttempt: won ? won.attempt : null,
      secondAttemptRoute: route,
    };
  });
  return { rows, missions };
}

const COLUMNS = ['Participant', 'Mission', 'Attempt', 'Outcome', 'Cause', 'Route', 'Scheme', 'Time (s)', 'Pre skip', 'Post skip'];

/** The attempts as a fixed-width text table. */
export function formatTable(rows) {
  const cells = rows.map((r) => [
    r.participant,
    r.mission,
    String(r.attempt),
    r.outcome,
    r.cause,
    r.route,
    r.scheme,
    r.timeSeconds.toFixed(2),
    r.preSkipped ? 'yes' : 'no',
    r.postSkipped ? 'yes' : 'no',
  ]);
  const widths = COLUMNS.map((c, i) => Math.max(c.length, ...cells.map((row) => row[i].length)));
  const line = (row) => row.map((v, i) => v.padEnd(widths[i])).join('  ').trimEnd();
  return [line(COLUMNS), line(widths.map((w) => '-'.repeat(w))), ...cells.map(line)].join('\n');
}

/** One line per participant and mission: the first win, then the second-attempt route. */
export function formatMissions(missions) {
  return missions.map((m) => {
    const win = m.firstWinAttempt === null ? `no win in ${m.attempts} attempt${m.attempts === 1 ? '' : 's'}` : `first win on attempt ${m.firstWinAttempt}`;
    const r = m.secondAttemptRoute;
    let route;
    if (r.result === 'changed') route = `second attempt route changed (${r.from} -> ${r.to})`;
    else if (r.result === 'same') route = `second attempt route same (${r.from})`;
    else route = `second attempt: ${r.result}`;
    return `${m.participant} ${m.mission}: ${win}; ${route}`;
  });
}

/** The whole report for a list of participant folders. Throws if any summary is rejected. */
export function renderReport(folders) {
  const records = folders.flatMap((f) => loadFolder(f));
  const { rows, missions } = summarise(records);
  if (rows.length === 0) return 'No run summaries found.';
  return [formatTable(rows), '', ...formatMissions(missions)].join('\n');
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const folders = process.argv.slice(2);
  if (folders.length === 0) {
    console.error('usage: node scripts/playtest/summarise.mjs <folder> [<folder>...]');
    process.exit(2);
  }
  try {
    console.log(renderReport(folders));
  } catch (err) {
    console.error(`summarise: ${err.message}`);
    process.exit(1);
  }
}
