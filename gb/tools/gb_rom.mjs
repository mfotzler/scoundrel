#!/usr/bin/env node
/* The cartridge's build manifest, printed.

   The Game Boy ROM is not built by a host toolchain: romdev bundles SDCC's sm83 port and its
   assembler as WASM, and `build` runs them in process. So the recipe for scoundrel.gb is a manifest,
   and this file is where it is written down - the sources, the headers, the startup code, where the
   code starts, the step that fills the cartridge header, and the checks the ROM has to pass
   afterwards.

   Run it to print the manifest:

     ./gb/tools/gb.sh rom
     node gb/tools/gb_rom.mjs --json     the manifest as one JSON object

   Hand the `build` object to romdev's build tool and it produces the ROM at `outputPath`; then run
   the `postBuild` step, which is what turns the linked binary into a cartridge; the `checks` are the
   gate the ROM has to clear on the emulator. Both are generated from this file, so the manifest an
   agent runs and the one a human reads are the same text.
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

/** The link's own header pass is not this cart's header. romdev runs a bundled rgbfix after the
 *  link: it writes the Nintendo logo, both checksums and the platform byte, leaves the title window
 *  padded with $FF, and fills the cart-size bytes with its defaults - measured on this build's
 *  output, $0147 = $03 (MBC1 + RAM) and $0149 = $02 (8 KB of cartridge RAM). This cart has no MBC, no
 *  RAM and no battery, and its global checksum has to be the sum of the corrected bytes. So the step
 *  is not decoration: it is where the cartridge says what it is, and `--check` fails a ROM that has
 *  not had it. */
const postBuild = {
  command: 'node gb/tools/patch_title.mjs',
  verify: 'node gb/tools/patch_title.mjs --check',
  fills: {
    title: 'SCOUNDREL at $0134, the 11-byte field $0134..$013E: the link leaves it padded with $FF',
    logo: "the canonical Nintendo logo at $0104, which the boot ROM checks - rgbfix writes it, and warns 'Overwrote a non-zero byte' because gb_crt0.s ships one of its own",
    platform:
      '$0143 = 0x00: DMG only, so the cartridge is not asking for a CGB. rgbfix writes 0x00; the step states it from the project, so it is a decision and not a default',
    cartType:
      '$0147 = 0x00: ROM only, no battery, no MBC. This is the byte rgbfix gets wrong for this cart - its default is 0x03, MBC1 with RAM',
    romSize: '$0148 = 0x00: 32 KB, the whole image',
    ramSize:
      '$0149 = 0x00: no cartridge RAM. rgbfix writes 0x02, 8 KB, on a cart with none - the one field that is not merely untidy, because a flash cart allocates a save the cart cannot keep',
    licensee: '$0144/$0145 = "33", the new-licensee field a DMG cart has to carry',
    checksums:
      'the header checksum at $014D = (sum of $0134..$014C, each as -b-1) and the global checksum at $014E/$014F, big-endian, over every byte of the file except those two. rgbfix writes both for its own bytes, so correcting the header makes them stale and both are recomputed here',
  },
};

/** What the cartridge has to answer when it is run. Each one is a question the emulator can answer,
 *  and every expected number comes from the rules and the layout, not from a screenshot. The
 *  measured numbers are what the last run of the gate returned, so a check that starts failing means
 *  the cartridge changed, not that the description did.
 *
 *  Two of these read the **layout probe** at $CB00 (gb_layout.h, filled by the cartridge at boot).
 *  It exists because the addresses in a comment are a claim: the probe reports the sizes the compiler
 *  built, every field's offset, and the address each pinned object really got. It is also the only
 *  channel the drawing has - the core's `system_ram` mirror of VRAM reads as blanks between frames,
 *  so "is the game painting?" cannot be asked of VRAM, and a screen that repaints itself every frame
 *  is invisible in a screenshot. */
const checks = [
  {
    name: 'the cartridge header is a real cartridge header',
    how: 'the postBuild verify: `node gb/tools/patch_title.mjs --check`',
    expect:
      'title SCOUNDREL at $0134, the Nintendo logo at $0104, $0143 0x00 (DMG only), $0147 0x00 (ROM only), $0148 0x00, $0149 0x00 (no RAM), the header checksum at $014D 0x04 and the global checksum at $014E/$014F both true. Measured on the linked binary before the step: the title $FF-padded, $0147 0x03, $0149 0x02, and --check fails it on both counts',
  },
  {
    name: 'the build is the build twice',
    how: 'build to two output paths and compare; then patch and compare',
    expect:
      'the linked bytes are identical from either path (measured f91f969f... for both), and the patched ROM is de0268cd... - 32 768 bytes, the same image a rebuild produces',
  },
  {
    name: 'the cartridge reports its own layout, and it is the documented one',
    how: "memory({op:'read', region:'system_ram', offset:0xb00, length:208}) - PROBE_RAM $CB00",
    expect:
      "magic 0x5C4B; sizeof(game_state_t) 75; sizeof(game_status_t) 1; the offsets 0,1,2,15,16,20,21,65,66,67,69,70,71,74; map $C600 with 1024 bytes, the runtime's OAM shadow $C100; and the addresses the code uses: game $CA00, probe $CB00, map $C600, the DMA source $CE00",
  },
  {
    name: "the state page is the port's page, not the linker's",
    how: "memory({op:'read', region:'system_ram', offset:0xa00, length:75}) before START, then breakpoint({on:'write', address:0xca01, value:0xef})",
    expect:
      "67 of the 75 bytes read 0xFF; 8 of them (1, 7, 23, 39, 45, 47, 51, 55) read a value, and the write breakpoint over 600 frames finds nothing writing $CA01 with 0xEF, so those 8 are the emulator's fill and not the program's. What the check is really for: the page is above the .bss the crt0 clears - the clear reaches $C200 and past, measured with a write breakpoint on the map's first byte - so nothing boots over the game",
  },
  {
    name: 'START deals a real game, read out of the state at $CA00',
    how: "input({op:'set'}) start, step, then read $CA00 at gb_layout.h's offsets - health 0, weapon 1, attached_count 15, room 16, room_length 20, deck 21, deck_length 65, status 66, score 67, engaged_count 74",
    expect:
      'health 20, weapon 0xFF (CARD_NONE), attached_count 0, room_length 4, deck_length 40, status 0, engaged_count 0, score negative (the monsters in the deck count against the player). Measured: 20 / 0xFF / 0 / 4 / 40 / 0 / -186. Each is a scalar at a documented offset, and the rules are what say the number',
  },
  {
    name: 'what the core will not read back, written down so no check leans on it',
    how: "memory({op:'read', region:'system_ram', offset:0xa00, length:75}) and look at the deck and the room array",
    expect:
      'the card ids do not come back as card ids: 32 of the 40 live deck bytes read outside 0..43 (0xCA is not a card) and the room reads 195,197,5,200 - stable across reads, so it is the mirror and not the game. Card identity is asserted on the host suite, where the tiles decode back as rank and suit, and on the cartridge by what a card does: health, deck length, score. Never by a card id read out of WRAM',
  },
  {
    name: 'a room plays: engaging costs hit points, and the third card completes it',
    how: "input set east (A) to engage, select for weapon mode, stepping and reading the probe's published view after every press",
    expect:
      'the measured trail, as health / engaged_count / room_length / deck_length / status / weapon_mode / score: 17/1/3/40/0/0/-192, then 20/2/2/40/0/0/-192, then 15/0/4/37/0/0/-164. engaged_count rises 1 then 2; the room completes (engaged 0, room_length back to 4, deck_length down 3 - a new room dealt); health moves by what the cards do; the score rises as monsters leave the deck',
  },
  {
    name: 'health 0 ends the run',
    how: 'press A through rooms until the probe reports a status that is not 0, then read the map at $C600',
    expect:
      "status 2 (GAME_LOST) at health 0, and the end screen drawing its numbers - the tile numbers at $C600 decode as text: 'SCORE -166', 'HEALTH LEFT 0', 'SEED -5585', and the legend's 'SEL WEAPON START NEW'",
  },
  {
    name: 'the OAM DMA reads the page the port pins',
    how: "memory({op:'read', region:'gb_io', offset:0x46}) - the DMA register - against the probe's oam_src_addr",
    expect:
      "0xCE, the page OAM_SRC_RAM names, and not 0xC1. The runtime's shadow at $C100 is an absolute object with SDCC's .bss allocated across the page, so copying 160 sprite bytes into it wrote over the linker's variables - the screens' 'a snapshot exists' flag among them - and every frame repainted the whole screen",
  },
  {
    name: 'the cursor is four sprites, in OAM and on screen',
    how: "memory({op:'read', region:'gb_oam', offset:0, length:16})",
    expect: 'the four corners: y 56 and 88, x 8 and 40, tiles 12, 13, 14, 15, attribute 0',
  },
  {
    name: 'an idle frame paints nothing',
    how: "read the probe's paints and idle_frames at $CB00+48 and +50, step 300 frames with no input, read again",
    expect:
      'idle_frames grows by the passes and paints does not move at all (measured: 150 passes, 150 idle frames, 0 paints). The core reads the map mirror as blanks between frames, so VRAM byte counts cannot answer this; the cartridge has to say',
  },
  {
    name: 'a long run does not wedge',
    how: "input({op:'set'}) presses over 900 frames of mixed buttons, then frame({op:'verify'}), and read the probe's counters",
    expect:
      "verified:true at the title, in the room and at the end screen; no blank screen and no crash loop; the frame counter advancing all the way (measured 585 passes and 79 paints over the run's frames, 507 of them painting nothing) - a ROM that stops answering its input stops its counter, which is how a wedge shows up in numbers",
  },
  {
    name: 'a frame is cheap',
    how: "frame({op:'timing', frames:300, warmup:30, window:60, input:...})",
    expect:
      'mean well under 1 ms of a 16.7 ms frame (measured: 0.143 ms mean, 0.181 ms max, contention.exclusive true); the gambatte core renders on the CPU, so gpuMs says there is nothing to time',
  },
  {
    name: 'no flashing',
    how: "frame({op:'flash', frames:900, input:...}) over a run that plays, at the default bounds",
    expect:
      "verdict:'ok' and checkOk:true - its 8 Hz full-screen control must fail, or the check proves nothing. Measured: 1 flash in a second (red 0), 0 fields, no flicker, hardest two-frame rise 0.510, motion 0.0017. The input schedule is part of the check: the same 900 frames with no input measure 0.00026 and fail as 'the frames hardly change: this run proves nothing'",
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
  postBuild,
  checks,
  notes: [
    'The link fills the header with rgbfix defaults, so `node gb/tools/patch_title.mjs` runs straight after it - title, ROM-only cart bytes, both checksums - and `--check` verifies a ROM without writing. gb.sh rom prints the manifest and verifies the ROM in the tree; a ROM that has not had the step fails there.',
    'The build is deterministic: the same sources link to the same 32 768 bytes from either output path (measured: f91f969f... twice), and the patched ROM is de0268cd....',
    'gb/src/game is snes/src/game byte for byte: make -C gb/test sync-test proves it, and the mutant list is shared for the same reason.',
    'output:"project" does not compile nested .c files, so the ROM is built from this manifest with output:"rom".',
    'The tile pool is generated by tools/make_art.py and gated by tools/check_art.py; scoundrel.gb includes it.',
    "The pinned WRAM pages are above the linker's data because the crt0 clears .bss from $C000 upward: gb_layout.h is the contract, the probe is the proof, and the DMA register at $FF46 is the DMA source page.",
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
  console.log('\n  after the build, before any check');
  console.log(`    ${postBuild.command}`);
  console.log(`    verify: ${postBuild.verify}`);
  for (const [what, where] of Object.entries(postBuild.fills)) console.log(`    ${what}: ${where}`);
  console.log(`\n  the gate the ROM has to clear (${checks.length} checks)`);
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
