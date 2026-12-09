#!/usr/bin/env node
/* What the cartridge is really drawing: a screenshot, decoded back into tiles and text.

   `frame({op:'verify'})` counts pixels - ten colours, thousands of them off the dominant one - and
   it is true of a screen whose letters are missing, true of a screen whose numbers run off the edge,
   and it was **true of a build whose picture was one colour**. The staged map in the emulator's work
   -RAM window reads back perfectly. The tile bytes read back correct through the data port. The only
   thing that shows what the VDP is drawing is the picture, read as pictures: match every 8x8 cell of
   the frame against the tile set, through CRAM, and the screen spells itself out.

   This is the gate that found the port's tile-format and pattern-table-base defects, and the reason
   `tools/gg_tile_format.mjs` exists: a cell that matches no tile is the picture's answer to a
   question about bytes, and the answer is exact.

   The Game Gear's framebuffer is the visible window - 160x144, the core's own crop of the SMS's
   256x192 - so cell (0,0) is the picture's top-left, and the grid is 20 columns by 18 rows, the same
   text grid the SNES and Game Boy ports print.

   Usage:

     node gamegear/tools/gg_screen_text.mjs gamegear/build/title.png
     node gamegear/tools/gg_screen_text.mjs --expect SCOUNDREL shot.png   exit 2 if it does not say it
     node gamegear/tools/gg_screen_text.mjs --json shot.png               rows, and the cells that failed

   The decode is the picture only: a sprite composited over the background wins the cell it covers, so
   a cell under the cursor reports the cursor's tile - the way the Game Boy decoder does, and for the
   same reason. Cells no art tile matches are listed with the tile that agrees most, and they are the
   interesting ones. The map bytes stay the truth about the layout; this is the truth about the
   picture, and the two agreeing is the gate.

   The PNG reader, the CRAM table and the tile decoder are exported: gg_tile_format.mjs is a second
   consumer of all three.
*/
import { inflateSync } from 'node:zlib';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const gg = resolve(import.meta.dirname, '..');

/** The tile set's 32-byte tiles and CRAM's 64 bytes, as the cartridge holds them, parsed out of
 *  assets/art.c - the one definition. The generator numbers every tile in a comment above it, which
 *  is what makes the parse unambiguous. The bytes are **not** decoded here: which byte layout the VDP
 *  reads is a measured fact, and `decodeTiles` is where the layout lives. */
export function readArtBytes(path = resolve(gg, 'assets/art.c')) {
  const text = readFileSync(path, 'utf8');
  const raw = new Map();
  for (const m of text.matchAll(/\/\*\s*(\d+)\s*\*\/\s*([0-9,\s]+?),\s*$/gm)) {
    const n = Number(m[1]);
    const bytes = (m[2].match(/\d+/g) || []).map(Number);
    if (bytes.length !== 32) {
      throw new Error(`art.c tile ${n} has ${bytes.length} bytes, not 32`);
    }
    raw.set(n, bytes);
  }
  if (raw.size !== 256) {
    throw new Error(`art.c parsed ${raw.size} tiles, expected 256`);
  }
  const mark = text.indexOf('art_palette[64] = {') + 'art_palette[64] = {'.length;
  const pal = (text.slice(mark, text.indexOf('};', mark)).match(/\b\d{1,3}\b/g) || []).map(Number);
  if (pal.length !== 64) {
    throw new Error(`art.c parsed ${pal.length} palette bytes, expected 64`);
  }
  return { raw, pal };
}

/** The byte layouts a Game Gear tile has been claimed to be, as functions of (bytes, row, column) ->
 *  colour index. They are here so the probe can try them all against a real picture. Only one is
 *  right, and `PLANAR` is it: the measurement is in the file's header, in gg_tile_format.mjs, and in
 *  assets/art.h. The rest are kept because "the plausible reading" is exactly the trap: this generator
 *  shipped NIBBLE_LOW for a build, and the cartridge drew stripes. */
export const LAYOUTS = {
  PLANAR: (b, r, x) => {
    const s = 7 - x;
    return (
      ((b[4 * r] >> s) & 1) |
      (((b[4 * r + 1] >> s) & 1) << 1) |
      (((b[4 * r + 2] >> s) & 1) << 2) |
      (((b[4 * r + 3] >> s) & 1) << 3)
    );
  },
  NIBBLE_LOW: (b, r, x) =>
    x % 2 === 0 ? b[4 * r + (x >> 1)] & 0x0f : (b[4 * r + (x >> 1)] >> 4) & 0x0f,
  NIBBLE_HIGH: (b, r, x) =>
    x % 2 === 0 ? (b[4 * r + (x >> 1)] >> 4) & 0x0f : b[4 * r + (x >> 1)] & 0x0f,
  /* The SMS-style 2 bits a pixel pair, in both byte orders. */
  TWOBIT_LL: (b, r, x) => {
    const hi = x < 4 ? 2 : 3;
    const s = 6 - 2 * (x % 4);
    return ((b[4 * r] >> s) & 3) | (((b[4 * r + hi] >> s) & 3) << 2);
  },
  TWOBIT_LH: (b, r, x) => {
    const lo = x < 4 ? 0 : 2;
    const s = 6 - 2 * (x % 4);
    return ((b[4 * r + lo] >> s) & 3) | (((b[4 * r + lo + 1] >> s) & 3) << 2);
  },
  PLANAR_LSB: (b, r, x) => {
    const s = x;
    return (
      ((b[4 * r] >> s) & 1) |
      (((b[4 * r + 1] >> s) & 1) << 1) |
      (((b[4 * r + 2] >> s) & 1) << 2) |
      (((b[4 * r + 3] >> s) & 1) << 3)
    );
  },
};

/** 32-byte tiles -> 8x8 grids of colour indexes, under a named layout. */
export function decodeTiles(raw, layout = 'PLANAR') {
  const f = LAYOUTS[layout];
  if (!f) throw new Error(`no such layout ${layout}`);
  const tiles = new Map();
  for (const [n, bytes] of raw) {
    const grid = [];
    for (let r = 0; r < 8; r++) {
      const row = [];
      for (let x = 0; x < 8; x++) row.push(f(bytes, r, x) & 0x0f);
      grid.push(row);
    }
    tiles.set(n, grid);
  }
  return tiles;
}

/** CRAM's 64 bytes -> 32 RGB triples. Entry i is `(g << 4) | r`, then `b`, each channel 0..15;
 *  entries 0..15 are the background's, 16..31 the sprites' (entry 0 of each table is transparent on
 *  the sprite plane). These are the numbers the tile grids index. */
export function cramRgb(pal) {
  const rgb = [];
  for (let i = 0; i < 32; i++) {
    const lo = pal[i * 2];
    const hi = pal[i * 2 + 1];
    rgb.push([(lo & 0x0f) * 17, (lo >> 4) * 17, hi * 17]);
  }
  return rgb;
}

/** A PNG's pixels: IHDR + the inflated IDAT, with the scanline filters undone. Non-interlaced,
 *  8-bit, grey / RGB / RGB-alpha / palette - which is what the emulator writes. */
export function readPng(path) {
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
  return { ...ihdr, channels, px };
}

/** The picture's colour -> CRAM entry, by nearest neighbour. The core expands a 4-bit channel on a
 *  curve of its own, not by * 17 - measured, a CRAM grey of 7 arrives as rgb(115,117,115) and a 10 as
 *  rgb(173,170,173) - so an exact table lookup misses and a nearest one does not. The result is cached
 *  per observed colour. A colour farther from every entry than three channel-steps returns -1 and is
 *  reported, not guessed at: the art checker gates the palette to be well separated (every colour at
 *  least 40/255 from the paper), so a real pixel is never ambiguous. */
export function cramFinder(rgb) {
  const cache = new Map();
  const limit = 3 * 17 * 17 * 3;
  return (triple) => {
    const k = triple.join(',');
    const hit = cache.get(k);
    if (hit !== undefined) return hit;
    let best = 0;
    let score = Infinity;
    rgb.forEach((c, i) => {
      const d = (c[0] - triple[0]) ** 2 + (c[1] - triple[1]) ** 2 + (c[2] - triple[2]) ** 2;
      if (d < score) {
        score = d;
        best = i;
      }
    });
    const out = score > limit ? -1 : best;
    cache.set(k, out);
    return out;
  };
}

/** A tile number -> the character the grid prints it as, so a screenshot reads as text. The
 *  vocabulary is the Game Boy port's - `gb/tools/screen_text.mjs` prints `.`, `#`, `-` and the ASCII
 *  glyphs, and `--expect` reads the grid the way a player does - with the Game Gear's own tiles added:
 *  the kinds, the brackets, the 16x16 centre icon (four quadrant tiles, printed as the quadrant they
 *  are), the frame's middle edges, and the four suit letters. */
export function label(t) {
  if (t >= 96 && t <= 191) return String.fromCharCode(t - 96 + 32);
  if (t >= 20 && t <= 43) return '▖▗▘▝'[t % 4];
  return (
    {
      0: '.',
      1: '#',
      2: '┌',
      3: '┐',
      4: '├',
      5: '┤',
      6: '└',
      7: '┘',
      8: '♠',
      9: '♥',
      10: '♦',
      11: '♣',
      12: '╔',
      13: '╗',
      14: '╚',
      15: '╝',
      16: '⚔',
      17: '!',
      18: '-',
      19: '•',
      44: '‾',
      45: '_',
      46: 'H',
      47: 'D',
      48: 'S',
      49: 'C',
    }[t] ?? `<${t}>`
  );
}

/* ── the command ──────────────────────────────────────────────────────────────────────────── */

const args = process.argv.slice(2);
const json = args.includes('--json');
const expectAt = args.indexOf('--expect');
const expect = expectAt >= 0 ? args[expectAt + 1] : null;
const path = args.find((a, i) => !a.startsWith('--') && !(expectAt >= 0 && i === expectAt + 1));
/* The library part of this file is imported by gg_tile_format.mjs, which passes its own argv: the
   command runs only when this file is the one the shell started. */
const isCommand = process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url);
if (path && isCommand) {
  const { raw, pal } = readArtBytes();
  const tiles = decodeTiles(raw, 'PLANAR');
  const rgb = cramRgb(pal);
  const nearest = cramFinder(rgb);
  const img = readPng(path);
  if (img.width !== 160 || img.height !== 144) {
    console.error(
      `${path} is ${img.width}x${img.height}; the Game Gear's window is 160x144 (scale 1)`,
    );
    process.exit(2);
  }
  const shot = (p) => [
    img.px[p * img.channels],
    img.px[p * img.channels + 1],
    img.px[p * img.channels + 2],
  ];
  const key = (g) => JSON.stringify(g);
  const byGrid = new Map();
  for (const [n, g] of tiles) if (!byGrid.has(key(g))) byGrid.set(key(g), n);
  const inked = [...tiles.entries()].filter(([, g]) => g.some((row) => row.some((v) => v !== 0)));
  const blanks = [...tiles.entries()]
    .filter(([, g]) => g.every((row) => row.every((v) => v === 0)))
    .map(([n]) => n);

  const rows = [];
  const unmatched = [];
  const foreign = new Map();
  for (let cy = 0; cy < 18; cy++) {
    let line = '';
    for (let cx = 0; cx < 20; cx++) {
      const cell = [];
      for (let r = 0; r < 8; r++) {
        const row = [];
        for (let c = 0; c < 8; c++) {
          const p = (cy * 8 + r) * img.width + (cx * 8 + c);
          const i = nearest(shot(p));
          if (i < 0) {
            const k = shot(p).join(',');
            foreign.set(k, (foreign.get(k) ?? 0) + 1);
            row.push(0);
          } else {
            row.push(i);
          }
        }
        cell.push(row);
      }
      const blank = cell.every((row) => row.every((v) => v === 0));
      let exact =
        blank && blanks.length
          ? [Math.min(...blanks)]
          : [byGrid.get(key(cell))].filter((n) => n !== undefined);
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

  if (json) {
    console.log(
      JSON.stringify(
        {
          path,
          size: [img.width, img.height],
          rows,
          unmatched,
          coloursNotInCram: [...foreign.entries()].map(([c, n]) => ({
            rgb: c.split(',').map(Number),
            pixels: n,
          })),
        },
        null,
        2,
      ),
    );
  } else {
    console.log(rows.join('\n'));
    if (unmatched.length) {
      console.log(`\n${unmatched.length} cells match no tile:`);
      for (const u of unmatched.slice(0, 24))
        console.log(`  (${u.x},${u.y}) nearest tile ${u.closest}, ${u.agree}/64 pixels agree`);
    }
    if (foreign.size) {
      console.log(`\n${foreign.size} colours are not in CRAM:`);
      for (const [c, n] of [...foreign.entries()].slice(0, 8))
        console.log(`  rgb(${c}) on ${n} pixels`);
    }
  }
  if (expect) {
    /* The blank tile prints as '.' and an unmatched cell as '?'; both are "nothing here", so the
       search reads the grid the way a player does - the Game Boy port's rule, kept. */
    const squashed = rows.map((r) => r.replace(/[?.]/g, ' ').trim());
    if (!squashed.some((r) => r.includes(expect))) {
      console.error(`the screen does not say ${JSON.stringify(expect)}:\n${rows.join('\n')}`);
      process.exit(2);
    }
    console.log(`ok: ${path} says ${JSON.stringify(expect)}`);
  }
}
