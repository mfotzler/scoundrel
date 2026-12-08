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
 *  and every expected number is a measurement off the ROM in the tree, not a claim from a comment.
 *  A check whose `expect` is not met is written as it is: `FAILING`, with the numbers that failed.
 *  The last time this file described a cartridge it did not have, the layout was 1 KB of map page
 *  sitting inside the linker's `.bss` and the game played an undealt state, and the prose did not
 *  notice - so the measurements below are dated by what they say.
 *
 *  Two of these read the **layout probe** at $D100 (gb_layout.h, filled by the cartridge at boot,
 *  zeroed there first because a pinned page is outside the crt0's clear). It exists because the
 *  addresses in a comment are a claim: the probe reports the sizes the compiler built, every field's
 *  offset, the address each pinned object really got, the frame's LY and STAT meters, and the state's
 *  numbers as the program itself reads them. The last of those is the only channel the state has:
 *  the core will not read the state's page back (check "what the core will not read back").
 *
 *  The screenshots are read by `node gb/tools/screen_text.mjs`, which matches every 8x8 cell of a
 *  frame against assets/art.h and prints the screen as 18 rows of 20 characters. `verified:true` is
 *  true of a screen whose letters are missing, and of a screen whose numbers run off the edge. */
const checks = [
  {
    name: 'the cartridge header is a real cartridge header',
    how: 'the postBuild verify: `node gb/tools/patch_title.mjs --check`',
    expect:
      'title SCOUNDREL at $0134, the Nintendo logo at $0104, $0143 0x00 (DMG only), $0147 0x00 (ROM only), $0148 0x00 (32 KB), $0149 0x00 (no RAM), the header checksum at $014D 0x04 and the global checksum at $014E/$014F both true. Measured on the linked binary before the step: the title $FF-padded, $0147 0x03, $0149 0x02, and --check fails it on both counts',
  },
  {
    name: 'the build is the build twice',
    how: 'build to two output paths and compare, with no patch step',
    expect:
      'the linked bytes are identical from either path - measured 033791c1b7725b3f... for both, 32 768 bytes; the patched ROM in the tree is 83d6fff006aaedf0...',
  },
  {
    name: 'the cartridge reports its own layout, and it is the documented one',
    how: "memory({op:'read', region:'system_ram', offset:0x1100, length:239}) - PROBE_RAM $D100",
    expect:
      'magic 0x5C4B; sizeof(game_state_t) 75; sizeof(game_status_t) 1; the offsets 0,1,2,15,16,20,21,65,66,67,69,70,71,74; and the addresses the code computes: probe $D100, screen_map_tiles $D200, staged_oam $D000, game $C171 (the linker keeps it: the state is not pinned, and an annotated pair gives the modules two objects). The page is zeroed at boot by `probe_clear`, because a pinned page is outside the crt0 clear: measured, the counters the frame loop increments accumulated out of WRAM fill and reported 32 767 and 65 535 for a run that dropped nothing',
  },
  {
    name: 'the map the PPU is drawing is the map the screens staged',
    how: "memory({op:'read', region:'gb_vram', offset:0x1c00, length:576}) against memory({op:'read', region:'system_ram', offset:0x1200, length:576}), at a settled screen and mid-stream",
    expect:
      '0 cells of difference once the frames have settled - at the title, in the room, after 200 presses, and after 400 idle frames. Mid-stream the difference is the rows on their way: measured 17 and 77 cells at the marks of a scripted run, and 0 by the time the run settles. Before the row budget was 1, the same comparison measured 47 to 284 cells of a settled screen the PPU was not drawing - and the screenshots showed "S OU DR L"',
  },
  {
    name: 'every map write lands in the blanking the hardware honours',
    how: "the probe's $D100+202..: map_start_ly, map_end_ly, map_end_mode, dma_mode, map_dropped, dma_illegal, map_requeued; then 400 idle frames and read again",
    expect:
      'map_start_ly 146, map_end_ly 151, map_end_mode 1 (vblank: writes are honoured), dma_mode 1, and over 400 idle frames all three counters grow by 0 - measured dropped 0, requeued 0, dma_illegal 0, paints 0. A write that reaches mode 2 (the PPU finding pixels) or 3 (transferring them) is discarded, not delayed, and no other check in the build can tell: the byte is gone from the screen and present in the staged map',
  },
  {
    name: 'the row budget is the measured window, not a guess',
    how: 'ROWS_PER_FLUSH in src/ui/gb/screen.h; the host suite asserts a frame writes at most that many map bytes; the probe says what a row costs in scanlines',
    expect:
      '1 row. The window is 10 scanlines (LY 144..153): arriving 2, the sprite DMA 1, a 20-byte row 7 - measured in `row_ly` and `map_end_ly`. The same row in SDCC C costs 228 cycles a byte, the whole window, so the copy is assembly (`vram_copy_row_asm`: 42 cycles a byte). Two rows was the earlier budget, and it put the second row in mode 2',
  },
  {
    name: 'the OAM DMA reads the page the port pins',
    how: "memory({op:'read', region:'gb_io', offset:0x46}) - the DMA register - against the probe's oam_src_addr",
    expect:
      "0xD0, the page staged_oam is pinned on ($D000), and the probe agrees. The runtime's shadow at $C100 is an absolute object with SDCC's .bss allocated across the page, so copying 160 sprite bytes into it wrote over the linker's variables - the screens' 'a snapshot exists' flag among them - and every frame repainted the whole screen. The DMA runs first inside the window, straight from the screens' own buffer: a 160-byte copy through a generic pointer costs about the whole window by itself",
  },
  {
    name: 'the cursor is four sprites, in OAM and on screen',
    how: "memory({op:'read', region:'gb_oam', offset:0, length:16})",
    expect:
      'the four corners: y 56 and 88, x 8 and 40, tiles 12, 13, 14, 15, attribute 0 - the tiles are the corners in assets/art.h, and all four are below 128, which is what check_art.py proves',
  },
  {
    name: 'the screen spells itself out',
    how: "frame({op:'screenshot', path:build/x.png}) at a settled screen, then `node gb/tools/screen_text.mjs --expect TEXT build/x.png`",
    expect:
      'every 8x8 cell of the frame matches an art tile, so the decoder prints text with no unmatched cells. The title says SCOUNDREL, A CARD CRAWL, SEED 12345, HEARTS HEAL, DIAMONDS ARM YOU, PRESS START; the room says HEALTH, WEAPON, POTION, ENGAGED, A ENGAGE B AVOID, SEL WEAPON START NEW, and draws the card faces (corners 12..15, rank and suit glyphs). This is the gate that sees a missing glyph: frame({op:"verify"}) is true for that screen (four colours, thousands of non-dominant pixels), the tiles in VRAM read back correctly, and the staged map reads back perfectly',
  },
  {
    name: 'no line runs off the screen',
    how: "the probe's widest (offset 46) - the widest line the screens were ever asked to draw - and test_ui.c's `test_no_line_asks_for_more_columns_than_there_are`",
    expect:
      '20 columns, the screen. Measured on the current ROM: 23 - the HUD asking for `HEALTH 201/20 DECK 255`, which is the state below talking, and the last three columns are simply not drawn. The host suite asserts the same bound on the mock, where a corrupt state cannot be produced',
  },
  {
    name: 'the state the cartridge plays is the state the engine dealt',
    how: "the probe's state_health, state_deck_length, state_room_length, state_deck_sum, state_status, state_attached, state_engaged ($D100+223..238), published by play.c through the pointer the screens draw from, after START",
    expect:
      'health 20, deck_length 40, room_length 4, deck_sum 946 (0+1+...+43, a dealt deck), status 0, attached 0, engaged 0 - what the rules say a dealt game is, and what the host suite prints for the same code and seed (`HEALTH 20/20 DECK 40`).',
    status:
      'FAILING. Measured: health 201, deck_length 255, room_length 255, deck_sum 60 890 (44 bytes of 0xFF), status 255, attached 255, engaged 255 - an undealt page, and the decoded screenshot agrees: `HEALTH 201/20 DECK 2`, `TAKEN 255`. No write reaches the page $C171 the probe publishes for `game` (a write breakpoint over 80 frames from a START press finds nothing), while the START press demonstrably runs `new_game()` (state_seed changes per press: 18 594, 1 297, 47 453). The bytes read as code-page values (0xC9 = `ret`, 0xFF padding) and never change, which is what a pointer aimed at ROM looks like. The engine predicates - one pointer argument - answer the buttons on the cartridge; `create_game(game_state_t *g, uint32_t seed)` is the one entry point with a pointer and a 32-bit argument, and it is the one whose effect never arrives. Card and state identity are asserted on the host suite, never from a WRAM read',
  },
  {
    name: 'an idle frame paints nothing',
    how: "read the probe's paints (offset 48) and idle_frames (50), step 400 frames with no input, read again",
    expect:
      'idle_frames grows by the passes and paints does not move at all (measured: 400 passes, 400 idle frames, 0 paints, map_flush_bytes 0). The core reads the map mirror as rows in flight, so VRAM byte counts cannot answer this; the cartridge has to say',
  },
  {
    name: 'a long run does not wedge',
    how: "input({op:'set'}) presses over 200 presses with a 10-frame hold - the emulator takes 7 to 10 frames to deliver an edge, and a 3-frame hold measures a game that answers nothing - then frame({op:'verify'}), and read the probe's counters",
    expect:
      'verified:true at the title and in the room; the frame counter advancing all the way (measured 1 280 frames and 94 paints over 200 presses, 3 373 frames with the counter alive through 3 000 frames of held input); the message line changing - the decoded screens say YOU CANNOT DO THAT, TOO LATE TO AVOID - a ROM that stops answering its input stops its counter, which is how a wedge shows up in numbers. The end screen is not reached by this run, so this check does not claim it; the end screen wording is pinned by the host suite',
  },
  {
    name: 'what the core will not read back, written down so no check leans on it',
    how: "memory({op:'read', region:'system_ram', offset:0x171, length:75}) - the page the probe publishes for `game` - and compare with the probe's own numbers",
    expect:
      'the page reads as fill (0x00/0xFF) with stable out-of-range card ids, while the probe, read from inside the program, reports the numbers the screens draw. So the state is read from the probe (`state_*`, published by play.c through the pointer the screens draw from) and never out of WRAM. The pinned pages do read back truthfully: the probe at $D100, the staged map at $D200 (equal to VRAM cell for cell), the sprite page at $D000. Two more measured quirks: a map-page read taken mid-stream shows the rows on their way (17 to 77 cells), and a write-breakpoint search steps the emulator, so a press has to be held into the window it steps',
  },
  {
    name: 'a frame is cheap',
    how: "frame({op:'timing', frames:300, warmup:30, window:60, input:...})",
    expect:
      'mean well under 1 ms of a 16.7 ms frame (measured on the current ROM: 0.129 ms min, 0.163 ms mean, 0.166 ms p50, 0.179 ms p95, 0.203 ms p99, 0.445 ms max, contention.exclusive true); the gambatte core renders on the CPU, so gpuMs says there is nothing to time',
  },
  {
    name: 'no flashing',
    how: "frame({op:'flash', frames:900, input:..., flash:{minMotion:0.00005}}) over a run that plays - the bound is stated because one row a frame changes the picture slowly, and the default 0.0005 measures a nearly still screen as 'this run proves nothing'",
    expect:
      "verdict:'ok' and checkOk:true - its 8 Hz full-screen control must fail, or the check proves nothing. Measured: 0 flashes in a second (red 0), 0 fields, no flicker, hardest two-frame rise 0.095, motion 0.00011. The input schedule is part of the check: the same 900 frames with nobody touching the pad measure 0.0001 and fail as 'the frames hardly change'",
  },
];

/* The emulator checks are run by hand, through romdev, because the emulator is an MCP session and
   not a host process: `./gb/tools/gb.sh rom` prints this file, `gb/tools/gb.sh shot` decodes a
   screenshot, and the numbers above are what the last run of that sequence measured on the ROM in
   the tree. `status: 'FAILING'` is a measurement, not a wish: the check stays in the list so the
   next run of the gate meets it. */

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
    'The build is deterministic: the same sources link to the same 32 768 bytes from either output path (measured: 033791c1b7725b3f... twice, unpatched), and the patched ROM in the tree is 83d6fff006aaedf0.... The header size byte $0148 is 0x00: 32 KB, the whole image.',
    'gb/src/game is snes/src/game byte for byte: make -C gb/test sync-test proves it, and the mutant list is shared for the same reason. The build pre-flight lint reports C89 mid-block declarations in src/game - warnings, not errors: the engine is copied from the SNES port and is not edited here, and sdcc reports its own line numbers off by one, so the lint `file`/`line` for src/game are advisory.',
    'output:"project" does not compile nested .c files, so the ROM is built from this manifest with output:"rom".',
    'The tile pool is generated by tools/make_art.py and gated by tools/check_art.py; scoundrel.gb includes it. Measured: 114 of 256 tiles with ink, every string-literal character glyphable, every sprite tile below 128.',
    "The pinned WRAM pages - staged_oam $D000, the probe $D100, the staged map $D200 - are above the linker's data because the .bss runs from $C171 to about $C9FF and the crt0 clears it at boot: gb_layout.h is the contract, the probe is the proof, and the DMA register at $FF46 reads $D0. The state is not pinned (an annotated __at pair gives the modules two objects, measured) and the probe publishes its numbers.",
    "The frame's VRAM traffic is a cycle budget, not a look: writes are honoured in STAT mode 0/1 and discarded in mode 2/3, and the window is 10 scanlines. One map row a frame (7 scanlines, in assembly) plus the DMA (1) plus arriving (2) is 10; the LY/STAT meters in the probe and the 0-cells map comparison are the gate.",
    'The screenshots are read as text by tools/screen_text.mjs, which matches every 8x8 cell against assets/art.h. It is the check that sees a missing glyph and a number running off the edge: verified:true, a perfect staged map and correct tiles in VRAM are all true of a screen with holes in it.',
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
  for (const c of checks) {
    console.log(`    ${c.name}\n      ${c.how}\n      expect: ${c.expect}`);
    if (c.status) console.log(`      ${c.status}`);
  }
  console.log('');
  for (const n of manifest.notes) console.log(`  · ${n}`);
  if (missing.length) {
    console.log('\n  MISSING from the tree:');
    for (const m of missing) console.log(`    ${m}`);
    process.exit(1);
  }
  console.log('\n  every source, header and crt0 the manifest names is present.');
}
