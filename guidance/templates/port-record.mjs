#!/usr/bin/env node
/*
  Template: the cartridge record.  Copy to <port>/tools/<port>_rom.mjs.

  What this file IS: the claim about one cartridge, written so a machine checks it.
  Every entry in `checks` is { name, how, expect } - the `how` is a sentence an
  agent runs verbatim against the emulator, and the `expect` is the measured
  value, dated.  Nothing here is a floor: a number you had to nudge to make a
  run pass belongs in a comment that says what the nudge means.

  What this file is NOT: a gate you can run by itself.  It drives an emulator
  through tool calls (romdev), so the human runs it through the agent, and
  `<port>.sh rom` prints the manifest the build takes.

  Replace: game / Game / GAME / gb / snes / gamegear / gb.sh
  Delete every check your cart does not have, and add a check for every number
  in your docs: an address in a comment is a claim, and this array is where the
  claim gets answered.
*/

import { createHash } from 'node:crypto';
import { readFile, writeFile } from 'node:fs/promises';
import { basename, dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const port = 'gb'; // gb | snes | gamegear
const tree = resolve(here, '..', '..');
const romPath = join(tree, port, `game.${port === 'snes' ? 'sfc' : port}`);

/** The build this record describes: the manifest `gb.sh rom` prints, verbatim. */
export const build = {
  output: 'rom', // 'project' does not compile nested .c files
  platform: 'gb', // gb | snes | sms
  sourceDir: join(tree, port),
  manifestPath: join(tree, port, 'build', 'manifest.json'),
  outputPath: join(tree, 'build', `${basename(romPath)}`),
  postBuild: {
    // The header step is what makes the image a cartridge.  The --check form
    // is the gate: a ROM that skipped the step fails it, loudly.
    command: 'node',
    args: [join(tree, port, 'tools', 'patch_title.mjs')],
    verify: 'node',
    verifyArgs: [join(tree, port, 'tools', 'patch_title.mjs', '--check')],
  },
};

/**
 * The checks.  Shape, and nothing else, is the template: your cart has different
 * numbers.  Each one is written in the tense of a measurement.
 */
export const checks = [
  {
    name: 'the build is the build twice',
    how: 'link the same tree twice, from two output paths, and sha256 both',
    expect:
      'the same digest both times, and the length is exactly 32 768 bytes. ' +
      'Measured 2026-12-10 on a 32 KB ROM-only DMG cart: 41537161… unpatched, ' +
      'twice, from two output paths.',
  },
  {
    name: 'the header is the header',
    how: "node gb/tools/patch_title.mjs --check  (no path argument; it knows the tree's path)",
    expect:
      'the title at $0134, the logo at $0104, $0143 0x00 (DMG only), $0147 0x00 ' +
      '(ROM only), $0148 0x00 (32 KB), $0149 0x00 (no RAM), licensee 0x33, the ' +
      'header checksum at $014D = 0x04. Measured 2026-12-10. The global checksum ' +
      'is a function of EVERY byte, so record it as a dated number and say the ' +
      'header checksum covers only $0134..$014C and did not move.',
  },
  {
    name: 'the unpatched link is refused',
    how: "run --check against the link's output before the header step",
    expect:
      'it fails on every field at once: title $FF-padded, $0147 0x03 (MBC1 + RAM), ' +
      '$0149 0x02 (8 KB of cartridge RAM), licensee 0xffff, and a header checksum ' +
      'that is not the sum. The point of the check is that a cart with a save it ' +
      'cannot keep, and a mapper it does not have, does not ship.',
  },
  {
    name: 'the layout probe answers',
    how: "memory({op:'read', region:'system_ram', offset:0x1100, length:512, inline:true})",
    expect:
      '`magic` first, then sizeof(state) 75, game_status_t 1, sizeof(void *) 2, ' +
      'probe_size 313, and the offset table. Measured 2026-12-10. The offsets are ' +
      '16-bit entries because an 8-bit table answered 11 for the offset 267. ' +
      'inline:true is not optional: a read that returns a path parses as all ' +
      'zeros, and all zeros reads as a wedged cart.',
  },
  {
    name: 'the panel spells itself out',
    how: 'node gb/tools/screen_text.mjs  (every 8x8 cell against assets/art.h)',
    expect:
      '0 unmatched cells, and the words: `SEED 12345` at the title, `SCORE -186` ' +
      'and `SEED 4055629249` at the end. Measured 2026-12-10. This is the gate ' +
      'that sees a missing glyph, a number off the edge and a screen that kept ' +
      "the previous screen's rows: frame({op:'verify'}) is TRUE of all three.",
  },
  {
    name: 'the seed is the seed of the deal frame',
    how:
      "step until the probe's `frames` reaches 7, press START (12 held, 12 " +
      'released), tap A (12/12) until `status` moves, settle 200 frames, decode',
    expect:
      '`seed_of(8)` is 4 055 629 249 - the deal frame is one past the press ' +
      'frame, because create_game burns one round of the LCG. Measured 2026-12-10. ' +
      'A press held for 3 frames measures a game that answers nothing: the core ' +
      'takes 7 to 10 frames to deliver an edge.',
  },
  {
    name: 'an idle frame does nothing',
    how: "read the probe's counters over 400 idle frames",
    expect:
      'idle_frames grew by 401, paints did not move at all, map_flush_bytes was ' +
      '0, and the DMA register kept reading $D0. Measured 2026-12-10. Give the ' +
      'control its own numbers, and say the motion floor a still screen measures ' +
      "is the check's guard, not the game's.",
  },
  {
    name: 'the frame fits its budget',
    how: "frame({op:'timing', frames:300, warmup:60})",
    expect:
      '0.150 ms min, 0.158 ms mean, 0.449 ms max, out of a 16.7 ms frame, with ' +
      'contention.exclusive true and noisy false; gpuMs.available false, because ' +
      'this core renders on the CPU. Measured 2026-12-10. No probe, no cpu read ' +
      'inside the loop: on 2026-12-09 that froze the core.',
  },
];

/** sha256 + length + the header checksum: the trio, recorded together. */
export async function digest() {
  const bytes = await readFile(romPath);
  return {
    path: romPath,
    sha256: createHash('sha256').update(bytes).digest('hex'),
    length: bytes.length,
    headerChecksum: bytes[0x014d], // <port>-specific; delete for a platform without it
    globalChecksum: (bytes[0x014e] << 8) | bytes[0x014f],
  };
}

if (process.argv[1] && basename(process.argv[1]).startsWith('gb_rom')) {
  const json = process.argv.includes('--json');
  const out = process.argv.indexOf('--json-out');
  const report = {
    built: new Date().toISOString().slice(0, 10),
    build,
    checks,
    digest: await digest(),
  };
  const text = JSON.stringify(report, null, 2) + '\n';
  if (out > 0) await writeFile(process.argv[out + 1], text);
  if (json || out < 0) process.stdout.write(text);
}
