#!/usr/bin/env node
/* The cartridge's build manifest, printed.

   The Game Boy ROM is not built by a host toolchain: romdev bundles SDCC's sm83 port and its
   assembler as WASM, and `build` runs them in process. So the recipe for scoundrel.gb is a manifest,
   and this file is where it is written down - the sources, the headers, the startup code, where the
   code starts, and the checks the ROM has to pass afterwards.

   Run it to print the manifest:

     ./gb/tools/gb.sh rom
     node gb/tools/gb_rom.mjs --json     the manifest as one JSON object

   Hand the `build` object to romdev's build tool and it produces the ROM at `outputPath`; the
   `checks` are the gate the ROM has to clear on the emulator. Both are generated from this file, so
   the manifest an agent runs and the one a human reads are the same text.
*/
import { existsSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const gb = resolve(import.meta.dirname, '..');
const root = resolve(gb, '..');

/** The translation units. `gb_runtime.c` is the forked example's runtime (vblank, OAM, VRAM copies,
 *  the APU); the rest is the port. */
const SOURCES = [
  'main.c',
  'gb_runtime.c',
  'src/game/cards.c',
  'src/game/deck.c',
  'src/game/game.c',
  'src/game/rng.c',
  'src/ui/gb/screen.c',
  'src/ui/gb/play.c',
  'src/ui/gb/ui.c',
];

/** Every header, registered under the two spellings its includes use. The build flattens the
 *  translation units, so `src/game/cards.h` and the engine's own `cards.h` are separate lookups. */
const HEADERS = {
  'gb_hardware.h': '.',
  'gb_runtime.h': '.',
  'cards.h': 'src/game',
  'deck.h': 'src/game',
  'game.h': 'src/game',
  'rng.h': 'src/game',
  'screen.h': 'src/ui/gb',
  'play.h': 'src/ui/gb',
  'ui.h': 'src/ui/gb',
  'gb_shim.h': 'src/ui/gb',
  'gb_layout.h': 'src/ui/gb',
  'art.h': 'assets',
};

const build = {
  output: 'rom',
  platform: 'gb',
  language: 'c',
  sourcesPaths: Object.fromEntries(SOURCES.map((s) => [s, join(gb, s)])),
  includePaths: (() => {
    const paths = {};
    for (const [name, dir] of Object.entries(HEADERS)) {
      const file = join(gb, dir, name);
      paths[dir === '.' ? name : `${dir}/${name}`] = file;
      paths[name] = file;
    }
    return paths;
  })(),
  crt0Path: join(gb, 'gb_crt0.s'),
  // $0150, past the header's entry point and the Nintendo logo the crt0 checks: the stock gb crt0
  // vectors end at $0100 and the header table runs to $0150.
  codeLoc: 0x150,
  outputPath: join(gb, 'scoundrel.gb'),
};

/** What the cartridge has to answer when it is run. Each one is a question the emulator can answer,
 *  and every expected number comes from the rules and the layout, not from a screenshot. */
const checks = [
  {
    name: 'the title screen is on the screen',
    how: "frame({op:'verify', frames:30})",
    expect: 'verified:true, four colours, the title text drawn',
  },
  {
    name: 'the state is where the layout says, and empty',
    how: "memory({op:'read', region:'system_ram', offset:0x700}) before START",
    expect: '$C700..$C74A reads 0xFF: no game has been created on the title screen',
  },
  {
    name: 'START deals a real game',
    how: "input set start, step, then read $C700 (offsets in gb_layout.h's comment)",
    expect: 'health 20, weapon 0xFF, room_length 4, deck_length 40, status 0, engaged_count 0',
  },
  {
    name: 'a monster costs its value',
    how: 'input set east (the A button), step, read health and room_length',
    expect: 'room_length falls, health falls by the card rank, engaged_count rises',
  },
  {
    name: 'health 0 ends the run',
    how: 'press A through the room, read status at $C766',
    expect: 'status becomes 2 (GAME_LOST) when health reaches 0',
  },
  {
    name: 'the OAM DMA reads the page it is supposed to',
    how: "memory({op:'read', region:'gb_io', offset:0x46}) (the DMA register)",
    expect: '0xC1, the page shadow_oam lives on',
  },
  {
    name: 'the cursor is four sprites, in OAM and on screen',
    how: "memory({op:'read', region:'gb_oam', offset:0, length:16})",
    expect: 'the four corners: y 56 and 88, x 8 and 40, tiles 12, 13, 14, 15',
  },
  {
    name: 'an idle frame writes no VRAM at all',
    how: 'read the visible map ($9C00) and the tile block, step 300 frames with no input, read again',
    expect: '0 bytes changed, on both',
  },
  {
    name: 'a long run does not wedge',
    how: "input({op:'sequence'}) over ~480 frames of mixed buttons, then frame({op:'verify'})",
    expect: 'verified:true, no blank screen, no crash loop',
  },
  {
    name: 'a frame is cheap',
    how: "frame({op:'timing', frames:300, warmup:30, window:60, input:...})",
    expect: 'mean under 1 ms of a 16.7 ms frame (measured: 0.187 ms mean, 0.346 ms max)',
  },
  {
    name: 'no flashing',
    how: "frame({op:'flash', frames:900, input:...})",
    expect: "verdict:'ok' and checkOk:true (its 8 Hz control must fail)",
  },
];

const missing = [
  ...SOURCES.map((s) => join(gb, s)),
  ...Object.entries(HEADERS).map(([name, dir]) => join(gb, dir, name)),
  build.crt0Path,
].filter((p) => !existsSync(p));

const scenarios = join(root, 'snes/fixtures/cases.txt');
const engine = { snes: join(root, 'snes/src/game'), gb: join(gb, 'src/game') };

const manifest = {
  build,
  checks,
  notes: [
    'gb/src/game is snes/src/game byte for byte: make -C gb/test sync-test proves it, and the mutant list is shared for the same reason.',
    'output:"project" does not compile nested .c files, so the ROM is built from this manifest with output:"rom".',
    'The tile pool is generated by tools/make_art.py and gated by tools/check_art.py; scoundrel.gb includes it.',
    `The scenarios the suites share are ${scenarios}.`,
    `The engines compared by sync-test are ${engine.snes} and ${engine.gb}.`,
  ],
  missing,
};

if (process.argv.includes('--json')) {
  console.log(JSON.stringify(manifest, null, 2));
} else {
  console.log('romdev build manifest for scoundrel.gb\n');
  console.log(
    `  ${build.output}  ${build.platform}  ${build.language}  codeLoc 0x${build.codeLoc.toString(16)}`,
  );
  console.log(`  crt0   ${build.crt0Path}`);
  console.log(`  out    ${build.outputPath}\n`);
  console.log('  sources');
  for (const s of SOURCES) console.log(`    ${s}`);
  console.log('\n  headers, registered as "<dir>/<name>" and bare "<name>"');
  for (const [name, dir] of Object.entries(HEADERS))
    console.log(`    ${dir === '.' ? '' : dir + '/'}${name}`);
  console.log('\n  the gate the ROM has to clear');
  for (const c of checks) console.log(`    ${c.name}\n      ${c.how}\n      expect: ${c.expect}`);
  console.log('');
  for (const n of manifest.notes) console.log(`  · ${n}`);
  if (missing.length) {
    console.log('\n  MISSING from the tree:');
    for (const m of missing) console.log(`    ${m}`);
    process.exit(1);
  }
  console.log('\n  every source, header and crt0 the manifest names is present.');
}
