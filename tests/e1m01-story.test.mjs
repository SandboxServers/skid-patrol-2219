import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const read = (p) => readFileSync(new URL(`../${p}`, import.meta.url), 'utf8');

function parseCsv(text) {
  const rows = [];
  let row = [], f = '', q = false;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (q) {
      if (c === '"' && text[i + 1] === '"') { f += '"'; i++; }
      else if (c === '"') q = false;
      else f += c;
    } else if (c === '"') q = true;
    else if (c === ',') { row.push(f); f = ''; }
    else if (c === '\n' || c === '\r') {
      if (c === '\r' && text[i + 1] === '\n') i++;
      row.push(f); f = '';
      if (row.some((x) => x !== '')) rows.push(row);
      row = [];
    } else f += c;
  }
  if (f || row.length) { row.push(f); rows.push(row); }
  const [h, ...b] = rows;
  return b.map((r) => Object.fromEntries(h.map((k, i) => [k, r[i]])));
}

const dialogue = parseCsv(read('Content/Data/Story/Dialogue.csv'));
const missions = parseCsv(read('Content/Data/Story/Missions.csv'));
const scene = (id) => dialogue.filter((l) => l.Scene === id).sort((a, b) => a.Seq - b.Seq);
const words = (ls) => ls.reduce((n, l) => n + l.Line.trim().split(/\s+/).length, 0);
const isMature = (l) => l.Mature.toLowerCase() === 'true';
const CAST = new Set(['Rhea', 'Pick', 'Dispatch']);

test('E1M01 row: exactly one, with the specified values', () => {
  const rows = missions.filter((m) => m.Name === 'E1M01');
  assert.equal(rows.length, 1);
  const m = rows[0];
  assert.equal(m.Episode, '1');
  assert.equal(m.Index, '1');
  assert.equal(m.Type, 'Intercept');
  assert.equal(m.Title, 'Right of Way');
  assert.equal(m.District, 'Harborline');
  assert.ok(m.Objective.trim());
  assert.match(m.Twist, /sign/i);
  assert.match(m.Twist, /pulse/i);
  assert.equal(m.PreScene, 'E1M01_pre');
  assert.equal(m.PostScene, 'E1M01_post');
  assert.ok(scene(m.PreScene).length > 0 && scene(m.PostScene).length > 0);
});

test('E1M01_pre: 6-8 lines, <=60 words, short lines, cast only, sequential', () => {
  const pre = scene('E1M01_pre');
  assert.ok(pre.length >= 6 && pre.length <= 8, `lines: ${pre.length}`);
  assert.ok(words(pre) <= 60, `words: ${words(pre)}`);
  pre.forEach((l, i) => {
    assert.equal(Number(l.Seq), i + 1);
    assert.ok(l.Line.length <= 120, l.Name);
    assert.ok(CAST.has(l.Speaker), l.Speaker);
  });
});

test('E1M01_pre: clue beats are non-mature and teach the route rule alone', () => {
  const pre = scene('E1M01_pre');
  const nonMature = pre.filter((l) => !isMature(l));
  const text = (re, who) => nonMature.some((l) => re.test(l.Line) && (!who || l.Speaker === who));
  assert.ok(text(/floodgate/i, 'Dispatch'), 'intercept beat');
  assert.ok(text(/sign/i, 'Pick') && text(/don't trust|do not trust/i, 'Pick'), 'tampered signs beat');
  assert.ok(text(/pulse/i, 'Pick') && text(/fake/i, 'Pick'), 'pulse beat');
  assert.ok(text(/follows? the pulse/i, 'Pick'), 'route follows pulse');
  assert.ok(nonMature.length >= 1);
});

test('E1M01_post: cast only, a non-mature line, Pick asks and Rhea deflects, no implant exposition', () => {
  const post = scene('E1M01_post');
  assert.ok(post.length >= 6 && post.length <= 8, `lines: ${post.length}`);
  assert.ok(post.every((l) => CAST.has(l.Speaker)));
  assert.ok(post.some((l) => !isMature(l)));
  const ask = post.findIndex((l) => l.Speaker === 'Pick' && /how'd you know|how did you know/i.test(l.Line));
  assert.ok(ask >= 0, 'Pick asks');
  assert.ok(post.slice(ask + 1).some((l) => l.Speaker === 'Rhea'), 'Rhea answers after the question');
  const all = post.map((l) => l.Line).join(' ');
  assert.doesNotMatch(all, /implant|choir|odegard|cantor/i);
});

test('E1M01 content avoids TD2192 denylist terms', () => {
  const deny = JSON.parse(read('docs/originality/denylist.json'));
  const terms = deny.terms
    .map((t) => (typeof t === 'string' ? t : t.term ?? t.pattern))
    .filter((t) => typeof t === 'string' && t.length > 2);
  const corpus = [
    ...scene('E1M01_pre'), ...scene('E1M01_post'),
  ].map((l) => l.Line).join('\n') + read('docs/missions/E1M01.md');
  for (const t of terms) assert.ok(!corpus.toLowerCase().includes(t.toLowerCase()), `denylisted: ${t}`);
});
