// Minimal PNG codec for the capture checks: decode 8-bit RGB and RGBA (non-interlaced, all five row filters)
// and read a header's size; encode the same, for synthetic test fixtures. No npm dependencies: node:zlib only.
// Pure: bytes in, pixels out. Anything else (palette, grey, 16-bit, interlace) is refused with a reason.

import { inflateSync, deflateSync } from 'node:zlib';

const SIG = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
const CHANNELS = { 2: 3, 6: 4 };

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

const crc32 = (buf) => {
  let c = 0xffffffff;
  for (const b of buf) c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
};

const paeth = (a, b, c) => {
  const p = a + b - c;
  const pa = Math.abs(p - a);
  const pb = Math.abs(p - b);
  const pc = Math.abs(p - c);
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
};

/** True when the bytes start with the PNG signature. */
export const isPng = (buf) => Buffer.isBuffer(buf) && buf.length >= 8 && buf.subarray(0, 8).equals(SIG);

/**
 * Width and height from the IHDR chunk alone (no inflate). Returns null when the bytes are not a PNG
 * with a readable header.
 */
export function pngSize(buf) {
  if (!isPng(buf) || buf.length < 24 || buf.toString('latin1', 12, 16) !== 'IHDR') return null;
  return { width: buf.readUInt32BE(16), height: buf.readUInt32BE(20) };
}

/**
 * Decode a PNG into 8-bit RGBA. Throws a readable Error for anything it does not support or a corrupt stream.
 * @returns {{ width: number, height: number, rgba: Buffer }}
 */
export function decodePng(buf) {
  if (!isPng(buf)) throw new Error('not a PNG (bad signature)');
  let p = 8;
  let ihdr = null;
  const idat = [];
  while (p + 8 <= buf.length) {
    const len = buf.readUInt32BE(p);
    const type = buf.toString('latin1', p + 4, p + 8);
    const data = buf.subarray(p + 8, p + 8 + len);
    if (data.length !== len) throw new Error(`PNG ${type} chunk is truncated`);
    if (type === 'IHDR') {
      ihdr = { width: data.readUInt32BE(0), height: data.readUInt32BE(4), depth: data[8], colour: data[9], interlace: data[12] };
    } else if (type === 'IDAT') idat.push(data);
    else if (type === 'IEND') break;
    p += 12 + len;
  }
  if (!ihdr) throw new Error('PNG has no IHDR chunk');
  const { width, height, depth, colour, interlace } = ihdr;
  if (depth !== 8 || !CHANNELS[colour]) throw new Error(`unsupported PNG (bit depth ${depth}, colour type ${colour}); need 8-bit RGB or RGBA`);
  if (interlace !== 0) throw new Error('unsupported PNG (interlaced)');
  if (!width || !height) throw new Error('PNG has an empty size');

  const ch = CHANNELS[colour];
  const stride = width * ch;
  const raw = inflateSync(Buffer.concat(idat));
  if (raw.length !== height * (stride + 1)) throw new Error(`PNG data is ${raw.length} bytes; expected ${height * (stride + 1)}`);

  const rows = Buffer.alloc(height * stride);
  for (let y = 0; y < height; y++) {
    const f = raw[y * (stride + 1)];
    const src = y * (stride + 1) + 1;
    const dst = y * stride;
    const up = dst - stride;
    for (let x = 0; x < stride; x++) {
      const left = x >= ch ? rows[dst + x - ch] : 0;
      const above = y > 0 ? rows[up + x] : 0;
      const upLeft = y > 0 && x >= ch ? rows[up + x - ch] : 0;
      let pred;
      if (f === 0) pred = 0;
      else if (f === 1) pred = left;
      else if (f === 2) pred = above;
      else if (f === 3) pred = (left + above) >> 1;
      else if (f === 4) pred = paeth(left, above, upLeft);
      else throw new Error(`PNG row ${y} has unknown filter ${f}`);
      rows[dst + x] = (raw[src + x] + pred) & 0xff;
    }
  }

  const rgba = Buffer.alloc(width * height * 4);
  for (let i = 0, o = 0; i < width * height; i++) {
    rgba[o++] = rows[i * ch];
    rgba[o++] = rows[i * ch + 1];
    rgba[o++] = rows[i * ch + 2];
    rgba[o++] = ch === 4 ? rows[i * ch + 3] : 255;
  }
  return { width, height, rgba };
}

/** The forward filter for one row (the inverse of decodePng's unfilter). */
function filterRow(f, cur, prev, ch) {
  const out = Buffer.alloc(cur.length);
  for (let x = 0; x < cur.length; x++) {
    const left = x >= ch ? cur[x - ch] : 0;
    const above = prev ? prev[x] : 0;
    const upLeft = prev && x >= ch ? prev[x - ch] : 0;
    let pred;
    if (f === 0) pred = 0;
    else if (f === 1) pred = left;
    else if (f === 2) pred = above;
    else if (f === 3) pred = (left + above) >> 1;
    else pred = paeth(left, above, upLeft);
    out[x] = (cur[x] - pred) & 0xff;
  }
  return out;
}

/**
 * Encode 8-bit RGBA pixels as a PNG. `colour` is 6 (RGBA) or 2 (RGB, alpha dropped). `filterFor(y)` picks the
 * filter type (0-4) of each row; the default cycles through all five, so one image covers every filter.
 */
export function encodePng(width, height, rgba, { colour = 6, filterFor = (y) => y % 5 } = {}) {
  const ch = CHANNELS[colour];
  if (!ch) throw new Error('encodePng: colour type must be 2 or 6');
  if (rgba.length !== width * height * 4) throw new Error('encodePng: pixel buffer does not match the size');
  const stride = width * ch;
  const pix = Buffer.alloc(stride * height);
  for (let i = 0; i < width * height; i++) for (let c = 0; c < ch; c++) pix[i * ch + c] = rgba[i * 4 + c];
  const filtered = [];
  for (let y = 0; y < height; y++) {
    const f = filterFor(y);
    const body = filterRow(f, pix.subarray(y * stride, (y + 1) * stride), y > 0 ? pix.subarray((y - 1) * stride, y * stride) : null, ch);
    filtered.push(Buffer.from([f]), body);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8;
  ihdr[9] = colour;
  const chunk = (type, data) => {
    const head = Buffer.alloc(8);
    head.writeUInt32BE(data.length, 0);
    head.write(type, 4, 'latin1');
    const crc = Buffer.alloc(4);
    crc.writeUInt32BE(crc32(Buffer.concat([Buffer.from(type, 'latin1'), data])), 0);
    return Buffer.concat([head, data, crc]);
  };
  return Buffer.concat([SIG, chunk('IHDR', ihdr), chunk('IDAT', deflateSync(Buffer.concat(filtered))), chunk('IEND', Buffer.alloc(0))]);
}
