#!/usr/bin/env node
/* What the cartridge is really drawing: a screenshot, decoded back into tiles and text.

   `frame({op:'verify'})` counts pixels: four colours, thousands of them off the dominant one, and
   it is true for a screen whose letters are missing. The staged map in the emulator's WRAM window
   reads back perfectly. The tiles in VRAM read back correctly. The only thing that shows a screen
   with holes in it is the picture, read as pictures: match every 8x8 cell of the frame against
   assets/art.h and the screen spells itself out.

   This is the check that would have caught the port's worst defect. The map upload ran outside the
   PPU's blanking window, so the PPU discarded the bytes it was not listening to, and the title
   screen drew "S OU DR L" - in a build that compiled clean, verified true, and whose WRAM mirror
   was right.

   Usage:

     node gb/tools/screen_text.mjs build/shot.png                 the grid, 18 rows of 20 characters
     node gb/tools/screen_text.mjs --expect SCOUNDREL shot.png    exit 2 if the screen does not say it
     node gb/tools/screen_text.mjs --json shot.png                 rows, and the cells no tile matched

   The decoder is the picture only: sprites composited over the background win the cell they cover,
   so a cell under the cursor reports the cursor's tile. Cells no art tile matches are listed, and
   they are the interesting ones: a cell the PPU is not drawing the way the art says.
*/
import { inflateSync } from 'node:zlib';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';

const gb = resolve(import.meta.dirname, '..');

/** The tile set as the cartridge holds it: 256 tiles, 16 bytes each, row N being bytes 2N (the low
 *  colour bit) and 2N+1 (the high), MSB first. The generator numbers every tile in a comment above
 *  it - the index, on its own - which is what makes this parse unambiguous. */
function readArt() {
  const text = readFileSync(resolve(gb, 'assets/art.h'), 'utf8');
  const tiles = new Map();
  for (const m of text.matchAll(/\/\*\s*(\d+)\s*\*\/\s*([0-9,\s]+?),\s*$/gm)) {
    const n = Number(m[1]);
    const bytes = (m[2].match(/\d+/g) || []).map(Number);
    if (bytes.length !== 16) {
      throw new Error(`art.h tile ${n} has ${bytes.length} bytes, not 16`);
    }
    const grid = [];
    for (let r = 0; r < 8; r++) {
      const row = [];
      for (let c = 0; c < 8; c++) {
        const bit = 1 << (7 - c);
        row.push((bytes[2 * r] & bit ? 1 : 0) | (bytes[2 * r + 1] & bit ? 2 : 0));
      }
      grid.push(row);
    }
    tiles.set(n, grid);
  }
  if (tiles.size !== 256) {
    throw new Error(`art.h parsed ${tiles.size} tiles, expected 256`);
  }
  return tiles;
}

/** A PNG's pixels: IHDR + the inflated IDAT, with the scanline filters undone. Non-interlaced,
 *  8-bit, grey / RGB / RGB-alpha / palette - which is what the emulator writes. */
function readPng(path) {
  const buf = readFileSync(path);
  if (buf.readUInt32BE(0) !== 0x89504e47) {
    throw new Error(`${path} is not a PNG`);
  }
  let off = 8;
  let ihdr = null;
  const idat = [];
  while (off < buf.length) {
    const len = buf.readUInt32BE(off);
    const type = buf.toString('ascii', off + 4, off + 8);
    const body = buf.subarray(off + 8, off + 8 + len);
    if (type === 'IHDR') {
      ihdr = {
        width: body.readUInt32BE(0),
        height: body.readUInt32BE(4),
        depth: body[8],
        color: body[9],
        interlace: body[12],
      };
    } else if (type === 'IDAT') {
      idat.push(body);
    } else if (type === 'IEND') {
      break;
    }
    off += 12 + len;
  }
  if (!ihdr) throw new Error(`${path} has no IHDR`);
  if (ihdr.interlace !== 0) throw new Error('interlaced PNGs are not handled');
  if (ihdr.depth !== 8) throw new Error(`bit depth ${ihdr.depth} is not handled`);
  const channels = { 0: 1, 2: 3, 3: 1, 4: 2, 6: 4 }[ihdr.color];
  if (!channels) throw new Error(`colour type ${ihdr.color} is not handled`);
  const stride = ihdr.width * channels;
  const raw = inflateSync(Buffer.concat(idat));
  const px = Buffer.alloc(ihdr.height * stride);
  for (let y = 0; y < ihdr.height; y++) {
    const filter = raw[y * (stride + 1)];
    const line = raw.subarray(y * (stride + 1) + 1, y * (stride + 1) + 1 + stride);
    const cur = px.subarray(y * stride, (y + 1) * stride);
    const prev = y ? px.subarray((y - 1) * stride, y * stride) : Buffer.alloc(stride);
    for (let x = 0; x < stride; x++) {
      const a = x >= channels ? cur[x - channels] : 0;
      const b = prev[x];
      const c = x >= channels ? prev[x - channels] : 0;
      let v = line[x];
      if (filter === 1) v += a;
      else if (filter === 2) v += b;
      else if (filter === 3) v += (a + b) >> 1;
      else if (filter === 4) {
        const p = a + b - c;
        const pa = Math.abs(p - a);
        const pb = Math.abs(p - b);
        const pc = Math.abs(p - c);
        v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      } else if (filter !== 0) {
        throw new Error(`filter ${filter} on row ${y}`);
      }
      cur[x] = v & 0xff;
    }
  }
  /* Grey levels of a DMG frame are the four shades; a colour PNG's greys are the same four, and
     ordering them by luminance gives the Game Boy colour index without assuming exact values. */
  const levels = new Map();
  const grey = (p) =>
    ihdr.color === 2 ? (px[p * 3] + px[p * 3 + 1] + px[p * 3 + 2]) / 3 : px[p * channels];
  return { ...ihdr, channels, px, grey, levels };
}

const args = process.argv.slice(2);
const json = args.includes('--json');
const expectAt = args.indexOf('--expect');
const expect = expectAt >= 0 ? args[expectAt + 1] : null;
const path = args.find((a, i) => !a.startsWith('--') && !(expectAt >= 0 && i === expectAt + 1));
if (!path) {
  console.error('usage: screen_text.mjs [--json] [--expect TEXT] shot.png');
  process.exit(2);
}

const art = readArt();
const img = readPng(path);
/* The DMG's four shades, lightest first: index 0 is the Game Boy's colour 0. */
const shades = [
  ...new Set(Array.from({ length: img.width * img.height }, (_, p) => Math.round(img.grey(p)))),
].sort((a, b) => b - a);
if (shades.length > 4) {
  throw new Error(`${path} has ${shades.length} luminance levels; a DMG frame has 4`);
}
const levelOf = new Map(shades.map((s, i) => [s, i]));
const inked = [...art.entries()].filter(([, g]) => g.some((row) => row.some((v) => v !== 0)));

const label = (t) =>
  t >= 96 && t <= 191
    ? String.fromCharCode(t - 96 + 32)
    : ({ 0: '.', 1: '#', 18: '-' }[t] ?? `<${t}>`);

const rows = [];
const unmatched = [];
for (let cy = 0; cy < 18; cy++) {
  let line = '';
  for (let cx = 0; cx < 20; cx++) {
    const cell = [];
    for (let r = 0; r < 8; r++) {
      const row = [];
      for (let c = 0; c < 8; c++) {
        const p = (cy * 8 + r) * img.width + (cx * 8 + c);
        row.push(levelOf.get(Math.round(img.grey(p))) ?? 0);
      }
      cell.push(row);
    }
    const blank = cell.every((row) => row.every((v) => v === 0));
    let exact = inked.filter(([, g]) => JSON.stringify(g) === JSON.stringify(cell)).map(([n]) => n);
    if (blank) {
      const blankTiles = inked.length
        ? [...art.entries()]
            .filter(([, g]) => g.every((row) => row.every((v) => v === 0)))
            .map(([n]) => n)
        : [];
      exact = blankTiles.length ? [Math.min(...blankTiles)] : [];
    }
    if (exact.length) {
      line += label(Math.min(...exact));
    } else {
      let best = null;
      let score = -1;
      for (const [n, g] of inked) {
        let s = 0;
        for (let r = 0; r < 8; r++) for (let c = 0; c < 8; c++) if (g[r][c] === cell[r][c]) s++;
        if (s > score) {
          score = s;
          best = n;
        }
      }
      unmatched.push({ x: cx, y: cy, closest: best, agree: score });
      line += '?';
    }
  }
  rows.push(line);
}

const flat = rows.join('\n');
if (expect) {
  /* The blank tile prints as '.' and an unmatched cell as '?'; both are "nothing here", so the
     search reads the grid the way a player does. */
  const squashed = rows.map((r) => r.replace(/[?.]/g, ' ').trim());
  const found = squashed.some((r) => r.includes(expect));
  if (!found) {
    console.error(`the screen does not say ${JSON.stringify(expect)}:\n${flat}`);
    process.exit(2);
  }
  console.log(`ok: ${path} says ${JSON.stringify(expect)}`);
} else if (json) {
  console.log(
    JSON.stringify(
      { path, width: img.width, height: img.height, shades, rows, unmatched },
      null,
      2,
    ),
  );
} else {
  console.log(flat);
  if (unmatched.length) {
    console.log(
      'no tile matches: ' +
        unmatched.map((u) => `x${u.x}y${u.y} closest ${u.closest} (${u.agree}/64)`).join(', '),
    );
  }
}
