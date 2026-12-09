# Game Gear Port — Task Plan

Port Scoundrel to the Sega Game Gear: a `gamegear/` folder, the engine copied byte-for-byte, screens
built for the Game Gear's visible 160×144 window, and a cartridge whose behaviour and drawing are
**measured on an emulator**, not assumed. Same discipline as `snes/` and `gb/`: fixtures shared, unit
tests for the rules, UI tests over a mock of the hardware, the mutation gate over the whole matrix,
and a scripted playthrough run against the built ROM.

The port is **built from a forked romdev example** (`gg/puzzle`, the doctrine's nearest core loop for
a card game: grid + turn logic), reshaped one thing at a time, and every claim in `gamegear/README.md`
is a measurement off the running cartridge.

## Decisions

### Language: C

SDCC's z80 port and `sdasz80`/`sdld` are what romdev bundles for `gg` (sdcc **4.5.0**), and the forked
scaffold is C. The engine, the SNES port's, and the Game Boy port's are all C, and byte-identity of
`gamegear/src/game` with `snes/src/game` is a test — that decides it.

### The engine is copied, byte for byte

`gamegear/src/game` is a copy of `snes/src/game` and is **not edited here**. A test compares every
file's bytes and prints each hash. The GG has no 65816 `long` and no 24-bit pointer, and it needs
none: SDCC's z80 port gives 16-bit `int` and 16-bit pointers, so the engine needs no port-specific
type work, and the state's packed layout is asserted by the cartridge's own probe, as on the GB.

### Hardware: the Game Gear's 160×144 window in a 256×192 framebuffer

The core renders the whole 256×192 framebuffer and returns the centred **160×144** — measured:
`loadMedia` reports `framebuffer {width: 160, height: 144}`. That is exactly **20 columns × 18 rows**
of 8×8 tiles, the Game Boy port's grid, at name-table **column 6, row 3** (hardware pixels
`(48,24)`…`(207,167)`). So the layout, the row map and every 20-column wording assertion transfer
1:1, and the port's geometry is one constant: `VIS_COL0 6`, `VIS_ROW0 3`.

The name table is 32×28 and **two bytes a cell** (9-bit tile index + attributes), 1 792 bytes, at
VRAM `$3800`. Tiles are 8×8, **4bpp planar, 32 bytes** each; the palette is CRAM, 32 entries × 2
bytes, 4 bits per channel, BG entries 0–15 and sprite entries 16–31.

The VDP's bases are set by registers the core reads back: the scaffold's `R4 = R6 = 0xFF` reports
**BG tile data at `$2000`** and **sprite tile data at `$2000`** — one shared bank of 256 tiles. The
runtime's comment says R4=0xFF means "$0000"; the core's `frame({op:'verify'}).render` says `$2000`,
and the core is the ground truth.

### One tile pool, sprites inside the bank the VDP reads

Like the GB's single 4 KB block, this port keeps **one** 256-tile pool in the bank the VDP reports
reading (the scaffold's `$2000`), for the map and the sprites both. A sprite tile above the bank the
SAT reads is a blank sprite, so the constraint is asserted by the host suite and re-measured on the
emulator, as the GB's `tile < 128` rule is.

### The cursor is four corner sprites, the rest is the background

The 8-sprites-per-scanline limit is the binding one (the mental model's #1 footgun: "the first 8
letters of my 14-letter title render, the rest are invisible"). This port spends **four** sprites, on
two rows, on the cursor's corners. Nothing else uses the sprite plane. The SAT's `$D0` terminator is
not used: hidden slots are parked at `$E0`, off the 192-line area, which the bundled runtime already
does and the gate re-checks.

### Redraw is diffed, and the vblank budget is measured, not assumed

The GG's vblank is ~70 scanlines ≈ 15.9 k cycles; a whole name table is 1 792 port writes. The
scaffold's own comment says a whole well fits one vblank and the NES version needed a per-row queue —
which is a claim about a *small* repaint. The port publishes what it costs: the flush's start and end
scanline, from the V/H counters at `$7E`/`$7F`, the bytes sent, the rows marked dirty, and whether the
last byte left the blanking. If a full map upload does not fit, the row stream is what fixes it, and
the probe is what says whether it does. Idle frames write **nothing** to VRAM: 0 map bytes, 0 tiles,
and 0 tiles is not 16 384.

### Input: B1 is the fire, START is on a port of its own

`gg_joypad_read()` returns UP DOWN LEFT RIGHT B1 B2 from port `$DC` and **START from port `$00` bit
7** — the GG's START is not on the joystick port, so a port that reads only `$DC` has no START.
The core's mapping is inverted and documented: **button 1 is `b: true` / `west`**, button 2 is
`a: true` / `east`, and `input({op:'layout', platform:'gg'})` is the map. The controls:

| Button        | Action                                                                 |
| ------------- | ---------------------------------------------------------------------- |
| D-pad         | move the card cursor                                                   |
| B1 (button 1) | engage the pointed card — the fire, `west` in the emulator             |
| B2 (button 2) | toggle weapon mode, the same choice the SNES's Y and the GB's Select make |
| START         | begin a run, and restart after the end screen                          |
| Pause         | not modelled: the GG has no pause line in this port's read             |

### Scope

In: the engine, the 20×18 layout, four card faces at 5×5 tiles with a 16×16 centre icon, the HUD, the
weapon-mode strip, the room's engagement list, the key legend, the title screen, the end screen,
a frame-boundary-safe VRAM update, a cursor in OAM, the layout probe, PSG sound effects.

Out, deliberately, each a one-line entry in the record:

| Omitted                | Reason                                                                                      |
| ---------------------- | ------------------------------------------------------------------------------------------- |
| SMS 256×192 layout     | The GG shows 160×144; the port lays out for the window it has                              |
| Palette fades, 32-colour gradients | The screen is read at its CRAM as the core reports it; ink and legibility are what the gates measure |
| Music                  | SFX cover the actions; the bundled `gg_music` driver is the route if wanted                 |
| Cart RAM save          | A run is a run; no `TMR SEGA` SRAM bit, no mapper battery                                  |
| Mapper banking         | 32 KB fits the fixed banks; the scaffold's `binaryBytes` is 32 768 with a whole game in it   |
| Gear-to-Gear 2P        | One console; the emulator has one GG                                                       |
| The border registers   | `$C0`–`$C7` set the frame's colour; not needed to draw the window                           |

### The screens have no rules, and the mock is the whole point

`snes/` keeps it, `gb/` keeps it, this port keeps it: every number on the screen is read from a
`game_state_t` through the engine's fields, every button press is an engine call in `play.c`, and
every hardware effect the screens want goes through a shim the host suite replaces with a mock.
`test/test_ui.c` exercises the screens and the input on a host build — no z80, no emulator — and
`tools/gg_rom.mjs` re-checks the same properties on real hardware: the tile numbers the VDP is
drawing, the SAT, the CRAM, the probe's published numbers, and a scripted playthrough.

---

## Phase 0 — probe the toolchain

The scaffold **as forked**, built and run, before a line is changed, plus a probe that answers what
the compiler and the emulator are asked about. This phase exists to make the next ones fast.

- [x] Fork `gg/puzzle` into `gamegear/` (the doctrine: card/board game → `puzzle`)
- [x] `build({output:'project', platform:'gg'})` builds it untouched: 32 768 bytes, sdcc 4.5.0,
      `TMR SEGA` written and checksummed by the build (`$7FFA = E94B`, region/size `$7C`), md5
      `a22d69c7523e01e762486194b3734b96`
- [x] It runs: `loadMedia({platform:'gg'})` on **genesis_plus_gx**, framebuffer 160×144, 120 frames,
      `verified: true`, 3 distinct colours
- [x] Read the bundled runtime as ground truth: `gg_hw.h` (`__sfr` ports), `vdp_init.c`,
      `load_tiles.c`, `load_palette.c`, `vblank_wait.c`, `joypad_read.c`, `sprite_table.c`,
      `gg_crt0.s`
- [x] The VDP's real bases, from the core: BG tiles `$2000`, sprite tiles `$2000`, name table
      `$3800`, SAT `$3F00`, sprite size 8×8, display enabled, vblank IRQ on
- [ ] Probe: sizes of the state and every field the emulator checks (the OFF_\* list), `sizeof(void *)`
- [ ] Probe: every pinned page's address **as the code computes it**, and the linker's `_DATA` extent
- [ ] Probe: the calling-convention page — what a `uint16_t`, a `uint32_t` and a pointer argument
      actually arrive as, read back through a pinned page
- [ ] Probe: the frame — where `gg_vblank_wait` lands (scanline, via `$7E`/`$7F`), how many cycles the
      tile, palette, name-table and SAT writes cost, how many map bytes a full upload is
- [ ] Record: sdcc version, the source list and flags, the crt0, the ROM md5, the emulator core,
      the header bytes — the manifest `tools/gb_rom.mjs`'s analogue prints
- [ ] Test: **the layout probe's values equal the constants in `gg_layout.h`**, read from the running
      emulator

### Phase 0 record

| Question: what is the toolchain, and what is the hardware? | |
| ---------- | ------------ |
| toolchain | sdcc (Z80 family C compiler, **4.5.0**), sdasz80, sdld — romdev's WASM, nothing installed |
| core | **genesis_plus_gx** (gpgx), `mediaKind: cartridge`, framebuffer **160×144** |
| scaffold ROM | 32 768 bytes, md5 `a22d69c7523e01e762486194b3734b96`, `TMR SEGA` at `$7FF0`, checksum `$7FFA = E94B`, `$7FFC..D = 00 7C` (region 7 export, size C = 32 KB) |
| runs | `verified: true` after 120 frames, 3 distinct colours, display enabled, vblank IRQ on |
| VDP bases, as the core reports them | BG tile data **`$2000`**, sprite tile data **`$2000`**, name table **`$3800`**, SAT **`$3F00`**, sprite size 8×8, BG scroll (0,0) |
| window | 160×144 at hardware `(48,24)`; name-table col 6, row 3; **20 cols × 18 rows**, the GB grid |
| tile format | 8×8, 4bpp planar, 32 bytes; name-table cells 2 bytes; 256 tiles in the shared bank |
| palette | CRAM 64 bytes, 32 entries, 4 bits per channel, entry low `(g<<4)|r`, high `b`; BG 0–15, sprites 16–31 |
| SAT | 64 slots: Y at `$3F00`+slot, then (X, tile) pairs at `$3F80`; `$E0` hides a slot, `$D0` **terminates** the scan |
| frame | 262 lines × 228 cycles; 192 visible, ~70 blanking; V counter `$7E`, H counter `$7F`; vblank flag is bit 7 of a read from `$BF`, and reading clears it |
| input | port `$DC`: UP DOWN LEFT RIGHT B1 B2 (active low); **START on port `$00` bit 7**; the core maps button 1 to `b`/`west`, button 2 to `a`/`east` |
| crt0 | `gg_crt0.s`: vectors, IM1 IRQ at `$0038` (reads `$BF`, clears the flag, `ei/reti`), SP `$DFF0`, `_DATA` zeroed, `_INITIALIZER` copied, `_CODE` from `$0100` |
| one trap, in the donor | the lint's **critical** `WILL HANG: uint8 loop counter 'i' with bound 768` at `main.c:74` is the scaffold's own comment *quoting* the footgun, not code. The rule is real (SDCC z80 gives no warning for a wrapped `uint8` bound); the line number is in a comment block |
| not installed | nothing. No host compiler, no host emulator; romdev's WASM toolchain and core |

## Phase 1 — the engine, byte-identical, and its tests

- [ ] Copy `snes/src/game` into `gamegear/src/game`; **zero edits**, and the copy is a commit of its own
- [ ] `tools/engine_sync.mjs`: every file's bytes equal the SNES port's, each hash printed
- [ ] `test/test_rules.c` runs the SNES port's rules suite over this copy
- [ ] `test/fixtures.c` reads `../snes/fixtures/cases.txt` — the same 878 shared checks
- [ ] `tools/mutate.mjs` applies `snes/tools/mutants.tsv` to a **copy** of this tree, builds with
      sdcc where the gate is host C, and runs `make gate`
- [ ] Test: rules **153 580** checks, fixtures **878**, sync **8 files**, mutation **159 mutants,
      159 killed**, tree proven untouched after the run

## Phase 2 — art: 4bpp, 16 colours, and a gate that reads the ROM

- [ ] `tools/make_art.py` generates the tile set as 4bpp planar bytes: the ASCII glyph set, four card
      frames, four 16×16 centre icons (four tiles each, doubled from their 8×8 spec, as on the GB),
      the suit silhouettes, the weapon, the potion, the cursor corner
- [ ] The palette: BG entries 0–15, sprite entries 16–31, CRAM's 4-bit ramp (0/85/170/255 as the
      core decodes them), the suits coloured by kind — hearts, diamonds, spades, clubs
- [ ] `tools/check_art.py`: the tiles decode, no tile runs past the bank, the 16×16 icons' ink equals
      their 8×8 spec doubled, every glyph has ink, every inked pixel is readable against the palette
      entries it draws with
- [ ] Test: **the art gate passes**, and the tile count is under the bank

## Phase 3 — the screens

- [ ] `src/ui/gg/screen.c` stages a 32×28 map in RAM and a SAT, and uploads in the vblank — the
      staged map, not the VDP, is the source of truth
- [ ] The HUD, the room, the four faces, the weapon-mode strip, the engagement list, the legend, the
      title, the end panel; all wording on the state's fields
- [ ] Redraw is diffed: the same state paints **zero map bytes**
- [ ] `test/mock/`: the ports, the VDP, the counters, the pad in software; the screens and the shim
      compile on the host
- [ ] `test/test_ui.c`: the whole matrix over the mock — every state, every action, the wording read
      back off the tiles, **each card face read back as its own rank and suit**, the 16×16 centre read
      back as all four cells, the cursor's four sprites, no line asking for more than 20 columns,
      map bytes bounded by the row stream, an idle frame writing nothing, sprite tiles in the bank
      the SAT reads
- [ ] Test: **screens and UI green on the mock**, with the face's rank, letter and centre asserted
      tile by tile

## Phase 4 — the layout, pinned, and published

- [ ] `src/ui/gg/gg_layout.h`: one file, the whole work-RAM layout — the staged SAT, the probe, the
      staged map, the state, the calling-convention page — all above the linker's `_DATA`, below the
      stack at `$DFF0`, asserted at compile time
- [ ] The state is pinned on both halves, and `play.c` reaches it through a **constant cast to a
      pointer**, not `&symbol` in a module that only declares it (the GB port's measured trap)
- [ ] The probe reports the layout, the state's numbers, the flush's cost in scanlines and cycles, the
      widest line, the map bytes and the counters, and its **own field offsets**, at a fixed byte
- [ ] Test: **the probe's published addresses and sizes equal the constants**, read from the running
      emulator, and the data segment ends below `$D000`

## Phase 5 — the ROM, measured on the emulator

- [ ] `tools/gg_rom.mjs`: the manifest (every source, the crt0, the flags, the ROM md5, the header
      bytes) **and** the emulator checks — `loadMedia` + `frame` + `memory` + `background` + `sprites`
- [ ] Header: `TMR SEGA` at `$7FF0`, the checksum at `$7FFA` recomputed from the image, no SRAM bit
- [ ] The probe's page reads as the layout says; the staged map equals the name table the VDP draws,
      cell for cell, all 1 792 bytes
- [ ] The CRAM as the core decodes it equals the palette the ROM wrote; the SAT equals the staged SAT
- [ ] A screenshot, decoded cell by cell against `assets/art.h`: the title, the HUD, the faces, the
      legend — 20 columns of text read back as text
- [ ] Test: **every check on the ROM is measured, not asserted from source**, and the decoded screen
      spells the words it is supposed to

## Phase 6 — the window: 160×144, in hardware coordinates

- [ ] Every sprite coordinate is a **hardware** coordinate: the visible region is `x ∈ [48,207]`,
      `y ∈ [24,167]`, and `sprites({op:'inspect'})` reports them in those terms
- [ ] Test: **the cursor's four sprites sit at the pointed card in the window**, measured from the SAT
      and the decoded screenshot, and hidden (Y `$E0`, not `$D0`) at the title and on the end screen

## Phase 7 — the frame, measured

- [ ] The probe's numbers: the scanline `gg_vblank_wait` returns on, and the cycles the palette, tile,
      map and SAT writes cost, read from `$7E`/`$7F`
- [ ] The map upload fits the blanking, or a row stream makes it fit; the probe counts the frames whose
      last byte left the blanking, and the gate asserts the count stays 0
- [ ] Test: **a frame runs the rules, draws and flushes in the blanking**, idle frames send 0 map bytes,
      0 tiles, and the frame cost measured in ms

## Phase 8 — a game you can play, scripted on the cartridge

- [ ] `tools/gg_rom.mjs` drives the ROM: START, move the cursor, engage, weapon mode, a run to the end
      screen, with the checks in the tasks' order
- [ ] The scripted run asserts through the **probe's published state numbers**, not a symbol table
- [ ] The end screen names the card that ended the run, on the same notation as the face
- [ ] Test: **a scripted playthrough from boot to the end screen, health 20 → 0, measured on the ROM**

## Phase 9 — gates, docs, honesty

- [ ] `tools/gg.sh` runs the suites, the art gate, the mutation gate, the manifest and the emulator
      gate; `tools/screen_text.mjs` decodes a screenshot's 8×8 cells back into tiles and text
- [ ] `gamegear/README.md`: what is done, what is open, and what each number is
- [ ] Every claim in the README is traceable: engine copy → the sync test; "the screens draw the
      state" → `test_ui.c` over the mock; "the ROM draws a real game" → `tools/gg_rom.mjs`
- [ ] Test: **all gates pass, and no doc claims more than the gates measure**

## Phase 10 — the face, 16×16, measured (the GB port's Phase 10, on this hardware)

The Game Boy report is the player's: a suit silhouette in one 8×8 cell of a 40×40 face is hard to
identify. The GG draws the same face at 160 px wide with 4bpp colour, so the same fix is available
and the same gate can prove it.

- [ ] The centre icon is **16×16**: four tiles, doubled from the 8×8 spec, in the bank the VDP reads
- [ ] The face spells its suit as a **letter** — `2H`, `10S`, `KC` — the alphabet the HUD, the
      engagement list and the end screen already use (`suit_letter(card)`)
- [ ] The engaged ring sits where the icon is not
- [ ] `tools/check_art.py`: the 16×16 icons' ink equals their 8×8 spec doubled, per suit, in the
      palette it draws with
- [ ] `test/test_ui.c`: the face read back as rank **and letter** and all four centre cells, the deck
      walked to prove the letter is the kind the rules use (potion H, weapon D, monster S or C)
- [ ] Test: **a room decoded off a screenshot spells its cards** — `3S`, `KC`, `6S`, `9H` — with a
      16×16 shape under each, and the end screen names the killer in the same notation

## Phase 11 — gates closed, docs as the measured truth

- [ ] The five gates, run in one pass, with their numbers written into the docs
- [ ] The emulator gate's checks, each with the value it measured
- [ ] `README.md` and this file state the state of the port as the gates measured it, with the same
      numbers, and the omissions listed

## Phase 12 — later, and honest about being later

- PSG music, a colour-driven title shell, the border registers, cart-RAM best score through the Sega
  mapper, SMS 256×192 support
