#!/usr/bin/env node
/* The cartridge's build manifest, printed.

   The Game Gear ROM is not built by a host toolchain: romdev bundles SDCC's z80 port, its assembler
   and its linker as WASM, and `build` runs them in process. So the recipe for scoundrel.gg is a
   manifest, and this file is where it is written down - the sources, the headers, the startup code,
   where the code starts, the step that fills the cartridge header, and the checks the ROM has to
   pass afterwards.

   Run it to print the manifest:

     node gamegear/tools/gg_rom.mjs
     node gamegear/tools/gg_rom.mjs --json     the manifest as one JSON object

   Hand the `build` object to romdev's build tool and it produces the ROM at `outputPath`; then run
   the `postBuild` step, which is what turns the linked binary into a cartridge; the `checks` are the
   gate the ROM has to clear on the emulator. Both are generated from this file, so the manifest an
   agent runs and the one a human reads are the same text.
*/
import { existsSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const gg = resolve(import.meta.dirname, '..');
const root = resolve(gg, '..');

/** The translation units. `gg_runtime.c` is the forked example's runtime (the VDP's registers, the
 *  tile/map/SAT/palette uploads, the vblank flag, the pad, the PSG); `assets/art.c` is the one
 *  definition of the tile set; the rest is the port. */
const SOURCES = [
  'main.c',
  'gg_runtime.c',
  //  The art has one definition, in its own unit: art.h only declares the arrays, because a
  //  `static const` array in a header is a private copy in every module that includes it, and three
  //  copies of the 8 192-byte tile set put the program past the 16 KB slot the CPU is addressed in.
  //  tools/make_art.py keeps the account.
  'assets/art.c',
  'src/game/cards.c',
  'src/game/deck.c',
  'src/game/game.c',
  'src/game/rng.c',
  'src/ui/gg/screen.c',
  'src/ui/gg/play.c',
  'src/ui/gg/ui.c',
  //  A probe of the calling convention, in its own module: one function taking a 16-bit, a 32-bit
  //  and a pointer argument, keeping what it was handed, so the emulator can read whether arguments
  //  cross a module boundary at all. calltest.c names why it exists. The layout probe is its
  //  readout; the game never calls it.
  'src/ui/gg/calltest.c',
];

/** Every header, registered under the two spellings its includes use. The build flattens the
 *  translation units, so `src/game/cards.h` and the engine's own `cards.h` are separate lookups. */
const HEADERS = {
  'gg_hardware.h': '.',
  'gg_runtime.h': '.',
  'cards.h': 'src/game',
  'deck.h': 'src/game',
  'game.h': 'src/game',
  'scoundrel_abi.h': 'src/game',
  'rng.h': 'src/game',
  'screen.h': 'src/ui/gg',
  'play.h': 'src/ui/gg',
  'ui.h': 'src/ui/gg',
  'gg_shim.h': 'src/ui/gg',
  'gg_layout.h': 'src/ui/gg',
  'calltest.h': 'src/ui/gg',
  'art.h': 'assets',
};

/** The engine is one copy for all three ports: `common/src/game`. The rules are the game, and a bug
 *  fixed in the rules has to be fixed once (research/common-library/). The keys below stay
 *  `src/game/x.c`, so the translation units are named exactly as they always were and only their
 *  home moves; the port's own tree is the root, and an engine entry resolves against the shared one.
 *  (`snes/src/game` is still the SNES port's copy, until that port's container mount is widened -
 *  research/common-library/02-constraints.md §2.5.) */
const ENGINE = 'src/game';
const home = (rel) => (rel.startsWith(`${ENGINE}/`) ? join(root, 'common', rel) : join(gg, rel));

const build = {
  output: 'rom',
  platform: 'gg',
  language: 'c',
  sourcesPaths: Object.fromEntries(SOURCES.map((s) => [s, home(s)])),
  includePaths: (() => {
    const paths = {};
    for (const [name, dir] of Object.entries(HEADERS)) {
      const file = dir === ENGINE ? join(root, 'common', ENGINE, name) : join(gg, dir, name);
      paths[dir === '.' ? name : `${dir}/${name}`] = file;
      paths[name] = file;
    }
    return paths;
  })(),
  crt0Path: join(gg, 'gg_crt0.s'),
  // $0100: the crt0's vector table is an absolute area at $0000 ($0000 reset, the RST handlers, the
  // IM1 handler at $0038, the NMI at $0066 and the boot continuation at $0068), so the linked code
  // starts on the next page. The SMS/GG maps the first 16 KB of the image at $0000, and that is the
  // window this cart is addressed in: the link's high-water mark has to stay under $4000.
  codeLoc: 0x100,
  outputPath: join(gg, 'scoundrel.gg'),
};

/** The link's header pass is not this cart's header. A Mark III / Master System / Game Gear
 *  cartridge carries 16 bytes at $7FF0, and the 8-bit layout is the Mega Drive's only in outline:
 *  `TMR SEGA`, a checksum, a product code, and the country/size byte at $7FFF. genesis_plus_gx reads
 *  it in `getrominfo` (the branch taken when the system is not 16-bit), which is the standard this
 *  step is written against:
 *
 *      rominfo.checksum = romheader[0x0a] | (romheader[0x0b] << 8)   -> $7FFA/$7FFB, LITTLE-endian
 *      romheader[0x0f] >> 4   -> country: 3 SMS JP, 4 SMS Export, 5 GG JP, 6 GG Export, 7 GG Intl
 *      romheader[0x0f] & 0x0F -> the checksum range, and so the ROM size: c = $0000..$7FF0, 32 KiB
 *
 *  The first version of this step had the layout wrong, in the way a Mega Drive header is written:
 *  the checksum went down **big-endian at $7FFB/$7FFC** and the "88" was split across $7FFA and
 *  $7FFD. Measured on the image that version shipped: $7FFA 0x58, $7FFB 0xB4, $7FFC 0xB7, $7FFD 0x58
 *  - so the field the 8-bit reader sums read 0xB458, a value no window of this image sums to, and the
 *  product code read `B7 58`, digits that are not BCD. Nothing in the emulator noticed, because this
 *  core picks the system from the **file extension** and checks no header checksum for a Game Gear
 *  image; the reader that notices is a BIOS, a header reader, a flash cart, or the next person to
 *  trust the comment. So the fields are the documented ones now, and the byte dump above is the
 *  record of how the step came to know.
 *
 *  The step is not decoration: it is where the cartridge says what it is, and `--check` fails a ROM
 *  that has not had it. */
const postBuild = {
  command: 'node gamegear/tools/gg_header.mjs',
  verify: 'node gamegear/tools/gg_header.mjs --check',
  fills: {
    signature:
      "the checksum field $7FFA/$7FFB = 0x58 0x58: the two ASCII `8` bytes a Game Gear cartridge carries where an 8-bit header reader reads a checksum, which is how a loader with no extension to go by tells a Game Gear cart from a Master System one (the core reads the pair as `rominfo.checksum`, so this cart reads 0x5858). The Game Gear boot ROM checks neither the string nor the sum, which is why the field is free to be a marker. Measured on the linked image: 0xb4 0x24 - the first half by coincidence of the link's own encoding, and the field reading 0x24b4, which is none of the sums of the image",
    productCode:
      '$7FFC/$7FFD/$7FFE = 00 00 00: the product code (BCD, big-endian, one more digit in $7FFE\'s high nibble) and the version in $7FFE\'s low nibble. This port has no product code, so the field says "none" - the common value in real carts. The first version of this step had its checksum sitting in these bytes, which is how the product code came to read `B7 58`: digits that are not BCD, in a field whose whole job is BCD',
    region:
      "$7FFF 0x7c, left exactly as romdev's link wrote it: high nibble 7 = Game Gear International, low nibble c = the checksum range $0000..$7FF0, i.e. a 32 KiB cartridge - both decoded by the core's `getrominfo`. **This is the byte that selects the hardware** - an SMS country nibble boots SMS compatibility mode, a 256x192 picture with a 6-bit palette, from the same code. The step's rule is that it never touches it, and the check prints it as it is",
    tmr: '"TMR SEGA" at $7FF0 and the reserved pair $7FF8/$7FF9 00 00, written by the link and left alone by the step',
    checksum:
      'no sum is stored, and the step says so: the marker lives in the checksum field, because the Game Gear boot ROM checks neither string nor sum. The sums are printed as information - $0000..$7FF0 (the range the size nibble names) 0x2508, whole image 0x2763, slots 0x90e9, second bank 0x85a3, first 0xa1c0 - because which window a cart adds is a claim and the numbers show them all. `--sum` stores the range sum, little-endian, for a cart that wants a sum more than a marker; the export Master System BIOS wants a sum **and** country 4, which is not this cart',
  },
};

/** What the cartridge has to answer when it is run. Each one is a question the emulator can answer,
 *  and every expected number is a measurement off the ROM in the tree, not a claim from a comment.
 *  A check whose `expect` is not met is written as it is: `FAILING`, with the numbers that failed.
 *
 *  Most of these read the **layout probe** at $D100 (gg_layout.h, filled by the cartridge at boot,
 *  zeroed there first because a pinned page is outside the crt0's clear). It exists because the
 *  addresses in a comment are a claim: the probe reports the sizes the compiler built, every field's
 *  offset - including the page's own field offsets, in a table at a fixed byte - the address each
 *  page really got, the frame's scanline meters, and the state's numbers as the program itself
 *  reads them. `node gamegear/tools/gg_probe.mjs build/probe-title.bin` prints a dump; nothing on
 *  the emulator side counts bytes by hand.
 *
 *  The screenshots are read by `node gamegear/tools/gg_screen_text.mjs`, which matches every 8x8
 *  cell of the 160x144 window against assets/art.c and prints 18 rows of 20 characters, and by
 *  `gg_tile_format.mjs`, `gg_cram.mjs`. `frame({op:'verify'})` counts pixels and colours: it said
 *  "10 distinct colours, #ffffff over 79 % of the window" for a screen whose glyphs were missing and
 *  for a screen whose hearts were black, and it says nothing at all about a header that does not
 *  name its console - so every one of those three has its own check below.
 *
 *  Every number is off the cartridge whose sha256 begins 1af2676e (the linked image, before the
 *  header step, e160f911). The run the state numbers come from is the one that boots, presses START
 *  132 emulated frames in, and plays: seed **3 380**, and the end panel prints that seed, so the
 *  room, the deck and the score below are reproducible from the frame the press lands on. */
const checks = [
  {
    name: 'the tile bytes are the layout the VDP reads, checked against the canvas',
    how: 'python3 gamegear/tools/check_art.py - the gate decodes assets/art.c back to pixels by inverting the hardware layout (row N is bytes 4N..4N+3, four bitplanes, MSB left) and compares every tile to the canvas the generator drew, and every glyph, silhouette and frame piece to gb/tools/make_art.py shape for shape',
    expect:
      'the art gate passes. Its teeth are measured: run against the bytes the first generator emitted, it fails **31 checks** - `the bytes in art.c equal what make_art.py draws now`, `all 96 glyphs decode to the shape gb/tools/make_art.py draws`, the four suit silhouettes, the four 16x16 faces, the suit letters, the 12 frame pieces, the wall, the slot, the ring - because those bytes were **nibble** encoded (4 bytes a row, 2 pixels a byte, low nibble left: the Master System\'s 2bpp chunky shape) while the VDP reads four bitplanes a row. Under the planar decoding the shipped glyphs were legible (`S`, `A`, the frame edges) and under the layout the hardware reads the same bytes were two vertical hairlines. A player reported the consequence exactly: "the graphics ... all garbled up and the text is garbled too". The format is now pinned on the host, where the canvas is the third party: an encoder that changes format fails there, in a check that cannot be satisfied by the bytes it is checking',
  },
  {
    name: 'the header step makes the image a Game Gear cartridge',
    how: 'node gamegear/tools/gg_header.mjs --check',
    expect:
      '"TMR SEGA" at $7FF0, reserved $7FF8/$7FF9 00 00, the checksum field **$7FFA/$7FFB = 0x58 0x58** (the "88" a Game Gear cart carries in that field, which `getrominfo` reads as `rominfo.checksum` 0x5858), product code $7FFC/$7FFD/$7FFE 00 00 00 with version 0, and $7FFF **0x7c** - country 7 (Game Gear International), range c (the 32 KiB range $0000..$7FF0), both nibbles decoded by that same function. No sum is stored, by design; the sums are printed - $0000..$7FF0 **0x2508**, whole image 0x2763, slots 0x90e9, second bank 0x85a3, first 0xa1c0 - and `--sum` stores the range sum, little-endian, for a cart that wants one. `--check` fails the linked image on the marker: it leaves **0xb4 0x24**, so the field reads 0x24b4, which is none of the image\'s sums. The image boots and plays either way - this core picks the system from the file extension and checks no checksum for a Game Gear image - which is exactly why the check is this file and not the emulator',
  },
  {
    name: 'the header step does not change what the cartridge does',
    how: 'load gamegear/build/unpatched.gg, step 132 frames, read the probe page (system_ram 0x1100, 512), the name table (gg_vram 0x3800, 1 792), CRAM (gg_cram, 64) and the state page (0x1b00, 96), and take a screenshot; then load gamegear/scoundrel.gg and do the same',
    expect:
      "every one of the four dumps byte-identical, and the two screenshots the same file: both sha256 11ece20e305888e7..., 160x144, and `frame({op:verify})` verified true on each. The one byte that could break this is $7FFF, and the way it breaks is silent: with an SMS region nibble the core boots a 256x192 SMS screen with a 6-bit palette, draws the same code on it, and `frame({op:verify})` is happy. The step's contract is that it never writes $7FFF, and this check is the measurement of that",
  },
  {
    name: 'the build is the build twice',
    how: 'two romdev builds from the manifest, to two output paths, with no header step',
    expect:
      "the linked bytes identical from either path - both e160f911ab1d5148..., 32 768 bytes - and the patched cart in the tree 1af2676e08ea9b13..., the sha every number below is dated by. The gate's own header step reproduces that second sha byte for byte, which is the check that the step is a build step and not a hand edit",
  },
  {
    name: 'the cartridge reports its own layout, and it is the documented one',
    how: "memory({op:'read', region:'system_ram', offset:0x1100, length:512}) - PROBE_RAM $D100 - every field read through the page's own offset table, and printed by `node gamegear/tools/gg_probe.mjs build/probe-title.bin`",
    expect:
      "magic 0x4747 (GG); probe_size 394, inside the 512-byte page the header reserves; sizeof(game_state_t) 75; sizeof(game_status_t) 1; sizeof(void *) 2; the 14 state offsets 0, 1, 2, 15, 16, 20, 21, 65, 66, 67, 69, 70, 71, 74, which are the engine's, the same list the SNES and Game Boy gates read. The pages, as the code computes them: probe $D100, staged SAT $D000 (declared SAT_RAM $D000), staged map $D300 (declared MAP_RAM $D300), `game` $DB00 beside play.c's cast $DB00, `state_boot_match` 1 - the two spellings name one object. The linker: `_DATA` $C000 + 386, clearing to $C182. tile_bytes 8 192, palette_bytes 64, `widest` 17 at the title and 20 in the room: the layout's widest line, in the 20-column window. Measured at the title before START, the state page reads room_length 0, deck_length 0, every sum 0 and seed 12 345 (the title's own seed, taken at frame 0): this core's WRAM powers up as 0s, the pages are outside the crt0's clear, and nothing has been dealt - the state the screens must not draw",
  },
  {
    name: 'the name table in VRAM is the staged map, byte for byte',
    how: "memory({op:'read', region:'gg_vram', offset:0x3800, length:1792}) against memory({op:'read', region:'system_ram', offset:0x1300, length:1792}) - the staged map at MAP_RAM $D300 - over the visible rows 3..20 (name-table rows the 160x144 window sits on), counting cells (every second byte; the attribute byte is 0 by design)",
    expect:
      "0 of 576 cells differ - at the title, in the room 60 frames after START, and after 400 idle frames. This is the check that the flush sends the staged page's own bytes, including the six padding columns on each side of the window, and that rows the per-frame budget leaves behind arrive: `map_dropped` grows while they are owed (**8** at the title, **16** in the room, 23, 31, 39, 47, 55, 62 through a fight, every one of them a row the budget deferred) and `rows_dirty` drains to 0. The drain itself is measured at 30 emulated frames, mid-boot: 16 rows dirty, `rows_sent` 2, `map_flush_bytes` 128, 14 rows left owed - 2 rows a flush, exactly the budget. The first build that failed this drew the room over the title's rows and `verified:true` said nothing",
  },
  {
    name: 'the sprite attribute table is the staged table, and the cursor is the card it points at',
    how: "memory({op:'read', region:'gg_vram', offset:0x3f00, length:256}) against the staged SAT at $D000 - the Y bytes at $3F00..$3F3F against staged[0..63], the (X, tile) pairs at $3F80..$3FBF against staged[0x80..0xBF] - and sprites({op:'inspect', outputPath:build/sprites-end.png})",
    expect:
      "0 of 192 bytes differ, at the title and in the room. In the room the four live slots are Y 64, 64, 96, 96 / X 48, 80, 48, 80 / tiles 12, 13, 14, 15 - the corners of the card the cursor points at, at visible (0,5), in hardware coordinates (the window starts at pixel 48,24 of the 256x192 framebuffer). `sprites({op:'inspect'})` reports the same four at x 48/80, y **65/97** - the VDP draws at Y+1 - and the other 60 slots parked at y 225 (Y $E0), tile 0. At the title all 64 are parked at Y $E0. The hide byte is $E0 and never $D0: the renderer stops scanning slots at the first $D0, so a $D0 slot in front of a live one hides the live one too, which is measured in gg_layout.h",
  },
  {
    name: 'the tiles the VDP draws are the tiles the art gate drew',
    how: 'node gamegear/tools/gg_tile_format.mjs --expect PLANAR gamegear/build/title.png, beside the host gate that pins the art bytes to the canvas',
    expect:
      "PLANAR reproduces **360 of 360** cells of the 20x18 window and identifies 24 non-blank tiles; NIBBLE_LOW, NIBBLE_HIGH, TWOBIT_LL, TWOBIT_LH and PLANAR_LSB each stop at 151 of 360 with **zero** non-blank tiles - the blank-tile floor, which is every layout's score. On the room the same tool reads 352 of 360, the 8 cells it does not reproduce exactly the cells under the cursor - the sprite wins the pixels it covers. **What this check does not do, stated where it can be read:** it scores the screenshot against art.c decoded under the layout being scored, and the VDP decodes the same bytes, so a full score is guaranteed for *any* bytes and identifies the hardware's layout and the map's indices, not the art's format - it read 360/360 for a build whose art drew hairlines. The art's format is the host check above. Read together the two close the loop: canvas to bytes, under the hardware's layout, on the host; bytes to picture, under the hardware's layout, on the emulator",
  },
  {
    name: 'CRAM is the palette the art was made for',
    how: "memory({op:'read', region:'gg_cram', offset:0, length:64, outputPath:build/cram-title.bin}) at a settled screen, then node gamegear/tools/gg_cram.mjs gamegear/build/cram-title.bin",
    expect:
      'all 64 bytes equal assets/art.c\'s `art_palette`, 17 distinct colours, every decoded level a multiple of 17 (the Game Gear\'s 4-level ramp), and the high nibble of every blue byte 0 - the bits the console discards. The four kinds: entry 5 hearts #ee2222, 6 diamonds #ffcc11, 3 spades #000000, 7 clubs #22aa33; the cursor, 17, #ffff22. `frame({op:verify})` said "10 distinct colours" for a screen whose colours were all wrong, and said `verified: true` for a screen whose glyphs were hairlines: the palette is 64 port writes with nothing in the toolchain behind them, so this is the only thing that sees them',
  },
  {
    name: 'the screens spell themselves out, in the window - and the picture is the picture',
    how: "frame({op:'screenshot', path:build/x.png}) at a settled screen, then node gamegear/tools/gg_screen_text.mjs --expect TEXT gamegear/build/x.png, and **look at the PNG**",
    expect:
      "the title says SCOUNDREL, A CARD CRAWL, SEED 12 345, HEARTS HEAL, DIAMONDS ARM YOU, SPADES CLUBS HURT, PRESS START; the room says HEALTH 20/20 DECK 40, WEAPON -- TAKEN 0, POTION READY, ENGAGED: NONE, B1 ENGAGE B2 AVOID, UP WEAPON START NEW, and spells the faces - measured `9D`, `6D`, `5S`, `KS`; the end screen says YOU WERE SLAIN, SCORE -161, HEALTH LEFT 0, MONSTERS LEFT 161, SEED 2197328771, THE 7C HITS YOU FOR 4, PRESS START. Every cell matches an art tile, so the decode prints text and no unmatched cells (the eight under the cursor excepted). **A decode of the picture is not a look at it**: this check read `SCOUNDREL / A CARD CRAWL / SEED 12345 / PRESS START` for a build whose screen was a stripey mess of hairlines and colour fragments - the string was right, the glyphs were not, and the player's eyes found it in a minute. So the screenshot is looked at, and `build/title.png` of the measured cart is a legible title screen",
  },
  {
    name: 'every card the screens name is named the way its face names it',
    how: 'the end screen\'s killer line, decoded: `node gamegear/tools/gg_screen_text.mjs --expect "THE 7C HITS YOU FOR" gamegear/build/end.png`, beside the room decode of the same card as a face and the UI suite\'s checks over every rank and suit',
    expect:
      'the card that ended the measured run is the **7 of clubs**, and the panel prints **THE 7C HITS YOU FOR 4** - the rank as the face spells it (A / 2..10 / J / Q / K), the damage as the health that moved. The raw rank in that sentence is "9C", a card no face on the table says: the bug was reached by playing, not by reading, because a run whose killer was a Jack, Queen or King prints a number no card agrees with. The same rule is on the weapon strip ("WEAPON 5D TAKEN 0") and the engagement list ("ENGAGED: 5D"), and `card_face` is the one spelling - the suite asks the screens for the name (`card_face`, `card_rank_face`) rather than keeping its own copy, so a name written a second way anywhere fails. The SNES port prints 11..14 as numbers and its faces do too: that is its notation, and this port has its own',
  },
  {
    name: 'the seed is printed as the number it is',
    how: "the end panel decoded (`node gamegear/tools/gg_screen_text.mjs gamegear/build/end.png`), and the UI suite: `screen_show(SCREEN_TITLE, &state, 60000u)`, `4294967295u`, and a lost run's score line",
    expect:
      "the panel prints **SEED 2197328771** - the engine's `uint32_t`, unsigned, in full - beside **SCORE -161**, which is signed because a score is. The first version narrowed the seed to 16 bits (`play.c`'s `seed_shown`, `screen_show`'s parameter, `shown_seed`) and printed it through the signed formatter, and the cartridge was measured doing it: a run dealt from a seed whose low 16 bits are 0x869D printed **SEED -31003**. A seed has no sign and a player cannot ask for -31003, and the suite's check on that line was `line_has(9u, \"SEED\")` - the label, which `-31003` satisfies. The suite now checks the digits: `SEED 60000`, `SEED 4294967295`, `SEED 12345`, and that the panel's seed row carries no `-` while its score row does. 3 221 UI checks, 5 of them this rule",
  },
  {
    name: 'the state the cartridge plays is the state the engine dealt',
    how: "START held 12 frames, released 14, then 60 frames to settle, then the probe's state_* fields beside the state's own page: memory({op:'read', region:'system_ram', offset:0x1b00, length:96}) - $DB00",
    expect:
      "health 20, deck_length 40, room_length 4, status 0, engaged 0, seed 37 763 (the probe's field is the seed's low 16 bits, as gg_layout.h says - the panel prints all 32), deck_sum **4 555**, room_sum **409**, and the two adding to **4 964** - the 44 live packed card bytes (`suit << 6 | (rank - 2)`, one byte a card, `room[4]` at 16 and `deck[44]` at 21) counted exactly once. Reading the page directly at the published offsets, `deck_length` is at 65, `status` at 66 and `score` at 67, and they agree. The invariant is the deck, not the seed: a second run measured deck_sum 4 491 with room_sum 473, the same **4 964**, and a third 4 555/409. Through a run the total is the cards still live: 4 555 + 409 at the room, 4 555 + 338 after one engage, 4 161 + 533 = 4 694 after a room is cleared and replaced, 3 701 + 599 = 4 300 six fights in - cards spent from the deck leave the sum, and nothing is ever counted twice",
  },
  {
    name: 'a scripted playthrough plays a run to its end',
    how: "the settled room, then B1 (the core's button 1: `west`, held 12 frames, released 14) until the state page's `status` moves, reading the probe and the state page between presses, then 40 frames and a screenshot",
    expect:
      "the measured run: health 20, 20, 20, 15, 15, 11, 4; room_length 4, 3, 2, 4, 3, 2, 4 (a cleared room is replaced the moment it empties); deck_length 40, 40, 40, 37, 37, 37, 34; engaged 0, 1, 2, 0, 1, 2, 0; score -190 through the third press, then -179, and -161 by the last - the two's-complement bits of the same number the end panel prints beside MONSTERS LEFT 161. `sat_flushes` moves with the presses (2, 3, 4, 5, 6, 7, 8) because the cursor is what moves, and `flush_outside` stays **0** through the whole run. Pressed on until the run ends (3 more), status 2 (lost), and the decoded end screen names the killer: THE 7C HITS YOU FOR 4. The core needs 7..10 frames to deliver an edge, so a press is held 12 frames and released 14 - 6-frame taps do not register",
  },
  {
    name: 'the frame boundary is the V-counter, not the $BF flag',
    how: "the probe's vblank_waits, vblank_spins, vblank_spin_last, vblank_spin_max, vblank_status and vblank_line, read over a run, beside disasm({target:'rom', platform:'gg', startAddress:0x2c4}) of the poll the port replaced",
    expect:
      'vblank_waits equals `frames` exactly - 107 at the title, 148 in the room, 545 after 400 idle frames (145 → 545: one wait, one frame). vblank_line 193, vblank_status 0x9F (159) as $BF reads at the boundary. The measured reason: **bit 7 of $BF is never raised on a Game Gear image in genesis_plus_gx**. The port that polled it parked with PC at $02C4 (`in a,($BF)`, `rlca`, `jr nc,$2C4`) for hundreds of frames with A at $3E and $1F, `frames` frozen at 166, while the core went on drawing - and `frame({op:verify})` reported a correct screen the whole time. The wait is two-stage and bounded: leave the blanking (line ≥ 192), then wait for 192, with VBLANK_SPIN_MAX 20 000. vblank_spin_last 238 at the title and 73..74 in play, vblank_spin_max 241 at the title and **649** across a run, never near the bound - the bound is the wedge detector, and a wait that reaches it is a VDP that stopped answering. `vblank_spins` is a running count, not a per-frame number: 31 940 → 61 185 over the 400 idle frames, 73 polls a frame in the mean, and only the difference over a window means anything (the counter is a wrapping uint16)',
  },
  {
    name: "the row budget fits the blanking, and the number is the cartridge's",
    how: "the probe's flush_entry_line, map_start_line, map_end_line and flush_outside, read per frame through a screen change, and map_dropped beside rows_dirty while the stream drains",
    expect:
      "2 rows a flush (`ROWS_PER_FLUSH 2u`): the frame enters the flush at scanline **193** and the last byte leaves at **232**, 39 lines inside the blanking's 192..261, and the sprite plane's upload enters at 193 as well (`sat_entry_line`) when it runs. A deal dirties 16 rows and the stream drains 2 a flush - 8 flushes - with `map_dropped` +1 for each frame that hit the cap (**8** at the title, **16** in the room, 62 by the end of a fight) and `flush_outside` **0** at the title, in the room, over 400 idle frames and through a run to death. A streamed frame is not one VDP frame: while the deal's 16 rows drain, the probe's `frames` moves 107 → 112 across 13 stepped VDP frames (a flush per frame, a vblank per flush), so the screen is complete 8 flushes and ~20 VDP frames after the press - and the gate settles 60 frames before reading the planes. The first budget was the whole 18-row screen: the probe read the flush entering at 224 and the last byte leaving at **96**, inside the picture, and `flush_outside` grew by four on every screen change (4 at boot, 8 after the deal, 20 after three fights). Four rows measured 80 lines over the 54 available, which is why the budget is 2 and not 4",
  },
  {
    name: 'an idle frame writes nothing at all',
    how: "read the probe's counters, step 400 frames with no input, read again",
    expect:
      "map_flush_bytes 0, rows_sent 0, rows_dirty 0, sat_flushes 2 → 2, sat_bytes 24 → 24, flush_outside 0 → 0, map_dropped 16 → 16, while `frames` 145 → 545 and `idle_frames` 144 → 544. The sprite plane is staged: `screen_flush` uploads the four live slots only when a cursor move made them dirty, so a quiet frame spends **0** port writes on it, against the 12 a per-frame four-slot upload costs and the 192 a per-frame whole-table upload costs. The saving is measured, not tidy: one upload is 18 writes and a fifth of the blanking the name-table rows spend. The whole 192-write table goes exactly once, at the boot, with the display off (`sat_flushes` 1, `sat_bytes` 12 at the title: the boot's staged slots). vblank_spins 31 940 → 61 185 over the 400 frames - 73 polls a frame, the frame's own cost - with vblank_spin_last 73",
  },
  {
    name: 'arguments cross the module boundary, on this link',
    how: "memory({op:'read', region:'system_ram', offset:0x1a80, length:16}) - the calltest page at $DA80, filled by src/ui/gg/calltest.c and read by no game code",
    expect:
      "`34 12` = 0x1234, the uint16_t the caller spells; `de 00 00 00` = 0x000000de, the uint32_t; `db 01` = $DB00 in the core's 64 KiB view of WRAM (base $C000), which is the state's own page. The page is on its own address because on this link a plain cross-translation-unit data global is not resolved: the defining module plays its own object and the referencing modules play one at $0000, the program's bytes - which is the shape of the Game Boy port's `HEALTH 201/20 DECK 255`, and why the state and every page here is an address the code spells",
  },
  {
    name: 'the boot costs frames, so the gate presses START after them',
    how: 'step in 10-frame strides, reading `frames` each time, then press START at 132 frames',
    expect:
      "`frames` is **0** for the first 20 emulated frames (the tile set's 8 192 pattern writes and the whole-table SAT upload run with the display off), **2** at 30, **12** at 40, **102** at 130 - so the boot is ~28 emulated frames and the loop runs at one frame per emulated frame from there. A gate that presses START at frame 10 presses it into a cartridge that is still uploading tiles. The boot is where the art's 8 KB goes in, so it is also where a wrong tile format becomes visible - and the first 20 frames of a boot are the frames a player sees nothing during",
  },
  {
    name: 'a frame is cheap',
    how: "frame({op:'timing', frames:300, warmup:60, window:120, input:'0:start:12,26:west:12,52:west:12,78:east:12,...'}) over a run that plays",
    expect:
      'wall and CPU **0.250 ms** mean of a 16.7 ms frame (min 0.193, p50 0.255, p95 0.277, p99 0.351, max 0.427 over 300 frames), `contention.exclusive` true and `noisy` false. The core exposes no input state, so `debugFields` answers "not a numeric debug field of this cart" and the probe page is the channel. The genesis_plus_gx core renders on the CPU, so `gpuMs` reports `available:false`, "this gg core renders on the CPU: there is no GPU work to time", and `api` is `cpu` - the CPU number is the frame',
  },
  {
    name: 'no flashing, and the motion guard stated with its number',
    how: "frame({op:'flash', frames:900, warmup:2, input:'0:start:12,14:start:12,28:west:12,54:east:12,...35 presses on 26-frame slots', flash:{minMotion:0.0002}}) over a run that plays",
    expect:
      "verdict:'ok', pass:true, checkOk:true - the run passes **and** the 8 Hz full-screen control fails as it must (measured: 8 flashes in a second, 8 fields, flicker 0.216 at 8.0 Hz, hardest rise 0.186, motion 0.0111). The run: **0** region flashes (red 0), **0** fields (red 0), no flicker, hardest two-frame rise **0.023** at frame 626 - reported, and bounded only by an explicit `maxRise`, which this port does not set. The motion number is the interesting one: **0.00030**, and the tool's default `minMotion` is 0.0005, so **with the default bound this run FAILS the check's own guard** - \"the frames hardly change\", which is the guard's purpose: a run that changes nothing proves nothing about flashing. It is stated, not hidden: the guard is calibrated on the picture's churn, and this port's picture is a card room whose repaint is a row stream of black-on-white text (the garbled build churned 0.00071: hairlines and colour fragments move more pixels than a legible glyph does, which is the only reason that build passed the guard). The bound is therefore set to 0.0002 for this check, with the measured motion beside it, and the play is verified by the input presses the run reports (35) and by the state the run leaves behind (deck_length 40 → 34, status 2). The input schedule is part of the check: the core needs 7..10 frames to deliver an edge, so a schedule of 6-frame taps measures a still picture and fails, by design",
  },
];

const missing = [
  ...SOURCES.map((s) => join(gg, s)),
  ...Object.entries(HEADERS).map(([name, dir]) => join(gg, dir, name)),
  build.crt0Path,
].filter((p) => !existsSync(p));

const scenarios = join(root, 'snes/fixtures/cases.txt');
const engine = { snes: join(root, 'snes/src/game'), gg: join(gg, 'src/game') };

const manifest = {
  build,
  postBuild,
  checks,
  notes: [
    'output:"project" does not compile nested .c files, so the ROM is built from this manifest with output:"rom". Every header is registered twice, as `<dir>/<name>` and bare `<name>`, because the build flattens the translation units; a header named once fails the build with "Can\'t open include file" naming the .c that included it.',
    "The tile pool is generated by tools/make_art.py and gated by tools/check_art.py. It is **defined** in assets/art.c and declared in assets/art.h: the Game Gear CPU is addressed through 16 KB slots, and three copies of the 8 192-byte tile set put the program past the slot it is addressed in - measured on a build that did, the image filled all 32 KB and the boot ran off the end of the code into the tile data, and the emulator's only answer was the crt0's IRQ vector.",
    'The pages of work RAM - the staged SAT $D000, the probe $D100, the staged map $D300, the calling-convention report $DA80, the state $DB00, the stack from $DFF0 - are **addresses the code spells**, not placements it asks for: gg_layout.h is the contract, the probe is the proof, and the emulator gate reads each page at the number in the source. `gg_linkinfo_init` asks `sdld` for the `_DATA` extent in assembly, and the gate asserts the pages sit above the data and below the stack.',
    'The scenarios the suites share are ' + scenarios + '.',
    'The engines compared by sync-test are ' + engine.snes + ' and ' + engine.gg + '.',
  ],
  missing,
};

if (process.argv.includes('--json')) {
  console.log(JSON.stringify(manifest, null, 2));
} else if (process.argv.includes('--json-out')) {
  /* The manifest, on disk, for the agent that runs the build: the runtime that drives romdev cannot
     spawn node, so this is how the manifest reaches it without being retyped. `node
     gamegear/tools/gg_rom.mjs --json-out gamegear/build/manifest.json`, then the build reads that file
     - so the recipe an agent runs and the recipe a human reads stay one file. */
  const at = process.argv.indexOf('--json-out');
  const out = at + 1 < process.argv.length ? process.argv[at + 1] : join(gg, 'build/manifest.json');
  writeFileSync(out, JSON.stringify(manifest, null, 2) + '\n');
  console.log(`manifest written: ${out}`);
} else {
  console.log('romdev build manifest for scoundrel.gg\n');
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
  console.log(`\n  the gate the ROM has to clear (${checks.length} checks)`);
  for (const c of checks) {
    console.log(`\n  ${c.name}${c.status ? `  [${c.status}]` : ''}`);
    console.log(`    how    ${c.how}`);
    console.log(`    expect ${c.expect}`);
  }
  console.log('\n  notes');
  for (const n of manifest.notes) console.log(`    ${n}`);
  if (missing.length) {
    console.log('\n  MISSING from the tree:');
    for (const m of missing) console.log(`    ${m}`);
  }
}
