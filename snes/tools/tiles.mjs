/**
 * The art compiler: snes/art/tiles.txt is every tile and every color the cartridge draws, drawn
 * as ASCII art, and this turns it into snes/cart/tiles.h — the array the cartridge DMAs into VRAM
 * and the palette it hands to the console.
 *
 * It is run on the host, where node is, and not during the ROM build, which happens in a container
 * that has no node: the generated header is committed, and regenerated when the art changes.
 *
 *   node snes/tools/tiles.mjs
 *
 * A block is a `tile` line pairing one tile index with one label — or four pairs, for a 16x16
 * block that becomes four tiles, each quarter named by its own pair — followed by eight lines of
 * eight characters for an 8x8 tile, or sixteen lines of sixteen for a 16x16 block, whose four
 * tiles are its top-left, top-right, bottom-left and bottom-right quarters. '.' is nothing, '#'
 * is ink, '+' is a darker ink and '*' is a green ink.
 */
import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const ART = fileURLToPath(new URL('../art/tiles.txt', import.meta.url));
const HEADER = fileURLToPath(new URL('../cart/tiles.h', import.meta.url));

const TILE_COUNT = 256;
const TILE_BYTES = 32;
const COLOR_COUNT = 16;
const INK = { '.': 0, '#': 1, '+': 2, '*': 3 };

const fail = (message) => {
  throw new Error(`snes/art/tiles.txt: ${message}`);
};

/** A 16x16 block splits into four 8x8 tiles, numbered by their quarters. */
const quartersOf = (values) => {
  const read = (rowStart, columnStart) => {
    const tile = [];
    for (let row = 0; row < 8; row++) {
      for (let column = 0; column < 8; column++) {
        tile.push(values[(rowStart + row) * 16 + columnStart + column]);
      }
    }
    return tile;
  };
  return [read(0, 0), read(0, 8), read(8, 0), read(8, 8)];
};

const parse = (text) => {
  const lines = text.split('\n');
  const tiles = new Map();
  const colors = new Map();
  for (let index = 0; index < lines.length; index++) {
    const line = lines[index].replace(/\r$/, '');
    const words = line
      .trim()
      .split(/\s+/)
      .filter((word) => word !== '');
    if (words.length === 0 || line.trimStart().startsWith('#')) {
      continue;
    }
    if (words[0] === 'color') {
      if (words.length !== 5) {
        fail(`line ${index + 1}: color needs an index and three components`);
      }
      const color = Number.parseInt(words[1], 10);
      const components = words.slice(2).map((word) => Number.parseInt(word, 10));
      if (color < 0 || color >= COLOR_COUNT || colors.has(color)) {
        fail(`line ${index + 1}: color ${words[1]} is not a color once`);
      }
      if (components.some((value) => Number.isNaN(value) || value < 0)) {
        fail(`line ${index + 1}: a color is three components`);
      }
      if (components.some((value) => value > 31)) {
        fail(`line ${index + 1}: a color is five bits of red, green and blue`);
      }
      colors.set(color, components);
      continue;
    }
    if (words[0] !== 'tile') {
      fail(`line ${index + 1}: ${words[0]} is neither color nor tile`);
    }
    if (words.length !== 3 && words.length !== 9) {
      fail(`line ${index + 1}: tile wants index and label pairs`);
    }
    const pairs = words.slice(1);
    const indices = pairs
      .filter((word, at) => at % 2 === 0)
      .map((word) => {
        if (!/^[0-9a-f]{2}$/.test(word)) {
          fail(`line ${index + 1}: ${word} is not a tile index`);
        }
        return Number.parseInt(word, 16);
      });
    const labels = pairs.filter((word, at) => at % 2 === 1);
    const big = indices.length === 4;
    if (labels.some((label) => !/^[a-z][a-z0-9-]*$/.test(label))) {
      fail(`line ${index + 1}: ${labels.join(' ')} is not a label`);
    }
    indices.forEach((tileIndex, at) => {
      if (tileIndex > 0xff || (big && tileIndex !== indices[0] + at)) {
        fail(`line ${index + 1}: ${tileIndex.toString(16)} is not a free index in a row`);
      }
      if (tiles.has(tileIndex)) {
        fail(`line ${index + 1}: tile ${tileIndex.toString(16).padStart(2, '0')} is drawn twice`);
      }
    });
    const side = big ? 16 : 8;
    const rows = lines.slice(index + 1, index + 1 + side);
    index += side;
    if (
      rows.length !== side ||
      rows.some((row) => row.replace(/\r$/, '').length !== side) ||
      rows.some((row) => [...row.replace(/\r$/, '')].some((pixel) => INK[pixel] === undefined))
    ) {
      fail(`line ${index + 1}: ${labels.join(' ')} needs ${side} lines of ${side} of '.#+*'`);
    }
    const values = rows.flatMap((row) => [...row.replace(/\r$/, '')].map((pixel) => INK[pixel]));
    const tilesOf = big ? quartersOf(values) : [values];
    tilesOf.forEach((valuesOf, at) => {
      tiles.set(indices[at], {
        label: labels[at].toUpperCase().replaceAll('-', '_'),
        values: valuesOf,
      });
    });
  }
  return { tiles, colors };
};

const { tiles, colors } = parse(readFileSync(ART, 'utf8'));

if (!tiles.has(0x00)) {
  fail('tile 00 is what an empty cell holds, and it has to be drawn');
}
if (tiles.get(0x00).values.some((value) => value !== 0)) {
  fail('tile 00 has to be blank');
}
for (let color = 0; color < COLOR_COUNT; color++) {
  if (!colors.has(color)) {
    fail(`color ${color} is never spelled`);
  }
}

/** Tiles are four bitplanes with the LSB plane first, and the leftmost pixel of a row is its high
 * bit. */
const bytesOf = (values) => {
  const bytes = new Uint8Array(TILE_BYTES);
  values.forEach((value, pixel) => {
    const row = Math.floor(pixel / 8);
    const column = pixel % 8;
    for (let plane = 0; plane < 4; plane++) {
      if ((value >> plane) & 1) {
        bytes[plane * 8 + row] |= 1 << (7 - column);
      }
    }
  });
  return bytes;
};

const hexBytes = (bytes) => [...bytes].map((byte) => `0x${byte.toString(16).padStart(2, '0')}`);

const wordsOf = () => {
  const words = [];
  for (let color = 0; color < COLOR_COUNT; color++) {
    const [red, green, blue] = colors.get(color);
    words.push(
      `  /* ${color} */ 0x${(red | (green << 5) | (blue << 10)).toString(16).padStart(4, '0')},`,
    );
  }
  return words;
};

const definesOf = () => {
  const lines = [];
  for (const [index, tile] of [...tiles.entries()].sort(([left], [right]) => left - right)) {
    lines.push(`#define TILE_${tile.label} 0x${index.toString(16).padStart(2, '0')}`);
  }
  return lines;
};

const tablesOf = () => {
  const tables = [];
  for (const start of [0x00, 0x80]) {
    const rows = [];
    for (let index = start; index < start + 0x80; index++) {
      const tile = tiles.get(index);
      const label = tile === undefined ? 'blank' : tile.label;
      rows.push(
        `  /* ${index.toString(16).padStart(2, '0')} ${label.padEnd(12)}*/ {${hexBytes(
          bytesOf(tile === undefined ? new Array(64).fill(0) : tile.values),
        ).join(',')}}`,
      );
    }
    tables.push(
      `static const unsigned char art_tiles_0x${start.toString(16).padStart(2, '0')}[0x80][${TILE_BYTES}] = {\n${rows.join(',\n')},\n};`,
    );
  }
  return tables;
};

writeFileSync(
  HEADER,
  `/* Generated by snes/tools/tiles.mjs from snes/art/tiles.txt: node snes/tools/tiles.mjs.
 *
 * The tiles the cartridge DMAs into VRAM: 8x8 pixels, four colors each, four bitplanes with the
 * LSB plane first and the leftmost pixel of a row as its high bit. A tile is numbered by what it
 * is drawn as, so the font is indexed by the ASCII code of its character and the art the cartridge
 * draws itself is named below. The palette is sixteen colors, each five bits of blue, five of
 * green and five of red, which is what a 16-color background reads. Tiles are in two tables
 * because a source file this wide is more than the toolchain will swallow in one.
 */
#ifndef SCOUNDREL_CART_TILES_H
#define SCOUNDREL_CART_TILES_H

${definesOf().join('\n')}

${tablesOf().join('\n\n')}

static const unsigned short art_palette[${COLOR_COUNT}] = {
${wordsOf().join('\n')}
};

#endif /* SCOUNDREL_CART_TILES_H */
`,
);

const drawn = [...tiles.values()].filter((tile) => tile.values.some((value) => value !== 0));
console.log(
  `${drawn.length} tiles drawn, ${TILE_COUNT - drawn.length} blank, ${COLOR_COUNT} colors in tiles.h`,
);
