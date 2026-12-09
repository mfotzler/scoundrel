#!/usr/bin/env node
/* CRAM, read back and compared with the palette the art was made for.

   `frame({op:'verify'})` counts colours: it said 10 distinct colours, `#ffffff` over 79 % of the
   window, for a screen whose hearts were black. The tiles can be right, the map right, the layout
   right, and every colour wrong, because the palette is 64 bytes of port writes and nothing in the
   toolchain checks them. This is that check, run against the emulator's own CRAM:

     node gamegear/tools/gg_cram.mjs gamegear/build/cram.bin
     node gamegear/tools/gg_cram.mjs --expect 5 gamegear/build/cram.bin   print one entry as #rrggbb

   The file is the 64 bytes of `memory({op:'read', region:'gg_cram', offset:0, length:64})` written
   out by `outputPath`. The expectation is `assets/art.c`'s `art_palette`, the one definition, read
   through the same parser the tile decoder uses; a byte the emulator holds that the cartridge did
   not write is the gate's business.

   Two things the Game Gear adds to the Game Boy's version of this check. An entry is **two bytes**,
   `(G << 4) | R` then `B` - a 12-bit colour, four levels per gun - and the emulator reads back
   **0** in the high nibble of the second byte, the five bits the console discards: a nonzero one
   there is the port writing more colour than the hardware keeps. And the console's 6-bit
   Master-System palette (a 256x192 SMS image, which is what a cart with an SMS region byte boots
   as) reads back as its own table, not the one written, so this check doubles as the region check
   the header step makes: 32 entries, each a multiple of 17 in the decoded RGB, is the 4-level
   Game Gear ramp.
*/
import { readFileSync } from 'node:fs';
import { cramRgb, readArtBytes } from './gg_screen_text.mjs';

const args = process.argv.slice(2);
const expectAt = args.indexOf('--expect');
const path = args.find((a, i) => !a.startsWith('--') && !(expectAt >= 0 && i === expectAt + 1));
if (!path) {
  console.error('usage: gg_cram.mjs [--expect INDEX] CRAM-BIN');
  process.exit(1);
}

const raw = readFileSync(path);
if (raw.length !== 64) {
  console.error(`${path}: ${raw.length} bytes, expected the 64 bytes of CRAM`);
  process.exit(1);
}
const live = [...raw];
const { pal: made } = readArtBytes();

const problems = [];
for (let i = 0; i < 64; i++) {
  if (live[i] !== made[i]) {
    problems.push(
      `byte ${i} (entry ${i >> 1}, ${i % 2 === 0 ? 'RG' : 'B '}) reads ${live[i]} where art.c has ${made[i]}`,
    );
  }
}
const highNibbles = live.filter((b, i) => i % 2 === 1 && (b & 0xf0) !== 0);
if (highNibbles.length) {
  problems.push(
    `${highNibbles.length} entries carry a nonzero high nibble in the blue byte: the Game Gear keeps 4 bits a gun and reads back ${highNibbles.map((b) => b.toString(16))}`,
  );
}

const rgb = cramRgb(live);
const levels = new Set(rgb.flat());
const ramp = [...levels].every((v) => v % 17 === 0);
if (!ramp) {
  problems.push(
    `decoded levels ${[...levels].join(',')} are not the Game Gear's 0,17,...,255 ramp - the picture is not being read as 4-level colour`,
  );
}

if (expectAt >= 0) {
  const n = Number(args[expectAt + 1]);
  const [r, g, b] = rgb[n];
  console.log(
    `  entry ${n}: ${(live[n * 2] | (live[n * 2 + 1] << 8)).toString(16).padStart(4, '0')} -> #${[r, g, b].map((v) => v.toString(16).padStart(2, '0')).join('')}`,
  );
}

const distinct = new Set(rgb.map((c) => c.join(','))).size;
console.log(`${path}: 32 entries, ${distinct} distinct colours, ${levels.size} distinct levels`);
for (let i = 0; i < 32; i++) {
  const [r, g, b] = rgb[i];
  const hex = `#${[r, g, b].map((v) => v.toString(16).padStart(2, '0')).join('')}`;
  if (i < 8 || i === 17) {
    console.log(
      `  ${String(i).padStart(2)}  ${(live[i * 2] | (live[i * 2 + 1] << 8)).toString(16).padStart(4, '0')}  ${hex}`,
    );
  }
}

if (problems.length) {
  for (const p of problems) console.log(`  FAIL  ${p}`);
  process.exit(2);
}
console.log(`  ok: CRAM is assets/art.c's palette, all 64 bytes, 4-level ramp`);
