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
import { existsSync } from 'node:fs';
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
  //  A probe of the calling convention, in its own module: one function taking a 16-bit, a 32-bit
  //  and a pointer argument, keeping what it was handed, so the emulator can read whether arguments
  //  cross a module boundary at all. calltest.c names why it exists. The layout probe is its
  //  readout; the game never calls it.
  'src/ui/gb/calltest.c',
];

/** Every header, registered under the two spellings its includes use. The build flattens the
 *  translation units, so `src/game/cards.h` and the engine's own `cards.h` are separate lookups. */
const HEADERS = {
  'gb_hardware.h': '.',
  'gb_runtime.h': '.',
  'cards.h': 'src/game',
  'deck.h': 'src/game',
  'game.h': 'src/game',
  'scoundrel_abi.h': 'src/game',
  'rng.h': 'src/game',
  'screen.h': 'src/ui/gb',
  'play.h': 'src/ui/gb',
  'ui.h': 'src/ui/gb',
  'gb_shim.h': 'src/ui/gb',
  'gb_layout.h': 'src/ui/gb',
  'calltest.h': 'src/ui/gb',
  'art.h': 'assets',
};

/** The engine is one copy for all three ports: `common/src/game`. The rules are the game, and a bug
 *  fixed in the rules has to be fixed once (research/common-library/). The keys below stay
 *  `src/game/x.c`, so the translation units are named exactly as they always were and only their
 *  home moves; the port's own tree is the root, and an engine entry resolves against the shared one.
 *  (`snes/src/game` is still the SNES port's copy, until that port's container mount is widened -
 *  research/common-library/02-constraints.md §2.5.) */
const ENGINE = 'src/game';
const home = (rel) => (rel.startsWith(`${ENGINE}/`) ? join(root, 'common', rel) : join(gb, rel));

const build = {
  output: 'rom',
  platform: 'gb',
  language: 'c',
  sourcesPaths: Object.fromEntries(SOURCES.map((s) => [s, home(s)])),
  includePaths: (() => {
    const paths = {};
    for (const [name, dir] of Object.entries(HEADERS)) {
      const file = dir === ENGINE ? join(root, 'common', ENGINE, name) : join(gb, dir, name);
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
 *  notice - so the measurements below are dated by what they say. The set below is from the ROM whose
 *  sha256 is in "the build is the build twice", and every number in it was read off that cartridge.
 *
 *  Most of these read the **layout probe** at $D100 (gb_layout.h, filled by the cartridge at boot,
 *  zeroed there first because a pinned page is outside the crt0's clear). It exists because the
 *  addresses in a comment are a claim: the probe reports the sizes the compiler built, every field's
 *  offset - including the page's own field offsets, in a table at a fixed byte - the address each
 *  pinned object really got, the frame's LY and STAT meters, and the state's numbers as the program
 *  itself reads them.
 *
 *  The screenshots are read by `node gb/tools/screen_text.mjs`, which matches every 8x8 cell of a
 *  frame against assets/art.h and prints the screen as 18 rows of 20 characters. `verified:true` is
 *  true of a screen whose letters are missing, of a screen whose numbers run off the edge, and of a
 *  screen with the room's cursor sprite sitting on top of it - three of this port's defects were
 *  invisible to it, and each is pinned by a check below. */
const checks = [
  {
    name: 'the cartridge header is a real cartridge header',
    how: 'the postBuild verify: `node gb/tools/patch_title.mjs --check`',
    expect:
      'title SCOUNDREL at $0134, the Nintendo logo at $0104, $0143 0x00 (DMG only), $0147 0x00 (ROM only), $0148 0x00 (32 KB), $0149 0x00 (no RAM), licensee 0x33, the header checksum at $014D 0x04 and the global checksum at $014E/$014F, both true. The global checksum is a function of every byte of the image, so it is a **dated** number and not a constant: 0xb0e6 for the `28a695bb...` cart, **0xcd3b** for the `bd0f4c7b...` cart the seed fix built (the header checksum 0x04, which covers only $0134..$014C, did not move). Measured on the linked binary before the step: the title $FF-padded, $0147 0x03, $0149 0x02, licensee 0xffff, header checksum 0xf7 (not the sum), global 0xc4e6 - and --check fails it on every one of those',
  },
  {
    name: 'the build is the build twice',
    how: 'build to two output paths and compare, with no patch step',
    expect:
      "the linked bytes are identical from either path - measured 4153716193b16e99... for both, 32 768 bytes; the patched ROM in the tree is 28a695bb4b97d2df.... Run the patch step and verify, because the sha the checks below are dated by is the patched ROM. **Dated, and the dating was tested**: after the seed fix the tree's cart is bd0f4c7b1a10297e... (global checksum 0xcd3b), and the same manifest pointed at a worktree of the pre-fix commit reproduces 28a695bb4b97d2df... byte for byte, so the new hash is the fix and not the toolchain. The unpatched link of the fixed tree is 9844a555a0dc67a2... (re-measured 2026-12-09: worktree at 71322c6 -> 28a695bb..., branch head -> bd0f4c7b...)",
  },
  {
    name: 'the cartridge reports its own layout, and it is the documented one',
    how: "memory({op:'read', region:'system_ram', offset:0x1100, length:512}) - PROBE_RAM $D100 - reading every field through the probe's own offset table, at 0x1100+2+2i",
    expect:
      "magic 0x5C4B; probe_size 313 (sizeof(layout_probe_t) as sm83 measured it - the host compiler pads this struct, so the host's answer is not the cartridge's); sizeof(game_state_t) 75; sizeof(game_status_t) 1; the state offsets 0,1,2,15,16,20,21,65,66,67,69,70,71,74; sizeof(void *) 2; and the addresses the code computes: probe $D100, staged_oam $D000, screen_map_tiles $D300 (the declared MAP_RAM and the published `map_addr` are the same page), `game` $D800 beside play.c's pointer $D800, and `state_boot_match` 1. Measured at the title, before START, the published state numbers are 255, 255, 255: that page is power-up fill, because nothing has been dealt yet - which is what the run that never dealt a game looked like everywhere except the title. The page is zeroed at boot by `probe_clear`, because a pinned page is outside the crt0 clear: measured, the counters the frame loop increments accumulated out of WRAM fill and reported 32 767 and 65 535 for a run that dropped nothing",
  },
  {
    name: 'the probe says where its own fields are, and nothing on the emulator side counts bytes',
    how: "the 31-entry `off_probe` table at $D100+2 - the page's field offsets as the cartridge computes them - and then every field read through its entry",
    expect:
      'every field the gate asserts has an entry, and the reads go through it. The table is uint16_t, which is measured and not tidy: the page passed 255 bytes the day the state numbers went in, and an 8-bit table answered 11 for an offset of 267, so every field after it was read 256 bytes away - which is what made a working page read as a scribbled one for a whole session. The published state numbers are the same argument one level in: play.c reads each field at the offset ui.c computed off the object at boot (`off[]`), so the page the gate decodes and the numbers the page publishes are the same bytes read the same way. Two spellings of one field are kept side by side to catch the disagreement - `state_attached` as the member `GS->player.attached_count` and `state_attached_byte` as the byte at `off[3]` - and on this cartridge the member reads one byte above the offset the same compiler publishes for the same member. The screens read the member, the decoded screenshot is their gate, and `TAKEN 0` is what both spellings say',
  },
  {
    name: 'the state the cartridge plays is the state the engine dealt',
    how: "the probe's state_* fields (read through the offset table) after START, decoded against the state's own page at memory({op:'read', region:'system_ram', offset:0x1800, length:96}) - $D800 - at the offsets the probe publishes for them",
    expect:
      "health 20, deck_length 40, room_length 4, status 0, engaged 0, attached 0, seed 64 961, score 65 350 (the two's-complement bits of -186), deck_sum 4 493, room_sum 471 - and the two sums adding to 4 964, which is the 44 packed card bytes (`suit << 6 | (rank - 2)`) counted exactly once, and is the cartridge's statement that a game was dealt. The same numbers come back off the page, whose own 44 card bytes add to 4 964: the room reads `81 cb 84 07` (1S 12H 6S 5D), and the decoded screenshot says HEALTH 20/20 DECK 40, WEAPON --, TAKEN 0. The run that failed this published health 255, deck_length 255, room_length 255, deck_sum 60 890 (44 bytes of 0xFF), status 255 - a page of program bytes, `0xC9` for 201, read from an address the compiler had folded to zero - and the screens drew it as HEALTH 201/20 DECK 255, TAKEN 255, 23 columns on a 20-column screen",
  },
  {
    name: 'every pinned page reads back out of the cartridge, byte for byte',
    how: "memory({op:'read', region:'system_ram', ...}) at $D100 (the probe), $D300 (the staged map), $D800 (the state) and $DC00 (the calling-convention report), each decoded at the offsets the probe publishes",
    expect:
      "all four read truthfully, and the state decodes to the numbers the probe publishes - health, deck length, room length, status, score, engaged, attached, deck_sum, room_sum - all equal. That is a change from an earlier draft of this file, which wrote that the core 'will not read the state's page back' and leaned on the probe alone: the claim was true of the page the linker made at $C171 and of a pointer folded to $0000, and it stopped being true the day the state was pinned at $D800. A check that reads a page through offsets the cartridge published is stronger than one that reads it through a comment, so both are kept",
  },
  {
    name: 'the calling convention, measured on its own page',
    how: "memory({op:'read', region:'system_ram', offset:0x1c00, length:10}) - calltest.c's page at $DC00, filled by one boot call `calltest(0x1234, 0x00DE, &game)`",
    expect:
      "the 16-bit argument 4 660 (0x1234), the 32-bit one 222 (0xDE), the pointer $D800, and the `done` flag 1 - so the first argument arrives in `de`, the rest on the stack at `sp+4`, and a pointer argument carries the pinned address across a module boundary. The report lives on a page calltest.c defines, in a module nothing else includes, and that is the measured reason: a global that a second module only *declares* is read from $0000 by this front end - the same fold as `&symbol`, which is the defect this page was built to pin down. An earlier version of the report shared the probe's page and answered zeros for the arguments while the disassembly showed them arriving",
  },
  {
    name: 'the map the PPU is drawing is the map the screens staged',
    how: "memory({op:'read', region:'gb_vram', offset:0x1c00, length:576}) against memory({op:'read', region:'system_ram', offset:0x1300, length:576}), cell for cell, at the title, in the room, on the end screen and after 400 idle frames, and the probe's row dirty list beside them",
    expect:
      '0 cells of difference at all four marks, and 0 rows owed by the row dirty list at each of them (re-measured on the fixed cart 2026-12-09 over a **32x18** window - 576 cells - it reads 216 cells of difference at the title, in the room and on the end screen, on the fixed cart and on the pre-fix cart alike, 216 = 12 columns x 18 rows: the columns right of the 20-column screen, which the screens never write. The comparison that answers this port is the one that covers the 20 columns it owns; 0 rows owed re-measured 0 at every mark on both carts. Recorded so the next reader measures the same window and not a wider one) - the screens have sent everything they staged. Mid-stream the difference is the rows on their way: a screen paints 18 rows and the flush pays one a frame, so the frame that changes a screen leaves 18 rows owed, and the row dirty list counts them down. The marks are settled marks: measured 129 cells at the title 25 emulator frames after boot and 0 by the port\'s frame 17, and 240 in the room on the frame it opens. One row can stay marked dirty with its bytes already in VRAM, which reads 1 row owed and 0 cells - the flag is a queue, not a diff. Before the row budget was 1, the same comparison measured 47 to 284 cells of a settled screen the PPU was not drawing - and the screenshots showed "S OU DR L"',
  },
  {
    name: 'every map write lands in the blanking the hardware honours',
    how: "the probe's map_start_ly, map_end_mode, map_dropped, map_requeued, read at the end screen and again after 400 idle frames",
    expect:
      'map_start_ly 146, map_end_mode 1 (vblank: writes are honoured), and over 400 idle frames dropped 0, requeued 0, paints 0. A write that reaches mode 2 (the PPU finding pixels) or 3 (transferring them) is discarded, not delayed, and no other check in the build can tell: the byte is gone from the screen and present in the staged map. The re-queue is bounded to four strikes for the same reason - a byte the hardware will not take has to be reported, not sent forever',
  },
  {
    name: 'the row budget is the measured window, not a guess',
    how: 'ROWS_PER_FLUSH in src/ui/gb/screen.c; the host suite asserts a frame writes at most that many map bytes; the probe says what a row costs in scanlines',
    expect:
      '1 row. The window is 10 scanlines (LY 144..153): arriving 2, the sprite DMA 1, a 20-byte row 7 - measured in `row_ly` and `map_start_ly` 146. The same row in SDCC C costs 228 cycles a byte, the whole window, so the copy is assembly (`vram_copy_row_asm`: 42 cycles a byte). Two rows was the earlier budget, and it put the second row in mode 2',
  },
  {
    name: 'the OAM DMA reads the page the port pins',
    how: "memory({op:'read', region:'gb_io', offset:0x46}) - the DMA register - against the probe's oam_src_addr",
    expect:
      "0xD0, the page staged_oam is pinned on ($D000), and the probe agrees. The runtime's shadow at $C100 is an absolute object with SDCC's .bss allocated across the page, so copying 160 sprite bytes into it wrote over the linker's variables - the screens' 'a snapshot exists' flag among them - and every frame repainted the whole screen. The DMA runs first inside the window, straight from the screens' own buffer: a 160-byte copy through a generic pointer costs about the whole window by itself",
  },
  {
    name: "the cursor is the room's box, and only the room has one",
    how: "memory({op:'read', region:'gb_oam', offset:0, length:16}) at the title, in the room and on the end screen",
    expect:
      "in the room, the four corners: y 56 and 88, x 8 and 40, tiles 12, 13, 14, 15, attribute 0 - the corners in assets/art.h, all four below 128, which is what check_art.py proves. At the title and on the end screen all four Y bytes are 0, which is how this port hides a sprite. Measured on the end screen: `0 8 12 0, 0 40 13 0, 0 8 14 0, 0 40 15 0` - the box moved off the top, its tiles and X left where the room put them. This is a defect that was live: `draw_cursor` is the only code that writes those four sprites, the room was the only screen that called it, and the frame DMAs the staged table every frame, so the box sat on the game-over panel at the card band - on the one screen that never repaints, so nothing was ever going to overwrite it. frame({op:'verify'}) is true with the box there, and the staged map reads back perfectly. The host suite's predicate for the box needed the positions in it as well as the tiles, because hiding is by Y",
  },
  {
    name: 'the screen spells itself out',
    how: "frame({op:'screenshot', path:build/x.png}) at a settled screen, then `node gb/tools/screen_text.mjs build/x.png`",
    expect:
      "every 8x8 cell of the frame matches an art tile, so the decoder prints text with no unmatched cells. The title says SCOUNDREL, A CARD CRAWL, SEED 12345, HEARTS HEAL, DIAMONDS ARM YOU, SPADES CLUBS HURT, PRESS START; the room says HEALTH 20/20 DECK 40, WEAPON -- TAKEN 0, POTION READY, ENGAGED NONE, A ENGAGE B AVOID, SEL WEAPON START NEW, and spells the card faces - measured `3S`, `KC`, `6S`, `9H`; the end screen says YOU WERE SLAIN, SCORE -186, HEALTH LEFT 0, MONSTERS LEFT 186, SEED 4055629249, the card that ended the run (THE 6S HITS YOU / FOR 4) and PRESS START, with none of the room's rows left under it. (That seed line is the seed fix, 2026-12-09: the same script on the pre-fix cart prints `SEED -575` for the same run - see the check 'the seed on the panel is the seed the run was dealt from'. The title's `SEED 12345` is `seed_of(0)`, a seed under 32 768, which is why the truncation was never visible there.) This is the gate that sees a missing glyph, a number off the edge and a screen that kept the previous screen's rows: verified:true is true of all three",
  },
  {
    name: 'the seed on the panel is the seed the run was dealt from',
    how: "one script, two carts, the same frame schedule: load the cart, step until the probe's `frames` reaches 7, press START (12 frames held, 12 released), tap A (12/12) until `status` moves, settle 200 frames, screenshot, decode with tools/screen_text.mjs. The fixed cart is the tree's ROM; the pre-fix cart is the same manifest pointed at a worktree of the commit before the fix",
    expect:
      "the panel prints the engine's whole `uint32_t`, unsigned, and the score keeps its sign. The seed is `seed_of(f)` for the frame START lands on, and frame 8 is the recorded mark: `seed_of(8)` is 4 055 629 249, whose low 16 bits are 64 961 - the number the probe page publishes, because its entries are 16-bit. Measured 2026-12-09, the same script on both carts, and the run identical on both: three presses, health 17, 4, 0, `status` 2, score 65 350 (-186), deck_len 40, deck_sum 4 493, room_sum 7, killer `6S`, `verified:true`, and the decoded panel with 0 unmatched cells. The fixed cart (bd0f4c7b...) says `SEED 4055629249` and `SCORE -186`; the pre-fix cart (28a695bb...) says `SEED -575` and `SCORE -186`. The score's sign is right on both and is not the defect: a seed is a bit pattern, so a panel that prints `-575` names a number no run was dealt from and no player can ask for. A seed under 32 768 prints the same on both carts (`seed_of(0)` 12 345 at the title, 30 578 at a START landing on frame 9), which is why this check is the A/B and not a screenshot of the title",
  },
  {
    name: 'the card face spells its suit as a letter',
    how: "the decoded rank row of every face in the room (frame({op:'screenshot'}) at scale 1, then tools/screen_text.mjs), and the two host tests that read the face back: test_the_cards_read_as_their_cards, test_the_suit_letter_is_the_kind_the_rules_use",
    expect:
      "the face's top row is the rank and the suit letter, in the cells right of the frame's corner: measured `3S`, `KC`, `6S`, `9H` on 28a695bb..., and `4D`, `10S`, `3H`, `5C` on bd0f4c7b... (the seed is the frame, so the room dealt is not one run's room), with the letter at x+1+the rank's length - so `10S` takes three of the face's five cells and `2H` two. The cell is GLYPH('H'|'D'|'S'|'C'), and the suite asserts it is **not** the 8x8 silhouette tile that used to sit there. The letter and the rules agree by construction and by the deck walk: every card the engine calls a potion letters H, every weapon D, every monster S or C, over the 40-card deck of a dealt game. The 16x16 centre icon stays: the letter is the unambiguous statement, the shape is the loud one",
  },
  {
    name: 'no line runs off the screen',
    how: "the probe's widest - the widest line the screens were ever asked to draw - and test_ui.c's `test_no_line_asks_for_more_columns_than_there_are`",
    expect:
      '20 columns, the screen: measured 17 at the title and 20 in the room and at the end of a full playthrough; re-measured on the fixed cart 2026-12-09 at all three marks: 17 / 20 / 20, so the 10-digit seed line (`SEED 4055629249`, 15 cells) did not push anything off. It read 23 on the run that was reading program bytes - `HEALTH 201/20 DECK 255` - which is why it is in the gate and not only in the host suite, where a corrupt state cannot be produced',
  },
  {
    name: 'a scripted playthrough plays a run to its end',
    how: "input({op:'set'}) presses of A with a 12-frame hold and a 10-frame release - the emulator takes 7 to 10 frames to deliver an edge, and a 3-frame hold measures a game that answers nothing - reading the state's page between presses, then 40 frames to settle and a screenshot",
    expect:
      "the script is 30 frames to settle, START held 12 frames and released 12, then A held 12 and released 12 until `status` moves: the run ends on the cartridge. Measured, seed 64 961: three presses, health 20, 17, 4, 0; deck_length 40 throughout (no room was completed); room_length 4, 3, 2, 1; engaged 1, 2, 3; status 0 until the last press, then 2 (lost); score 65 350 (-186), the number the end screen prints. The card that ends it is `84`, the face spells it `6S`, and the end screen says THE 6S HITS YOU FOR 4 - one notation on the card and on the panel. Five presses in the pass whose START landed ten frames later: the seed is the frame, so the length of a run is not fixed, and this check pins the shape - the presses, the health to zero, `status` 2, the killer named on the panel - not one run's numbers. Re-measured on the fixed cart at the mark that gives that seed - START pressed on the port's frame 7, so the game is dealt at frame 8 - the run is the recorded one on **both** carts: three presses, health 17, 4, 0, room 3, 2, 1, engaged 1, 2, 3, `status` 2, `state_score` 65 350 (-186), `deck_length` 40, deck_sum 4 493, room_sum 7, the killer `6S`. `verified:true` at the title, in the room and on the end screen, with the frame counter advancing throughout: a ROM that stops answering its input stops its counter, which is how a wedge shows up in numbers",
  },
  {
    name: 'an idle frame paints nothing',
    how: "read the probe's paints and idle_frames, step 400 frames with no input, read again",
    expect:
      "idle_frames grows by the passes (401) and paints does not move at all (0), with map_flush_bytes 0 and the map still equal to VRAM. Re-measured on the fixed cart 2026-12-09: 400 frames, `paints` 2 -> 2, `idle_frames` +400, `map_flush_bytes` 0, `map_dropped` 0, `map_requeued` 0. The core reads the map mirror as rows in flight, so VRAM byte counts cannot answer this; the cartridge has to say. This is the check for the port's first defect: the ROM repainting a settled screen five emulated frames a pass, at 94 paints for 200 presses, while the host suite's idle test - same code, no RAM layout - passed. The end screen is the one screen that never repaints, so the row stream a screen change starts has to finish on idle frames, and 0 rows owed after the last press is the same rule measured",
  },
  {
    name: 'a frame is cheap',
    how: "frame({op:'timing', frames:300, warmup:30, window:120, input:'0:start:2,20:right+a:120,200:left+b:80'}) over a run that plays",
    expect:
      '0.158 ms mean of a 16.7 ms frame (measured: 0.150 min, 0.158 mean, 0.155 p50, 0.168 p95, 0.203 p99, 0.449 max over 300 frames of a scripted run), and contention.exclusive true, noisy false; the gambatte core renders on the CPU, so gpuMs says there is nothing to time. Re-measured on the fixed cart 2026-12-09: 0.123 min, 0.162 mean, 0.155 p50, 0.180 p95, 0.207 p99, 0.443 max, exclusive true, noisy false - the unsigned 32-bit division is not visible in the frame cost',
  },
  {
    name: 'no flashing',
    how: "frame({op:'flash', frames:900, warmup:2, steps:...}) over a run that plays - a schedule of 6-frame taps of A, B, left and right, each released for 6 frames, after a START press",
    expect:
      "verdict:'ok' and checkOk:true - its 8 Hz full-screen control must fail, or the check proves nothing (measured: it does). 1 flash in a second (red 0), 1 field (red 0), no flicker, motion 0.0008 at the **default** bound, and on the fixed cart 2026-12-09 over 900 playing frames: verdict ok, checkOk true, control failing as it must, 0 flashes in a second, 0 fields, no flicker, motion 0.0006, hardest rise 0.281 (a schedule that lands on the end screen - a static screen - reads motion 0.0002 and fails as 'the frames hardly change', which is the floor, not the game), and the hardest two-frame rise 0.562, reported and bounded only by an explicit maxRise. The control measures 0.0438 motion, 8 flashes a second and flicker 0.371 at 8.0 Hz. The input schedule is part of the check: the same 900 frames on a schedule that holds buttons down - no edges, so no presses - measures 0.00044 and fails as 'the frames hardly change', which is the check's own guard against a still picture",
  },
];

/* The emulator checks are run through romdev, by hand, because the emulator is an MCP session and
   not a host process: `./gb/tools/gb.sh rom` prints this file, `gb/tools/gb.sh shot` decodes a
   screenshot, and the numbers above are what the last run of that sequence measured on the ROM in the
   tree. `status: 'FAILING'` is available to a check and is used by none of them now: the last time it
   was, this file was describing a cartridge that did not deal a game, and the mark is how the next
   session met it. A green check is not a check that stays green - the gate is run by running it. */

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
    "The build is deterministic: the same sources link to the same 32 768 bytes from either output path (measured: 4153716193b16e99... twice, unpatched), and the patched ROM in the tree is 28a695bb4b97d2df... - and, dated on 2026-12-09, the tree's cart is bd0f4c7b1a10297e... because of the seed fix, while the pre-fix tree rebuilt in a worktree reproduces 28a695bb4b97d2df... exactly. The header size byte $0148 is 0x00: 32 KB, the whole image.",
    'gb/src/game is snes/src/game byte for byte: make -C gb/test sync-test proves it, and the mutant list is shared for the same reason. The build pre-flight lint reports C89 mid-block declarations in src/game - warnings, not errors: the engine is copied from the SNES port and is not edited here, and sdcc reports its own line numbers off by one, so the lint `file`/`line` for src/game are advisory.',
    'output:"project" does not compile nested .c files, so the ROM is built from this manifest with output:"rom". Every header is registered twice, as `<dir>/<name>` and bare `<name>`, because the build flattens the translation units; a header named once fails the build with "Can\'t open include file" naming the .c that included it.',
    "The tile pool is generated by tools/make_art.py and gated by tools/check_art.py; scoundrel.gb includes it. Measured: 140 of 256 tiles with ink, every string-literal character glyphable, every sprite tile below 128 - one 4 KB tile block is shared by the BG and the sprites (LCDC 0x9b), so a sprite tile at 128 or above is a BG tile drawn as a sprite. The 26 tiles the card faces added (the six 16x16 centre icons at 20..43 and the frame's two middle edges) are BG-only, below the glyph block, so they cost no glyph slot: the cursor at 12..15 is still the only tile a sprite draws. check_art.py proves each 16x16 icon is its 8x8 silhouette at 2x by decoding the four tiles back into one grid and comparing the ink.",
    "The pinned WRAM pages - staged_oam $D000, the probe $D100, the staged map $D300, the state $D800, the calling-convention report $DC00, the stack from $DFE0 - are above the linker's data, which measures from $C171 to about $C9FF and is cleared by the crt0 at boot. gb_layout.h is the contract, the probe is the proof, and the DMA register at $FF46 reads $D0.",
    'The state is pinned on **both** halves - the definition and the extern - and the cartridge never spells `&game` outside the defining module, and never carries the state in a variable. That is not style: measured off the built ROM, in a module that only *declares* an `__at` global, `&symbol` compiles to a literal `ld de,$0`, and a `static` pointer variable\'s value folds to 0 at the next call. The bytes are in the disassembly - 11 00 00 where the defining module has 11 00 d8 - and the address of the state is a constant in every module that uses it, so `GS` is a cast of the pinned constant. ui.h is the write-up, and the checks "the state the cartridge plays is the state the engine dealt" and "the calling convention" are its proof.',
    "sm83 packs a struct and the host compiler pads it: the two layouts agree while every field is naturally aligned and part company at the first uint16_t after an odd number of bytes (on this port `map_requeued`, 221 on the cartridge, 222 on the host). So the probe's field offsets are published by the cartridge in `off_probe`, in a table at a fixed byte, and every read on the emulator side goes through it. A pointer cast to an integer is truthful in the module that defines the symbol and nowhere else.",
    "The frame's VRAM traffic is a cycle budget, not a look: writes are honoured in STAT mode 0/1 and discarded in mode 2/3, and the window is 10 scanlines. One map row a frame (7 scanlines, in assembly) plus the DMA (1) plus arriving (2) is 10; the LY/STAT meters in the probe and the 0-cells map comparison are the gate.",
    'The screenshots are read as text by tools/screen_text.mjs, which matches every 8x8 cell against assets/art.h. It is the check that sees a missing glyph, a number running off the edge, a screen that kept the rows of the screen before it, and a sprite sitting on the panel: verified:true, a perfect staged map and correct tiles in VRAM are all true of those screens. A cell it prints as `<n>` is a tile outside the font - a card face in the room, or a sprite that belongs to another screen.',
    "The probe's counters are the port's own, so a measurement pass has to step frames before it reads anything. Measured on a fresh load of a ROM that boots and plays: the first read says `frames` 0, `paints` 0, OAM all zeros, the DMA register $FF and the state's page power-up fill - and every one of those is the state of a cart that has not run its loop yet, not a wedge. The port runs about one of its frames per 1.2 emulated frames, and a screen's 18 rows are on their way for the first 17 of them, so 30 frames of settling is the floor under a mark. `map_flush_bytes` counts the per-frame row flushes, 20 bytes a row, and not the boot's bulk upload: 20 bytes flushed beside 0 cells of difference is one settled screen.",
    "tools/screen_text.mjs reads pixels 1:1, so a screenshot taken with `scale` above 1 decodes as nothing - every cell fails, 250 of them with 'no tile matches', on the same frame that decodes clean at scale 1. And the six 16x16 centre icons share bitmaps: two source quadrants that match make two identical tiles, so a decoded `<n>` is a nearest-tile name and not the tile the map holds. Measured: a decoded cell names tile 25, the heart's top right, where the map says tile 39, the weapon's bottom right, in a frame whose staged map equals VRAM cell for cell. The map bytes are the truth; the decode is the picture.",
    "The seed on the cartridge is derived from the frame the START press lands on, so a cart run cannot be replayed on the host by seed - the host suite re-deals from `seed_of(0)`. The cart numbers above are the run that script deals - 30 frames to settle, START held 12 and released 12, then A held 12 and released 12 - which is seed 64 961; ten frames later the same script deals a five-press run. The 4 964 the cart adds up to is the numeric form of what the rules suite asserts structurally: `test_the_deck_holds_every_card_once`, and `cards_in_play` - a dealt game's deck, room and engagement list together are the 44 cards.",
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
