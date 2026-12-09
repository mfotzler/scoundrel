#!/usr/bin/env node
/* Which byte layout does the VDP read a tile as? The picture answers, exactly.

   Every claim about the Game Gear's pattern format is arguable, and the plausible readings disagree:
   the forked scaffold's comment says four bitplanes a row (the Genesis' shape), the handheld's own
   documentation tradition says two pixels a byte, and the port shipped the second reading on the
   strength of it. The build drew vertical stripes and colour fragments - recognisable as *something*
   being drawn, and `frame({op:'verify'})` was content with that.

   So this tool does not argue. It takes the tile bytes as `assets/art.c` holds them - the bytes that
   are in the ROM - and decodes them under every candidate layout. Then it decodes a real screenshot
   into colour indexes through CRAM, cell by cell, and asks how many of its 20x18 cells each decoding
   reproduces **tile for tile, all 64 pixels**. The layout the hardware reads reproduces every cell,
   because it is the same function the VDP is; the others reproduce only the blank tiles, which agree
   with every layout. Measured on the title screen: PLANAR 360 of 360 cells and 24 non-blank tiles
   identified; every other reading 151 of 360 cells and **zero** non-blank tiles - the blank-tile
   count, which is the floor, not a result.

   **What the score does not prove**, learned the hard way: the score compares the screenshot against
   `art.c` decoded under the layout being scored, and the VDP decodes those same bytes under the
   layout the VDP reads. So 360/360 identifies the hardware's layout and the map's tile indices - and
   it is **guaranteed for any tile bytes whatsoever**, including bytes that draw hairlines. This tool
   reported "PLANAR, 360 of 360, 24 non-blank tiles" for a build whose art was encoded as nibbles:
   the cell match held, the screen was unreadable, and a player reported exactly that. The check that
   pins the art's format is `tools/check_art.py`, whose `decode` inverts PLANAR and compares the
   pixels to the canvas the generator drew: the canvas is the third party, the layout is the
   hardware's, and a generator that changes format fails there. A picture check that decodes its
   reference with the same function as the device under test measures nothing - the whole lesson, in
   the file that taught it.

   A cell covered by a sprite is the one thing that spoils it: the sprite wins those pixels, so its
   cell is the sprite's tile, not the map's. Run this on a screen with no cursor over the window - the
   title screen, with every slot parked at Y $E0 - and expect every cell to match.

   Usage:

     node gamegear/tools/gg_tile_format.mjs gamegear/build/title.png
     node gamegear/tools/gg_tile_format.mjs --expect PLANAR gamegear/build/title.png   exit 2 if not

   The PNG reader, the CRAM table and the layouts come from gg_screen_text.mjs, which is the tool that
   uses the winning layout every day.
*/
import {
  readArtBytes,
  decodeTiles,
  cramRgb,
  cramFinder,
  readPng,
  LAYOUTS,
} from './gg_screen_text.mjs';

const args = process.argv.slice(2);
const expectAt = args.indexOf('--expect');
const expect = expectAt >= 0 ? args[expectAt + 1] : null;
const path = args.find((a, i) => !a.startsWith('--') && !(expectAt >= 0 && i === expectAt + 1));
if (!path) {
  console.error('usage: gg_tile_format.mjs [--expect LAYOUT] shot.png');
  process.exit(2);
}

const { raw, pal } = readArtBytes();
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

/* The screenshot's cells, as colour indexes: the same numbers the tile grids are written in. */
const cells = [];
const foreign = new Map();
for (let cy = 0; cy < 18; cy++) {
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
        }
        row.push(i < 0 ? 0 : i);
      }
      cell.push(row);
    }
    cells.push({ x: cx, y: cy, grid: cell, key: JSON.stringify(cell) });
  }
}

const results = [];
for (const name of Object.keys(LAYOUTS)) {
  const tiles = decodeTiles(raw, name);
  const byGrid = new Map();
  for (const [n, g] of tiles) {
    const k = JSON.stringify(g);
    if (!byGrid.has(k)) byGrid.set(k, n);
  }
  let hits = 0;
  const samples = [];
  for (const c of cells) {
    const n = byGrid.get(c.key);
    if (n !== undefined) {
      hits++;
      if (samples.length < 6 && n !== 0) samples.push(`(${c.x},${c.y})=${n}`);
    }
  }
  const distinct = new Set(
    cells.map((c) => byGrid.get(c.key)).filter((n) => n !== undefined && n !== 0),
  ).size;
  results.push({ name, hits, distinct, samples: samples.join(' ') });
}
results.sort((a, b) => b.hits - a.hits || b.distinct - a.distinct);

const total = cells.length;
console.log(
  `${path}: ${total} cells of the 20x18 window, decoded through CRAM's ${rgb.length} entries`,
);
if (foreign.size) {
  console.log(
    `${foreign.size} pixel colours are farther from every CRAM entry than three channel-steps:`,
  );
  for (const [c, n] of [...foreign.entries()].slice(0, 6))
    console.log(`  rgb(${c}) on ${n} pixels`);
}
for (const r of results) {
  console.log(
    `  ${String(r.hits).padStart(3)}/${total} cells  ${String(r.distinct).padStart(3)} non-blank tiles  ${r.name}   ${r.samples}`,
  );
}

if (expect) {
  const win = results.find((r) => r.name === expect);
  if (!win || win.hits !== total) {
    console.error(
      `${expect} reproduces ${win ? win.hits : 0} of ${total} cells; it is not the format the VDP reads`,
    );
    process.exit(2);
  }
  console.log(
    `ok: ${expect} reproduces every cell of the picture, ${win.distinct} non-blank tiles identified`,
  );
}
