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
scaffold is C. The engine, the SNES port's, and the Game Boy port's are all C, and the three ports
compile **one** engine, `common/src/game` — that decides it.

### The engine is shared, byte for one

`common/src/game` is the engine of all three cartridges and is **not edited here**: a rules fix is a
fix to that directory and to nothing else, and it lands on three cartridges at once. The gate is
`common/tools/engine_sync.py` — no port tree owns an engine file, and every port's build names the
shared tree. It replaced two copy-comparison scripts, which could only ever print `identical`. The GG has no 65816 `long` and no 24-bit pointer, and it needs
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

The VDP's bases are set by registers the core reads back, and the port sets `R4 = R6 = 0x00`: the
core then reports **BG tile data at `$0000`** and **sprite tile data at `$0000`** — one shared bank
of 256 tiles, the pattern table, written by 8 192 port writes at the boot. The forked scaffold ran
`R4 = R6 = 0xFF`, whose `frame({op:'verify'}).render` reported `$2000`, and its runtime's comment
claims 0xFF means `$0000`; it does not, and the core is the ground truth. The bank the SAT reads is
this bank, so a sprite tile number is a map tile number and one pool serves both.

### One tile pool, sprites inside the bank the VDP reads

Like the GB's single 4 KB block, this port keeps **one** 256-tile pool in the bank the VDP reports
reading (the pattern table at `$0000`), for the map and the sprites both. A sprite tile above the bank the
SAT reads is a blank sprite, so the constraint is asserted by the host suite and re-measured on the
emulator, as the GB's `tile < 128` rule is.

### The cursor is four corner sprites, the rest is the background

The 8-sprites-per-scanline limit is the binding one (the mental model's #1 footgun: "the first 8
letters of my 14-letter title render, the rest are invisible"). This port spends **four** sprites, on
two rows, on the cursor's corners. Nothing else uses the sprite plane. The SAT's `$D0` terminator is
not used: hidden slots are parked at `$E0`, off the 192-line area, which the bundled runtime already
does and the gate re-checks.

### Redraw is diffed, and the vblank budget is measured, not assumed

The GG's blanking is lines 192..261 — 70 scanlines ≈ 15.9 k cycles; a whole visible name table is
1 152 port writes (18 rows × 64 bytes) and the sprite table 192. The scaffold's own comment says a
whole wall fits one vblank, which is a claim about a _small_ repaint, and the cartridge said no: with
the 18-row flush as the budget, the probe read the flush entering at scanline **224** and its last
byte leaving at **96** — inside the picture — and `flush_outside`, the count of frames whose last byte
landed back in the window, grew by four on every screen change. The port publishes what it costs (the
scanline the flush entered on, the scanline the last byte left on, the bytes sent, the rows marked
dirty, the rows the budget left behind) and the budget is the measured number: **2 rows a flush**, 128
writes, 193 → 232, 29 lines inside the blanking, `flush_outside` **0** at the title, in the room, over
400 idle frames and through a run to death.

The **frame boundary is the V-counter at `$7E`, not the `$BF` vblank flag**: measured, bit 7 of `$BF`
is never raised on a Game Gear image in genesis_plus_gx, and the port that polled it parked in the
poll for hundreds of frames with the core drawing merrily. The wait is two-stage (leave the blanking,
then reach 192) and bounded at 20 000 polls, with the polls counted and published.

Idle frames write **nothing** to VRAM: 0 map bytes, 0 rows, 0 sprite writes, and the counters say so.

### Input: B1 is the fire, START is on a port of its own

`gg_joypad_read()` returns UP DOWN LEFT RIGHT B1 B2 from port `$DC` and **START from port `$00` bit
7** — the GG's START is not on the joystick port, so a port that reads only `$DC` has no START.
The core's mapping is inverted and documented: **button 1 is `b: true` / `west`**, button 2 is
`a: true` / `east`, and `input({op:'layout', platform:'gg'})` is the map. The controls:

| Button        | Action                                                                |
| ------------- | --------------------------------------------------------------------- |
| D-pad         | move the card cursor                                                  |
| B1 (button 1) | engage the pointed card — the fire, `west` in the emulator            |
| B2 (button 2) | avoid the pointed card (the SNES's Y, the GB's B)                     |
| UP            | toggle weapon mode — the SNES's Select, the GB's Select, on the d-pad |
| START         | begin a run, and restart after the end screen; port `$00` bit 7       |
| Pause         | not modelled: the GG has no pause line in this port's read            |

### Scope

In: the engine, the 20×18 layout, four card faces at 5×5 tiles with a 16×16 centre icon, the HUD, the
weapon-mode strip, the room's engagement list, the key legend, the title screen, the end screen, a
frame-boundary-safe VDP update (measured, not assumed), a cursor in the SAT, the layout probe.

Out, now, that the plan had in: **PSG sound effects.** They need a channel driver and an arbiter; the
PSG is write-only through `$7F`, the stereo mix is `$06`, and nothing in this port writes it, so the
emulator's audio channel measures silent. Recorded in Phase 12.

Out, deliberately, each a one-line entry in the record:

| Omitted                            | Reason                                                                                               |
| ---------------------------------- | ---------------------------------------------------------------------------------------------------- |
| SMS 256×192 layout                 | The GG shows 160×144; the port lays out for the window it has                                        |
| Palette fades, 32-colour gradients | The screen is read at its CRAM as the core reports it; ink and legibility are what the gates measure |
| PSG SFX and music                  | No channel driver in this port: the PSG is write-only, and the audio channel is silent               |
| Cart RAM save                      | A run is a run; no `TMR SEGA` SRAM bit, no mapper battery                                            |
| Mapper banking                     | 32 KB fits the fixed banks; the scaffold's `binaryBytes` is 32 768 with a whole game in it           |
| Gear-to-Gear 2P                    | One console; the emulator has one GG                                                                 |
| The border registers               | `$C0`–`$C7` set the frame's colour; not needed to draw the window                                    |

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
- [x] The VDP's real bases, from the core, on **this** port's registers (`R4 = R6 = 0x00`): BG tile
      data `$0000`, sprite tile data `$0000`, name table `$3800`, SAT `$3F00`/`$3F80`, 8×8 sprites
- [x] Probe: sizes of the state and every field the emulator checks (the OFF_\* list), `sizeof(void *)`
- [x] Probe: every pinned page's address **as the code computes it**, and the linker's `_DATA` extent
- [x] Probe: the calling-convention page — what a `uint16_t`, a `uint32_t` and a pointer argument
      actually arrive as, read back through a pinned page
- [x] Probe: the frame — where the vblank wait lands (scanline, via `$7E`), how many polls it costs,
      how many map bytes a row upload is, and what a whole-screen upload costs in scanlines
- [x] Record: sdcc version, the source list and flags, the crt0, the ROM's sha256, the emulator core,
      the header bytes — all printed by `tools/gg_rom.mjs`
- [x] Test: **the layout probe's values equal the constants in `gg_layout.h`**, read from the running
      emulator

### Phase 0 record

| Question: what is the toolchain, and what is the hardware? |                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                    |
| ---------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| toolchain                                                  | sdcc (Z80 family C compiler, **4.5.0**), sdasz80, sdld — romdev's WASM, nothing installed                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          |
| core                                                       | **genesis_plus_gx** (gpgx), `mediaKind: cartridge`, framebuffer **160×144**                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        |
| scaffold ROM                                               | 32 768 bytes, md5 `a22d69c7523e01e762486194b3734b96`, `TMR SEGA` at `$7FF0`, `$7FFA/$7FFB = E9 4B`, `$7FFC/$7FFD = 00 7C` — read at the time as "a checksum at `$7FFA`, a region byte at `$7FFC/$7FFD`"; the 8-bit layout (Phase 5's header record) puts the checksum little-endian at `$7FFA/$7FFB` — `0x4BE9` — the product code at `$7FFC..$7FFE` and the region byte at `$7FFF`, which this row never recorded                                                                                                                                                                                                 |
| this port's ROM                                            | 32 768 bytes; linked sha256 `e160f911ab1d5148…` (two builds, two paths, identical), after the header step `1af2676e08ea9b13…` (and the gate's own header step reproduces that sha, byte for byte)                                                                                                                                                                                                                                                                                                                                                                                                                  |
| runs                                                       | `verified: true` after 120 frames, 10 distinct colours, `#ffffff` over 79 % of the window                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                          |
| VDP bases, as the core reports them with `R4 = R6 = 0x00`  | BG tile data **`$0000`**, sprite tile data **`$0000`** (one 256-tile pattern table), name table **`$3800`**, SAT **`$3F00`** (Y, stride 1) and **`$3F80`** ((X, tile), stride 2), sprite size 8×8                                                                                                                                                                                                                                                                                                                                                                                                                  |
| window                                                     | 160×144 at hardware `(48,24)`; name-table col 6, row 3; **20 cols × 18 rows**, the GB grid                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         |
| tile format                                                | 8×8, **4bpp planar**, 32 bytes, four bitplanes a row, MSB the leftmost pixel — measured by `tools/gg_tile_format.mjs`: PLANAR 360/360 cells of the window, 24 non-blank tiles, every other layout 151/360 with 0 non-blank tiles; name-table cells 2 bytes                                                                                                                                                                                                                                                                                                                                                         |
| palette                                                    | CRAM 64 bytes, 32 entries, 4 bits a channel, entry low byte is r with g in its high nibble and entry high byte is b (the high nibble of the blue reads back 0); BG entries 0-15, sprite entries 16-31                                                                                                                                                                                                                                                                                                                                                                                                              |
| SAT                                                        | 64 slots: Y at `$3F00`+slot, then (X, tile) pairs at `$3F80`; `$E0` hides a slot, `$D0` **terminates** the scan; the VDP draws at Y+1, and `sprites({op:'inspect'})` reports that                                                                                                                                                                                                                                                                                                                                                                                                                                  |
| frame                                                      | 262 lines × 228 cycles; 192 visible, blanking 192..261; V counter `$7E`, H counter `$7F` (a write is the PSG)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      |
| frame boundary, measured                                   | **the `$BF` vblank flag's bit 7 is never raised on a Game Gear image in this core.** The port polled it and parked: PC `$02C4` (`in a,($BF)`, `rlca`, `jr nc,$2C4`) for hundreds of frames, A `$3E`/`$1F`, the probe's `frames` frozen at 166, the core drawing all the while, `verified: true` throughout. The wait reads `$7E` instead: leave the blanking, then reach 192, bounded at 20 000 polls, and publishes the polls (74..239 typical, max 661 over a run, and `vblank_spins` as a running wrapping `uint16`: 32 047 → 61 606 over 400 idle frames, so only its difference over a window means anything) |
| input                                                      | port `$DC`: UP DOWN LEFT RIGHT B1 B2 (active low); **START on port `$00` bit 7**; the core maps button 1 to `b`/`west`, button 2 to `a`/`east`                                                                                                                                                                                                                                                                                                                                                                                                                                                                     |
| crt0                                                       | `gg_crt0.s`: vectors, IM1 IRQ at `$0038`, SP `$DFF0`, `_DATA` zeroed, `_INITIALIZER` copied, `_CODE` from `$0100`                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  |
| work RAM, as the code computes it                          | `_DATA` `$C000` + **386** (asked of `sdld` in assembly, published by the probe), staged SAT `$D000`, probe `$D100`, staged map `$D300`, calltest `$DA80`, state `$DB00`, stack from `$DFF0`                                                                                                                                                                                                                                                                                                                                                                                                                        |
| pages are addresses, not annotations                       | SDCC's `__at` on a page placed the object at **`$0000`** with no warning and no link error — the sibling port's trap, reproduced here and answered the same way: every page is a literal address cast to a pointer, and the probe publishes what the code computed                                                                                                                                                                                                                                                                                                                                                 |
| one trap, in the donor                                     | the lint's **critical** `WILL HANG: uint8 loop counter 'i' with bound 768` at `main.c:74` is the scaffold's own comment _quoting_ the footgun, not code. The rule is real (SDCC z80 gives no warning for a wrapped `uint8` bound); the line number is in a comment block                                                                                                                                                                                                                                                                                                                                           |
| a build-shape trap                                         | romdev compiles every source as **one** translation unit (`/work/main.c`), so a file-scope `static` that shares a name with a struct member fails to resolve (`'_sat_dirty' not a structure/union member`); names are unique across the port's sources                                                                                                                                                                                                                                                                                                                                                             |
| not installed                                              | nothing. No host compiler, no host emulator; romdev's WASM toolchain and core                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                      |

## Phase 1 — the engine, byte-identical, and its tests

- [x] Copy `snes/src/game` into `gamegear/src/game`; **zero edits**, and the copy is a commit of its own
- [x] `tools/engine_sync.mjs`: every file's bytes equal the SNES port's, each hash printed
- [x] `test/test_rules.c` runs the SNES port's rules suite over this copy
- [x] `test/fixtures.c` reads `../snes/fixtures/cases.txt` — the same 878 shared checks
- [x] `tools/mutate.mjs` applies `snes/tools/mutants.tsv` to a **copy** of this tree, builds with
      the host compiler (the gate is host C), and runs `make gate`
- [x] Test: rules **153 580** checks, fixtures **878**, sync **8 files byte for byte**, UI **3 221**,
      mutation **159 mutants, 159 killed**, tree proven untouched after the run

## Phase 2 — art: 4bpp, 16 colours, and a gate that reads the ROM

- [x] `tools/make_art.py` generates the tile set as 4bpp planar bytes: the ASCII glyph set, four card
      frames, four 16×16 centre icons (four tiles each, doubled from their 8×8 spec, as on the GB),
      the suit silhouettes, the weapon, the potion, the cursor corners
- [x] The palette: BG entries 0–15, sprite entries 16–31, CRAM's 4-bit ramp, the suits coloured by
      kind — hearts red (entry 5, `#ee2222`), diamonds gold (6, `#ffcc11`), spades ink (3, `#000000`),
      clubs green (7, `#22aa33`), the cursor yellow (17, `#ffff22`)
- [x] `tools/check_art.py`: the tiles decode, no tile runs past the bank, the 16×16 icons' ink equals
      their 8×8 spec doubled, every glyph has ink, every inked pixel is readable against the palette
      entries it draws with
- [x] Test: **the art gate passes**, and the tile count is under the bank — **144 tiles of 256**, 8 192
      bytes, palette 64 bytes; the emulator's CRAM read back equals `assets/art.c` byte for byte
      (`tools/gg_cram.mjs`), 17 distinct colours, every level a multiple of 17

## Phase 3 — the screens

- [x] `src/ui/gg/screen.c` stages a 32×28 map in RAM and a SAT, and uploads in the vblank — the
      staged map, not the VDP, is the source of truth
- [x] The HUD, the room, the four faces, the weapon-mode strip, the engagement list, the legend, the
      title, the end panel; all wording on the state's fields
- [x] Redraw is diffed: the same state paints **zero map bytes**
- [x] `test/mock/`: the ports, the VDP, the counters, the pad in software; the screens and the shim
      compile on the host
- [x] `test/test_ui.c`: the whole matrix over the mock — every state, every action, the wording read
      back off the tiles, **each card face read back as its own rank and suit**, the 16×16 centre read
      back as all four cells, the cursor's four sprites, no line asking for more than 20 columns,
      map bytes bounded by the row stream, an idle frame writing nothing, sprite tiles in the bank
      the SAT reads
- [x] Test: **screens and UI green on the mock** — **3 221 checks** — with the face's rank, letter and
      centre asserted tile by tile, and the two frame facts the cartridge measured written as
      predicates: an idle frame uploads **no** sprite bytes, and the row stream finishes

## Phase 4 — the layout, pinned, and published

- [x] `src/ui/gg/gg_layout.h`: one file, the whole work-RAM layout — the staged SAT, the probe, the
      staged map, the state, the calling-convention page — all above the linker's `_DATA`, below the
      stack at `$DFF0`, asserted at compile time
- [x] The state is pinned on both halves, and `play.c` reaches it through a **constant cast to a
      pointer**, not `&symbol` in a module that only declares it (the GB port's measured trap)
- [x] The probe reports the layout, the state's numbers, the flush's cost in scanlines, the widest
      line, the map bytes and the counters, the vblank wait's polls, and its **own field offsets**, at
      a fixed byte
- [x] Test: **the probe's published addresses and sizes equal the constants**, read from the running
      emulator — probe `$D100` (394 bytes of the 512 reserved), staged SAT `$D000`, staged map
      `$D300`, state `$DB00` beside play.c's cast `$DB00`, `state_boot_match` 1, `sizeof(game_state_t)`
      75, `sizeof(void *)` 2, the 14 state offsets `0,1,2,15,16,20,21,65,66,67,69,70,71,74`, `_DATA`
      `$C000 + 386` clearing to `$C182` — below every page, above none of them

## Phase 5 — the ROM, measured on the emulator

- [x] `tools/gg_rom.mjs`: the manifest (every source, the crt0, `codeLoc 0x100`, the header step)
      **and** the emulator checks — `loadMedia` + `frame` + `memory` + `sprites` + the decoders
- [x] Header: `node gamegear/tools/gg_header.mjs` fills the 8-bit header at `$7FF0` — `TMR SEGA`, the
      `88` marker in the checksum field `$7FFA/$7FFB` (a little-endian field; the core reads it as
      `rominfo.checksum` = `0x5858`), product code `00 00 00` and version 0 at `$7FFC..$7FFE`, and
      leaves the build's `$7FFF = 0x7c` (country 7 GG International, range C = the 32 KiB range
      `$0000..$7FF0`) alone — it is the byte that selects the console. The sums are printed, not
      stored: `$0000..$7FF0` `0x2508`, whole image `0x2763`, slots `0x90e9`, banks `0x85a3` / `0xa1c0`,
      and `--sum` stores the range sum for a cart that wants a sum more than a marker. `--check` fails
      the link's own bytes: it leaves `0xb4 0x24`, so the field reads `0x24b4`, none of the sums.
      **The first version of this step wrote the Mega Drive's layout** — the checksum big-endian at
      `$7FFB/$7FFC`, the `88` split across `$7FFA` and `$7FFD` — and no gate noticed, because the core
      chooses the system from the **file extension** and checks no header checksum for a Game Gear
      image; the readers that notice are a BIOS, a header reader and a flash cart
- [x] The probe's page reads as the layout says; the staged map equals the name table the VDP draws,
      cell for cell — **0 of 576 cells** of the visible rows differ, at the title, in the room, after
      400 idle frames and after 12 cursor moves
- [x] The CRAM as the core holds it equals the palette the ROM wrote (64/64 bytes); the SAT equals the
      staged SAT (0 of 192 bytes)
- [x] A screenshot, decoded cell by cell against `assets/art.c`: the title, the HUD, the faces, the
      legend — 20 columns of text read back as text
- [x] Test: **every check on the ROM is measured, not asserted from source** — **21 checks** in
      `gg_rom.mjs`, each with the numbers it measured off `1af2676e…`, and the decoded screens spell
      the words they are supposed to: the title `SCOUNDREL / A CARD CRAWL / SEED 12345 / PRESS START`,
      the room `HEALTH 20/20 DECK 40` and the faces, the end panel `SCORE -172 / MONSTERS LEFT 172 /
SEED 3380 / THE AS HITS YOU FOR 10`

## Phase 6 — the window: 160×144, in hardware coordinates

- [x] Every sprite coordinate is a **hardware** coordinate: the visible region is `x ∈ [48,207]`,
      `y ∈ [24,167]`, and `sprites({op:'inspect'})` reports them in those terms
- [x] Test: **the cursor's four sprites sit at the pointed card in the window** — Y `64,64,96,96`, X
      `48,80,48,80`, tiles `12,13,14,15`, the corners of the card at visible `(0,5)`; the inspector
      reports the same at y 65/97 (the VDP draws at Y+1) with 60 slots parked at Y `$E0`; at the title
      all four are parked and the inspector reports 64 hidden — and hidden is `$E0`, never `$D0`, which
      ends the renderer's scan

## Phase 7 — the frame, measured

- [x] The probe's numbers: the scanline the vblank wait returns on (**193**), the polls it spends
      (74..239 in play, max 661, bound 20 000), and the scanlines the sprite-plane upload costs
      (**14**: 193 → 207 for 18 writes)
- [x] The map upload fits the blanking **as a row stream**: 2 rows (128 writes) a flush, entering at
      **193** and leaving at **232**, 29 lines inside 192..261; a deal's 16 dirty rows drain 2 a flush
      — 8 flushes — with `map_dropped` counting the deferrals (8 → 16 across a deal), and the map page
      against VRAM measures the stream in flight: the cells that disagree climb 92, 238, 255, 185, 195,
      195, 216, 228, 256, **266** of 576 over the ten frames after START and reach 0 once it settles;
      `flush_outside` — the frames whose last byte landed back in the picture — is **0** at the title,
      in the room, over 400 idle frames and through a run to death. **A streamed frame is not a VDP
      frame**: while a deal drains, the probe's `frames` moves 107 → 112 across 13 stepped VDP frames,
      each flush waiting its own vblank, so a screen change is ~20 VDP frames and the gate settles 60
      before reading the planes. The whole-screen budget measured 224 → 96 and grew that counter by
      four a screen
- [x] Test: **a frame runs the rules, draws and flushes in the blanking**; idle frames send 0 map bytes,
      0 rows and 0 sprite writes (`sat_flushes` 2 → 2, `sat_bytes` 24 → 24 over 400 frames, `frames`
      135 → 535); a frame costs **0.221 ms** of a 16.7 ms frame (`frame({op:'timing'})`, 300 frames,
      min 0.181, p50 0.194, p95 0.267, p99 0.342, exclusive, not noisy; the core renders on the CPU, so
      `gpuMs` says there is nothing to time); 900 frames of a live run pass `frame({op:'flash'})`
      (motion 0.00071, 1 region flash, 0 red, 0 fields, no flicker, hardest two-frame rise 0.197) with
      the 8 Hz control failing as it must (8, 8 red, 8 fields, flicker 0.211 at 8.0 Hz)

## Phase 8 — a game you can play, scripted on the cartridge

- [x] The manifest's checks drive the ROM: START, the row stream settling, the cursor, weapon mode
      (UP), engage (B1), a run to the end screen, in the tasks' order
- [x] The scripted run asserts through the **probe's published state numbers**, not a symbol table,
      and the same numbers off the state's own page
- [x] The end screen names the card that ended the run, on the same notation as the face — the name
      comes from `card_face`, the face's own spelling (see Phase 10: the raw rank reached a shipped
      screen and printed `THE 14S` for a card the face calls `AS`)
- [x] Test: **a scripted playthrough from boot to the end screen, health 20 → 0, measured on the ROM**
      — four B1 presses on seed 3 380 (the START of frame 95, the seed the panel prints): health 20,
      20, 20, 10, **0**; room 4, 3, 2, 4, 3; deck 40, 40, 40, 37, 37; engaged 0, 1, 2, 0, 1; the deck's
      and room's sums 4 964, 4 894, 4 886, 4 686, 4 546; `status` 2 at the fourth; score 65 350 →
      65 364, the bits of −186 → −172, the number the panel prints beside MONSTERS LEFT 172. Measured
      twice on the same ROM and identical. The dealt game reads 4 964 — the 44 **live** packed card
      bytes, once each — off the probe **and** off the page (the deck array's 44 slots add to more:
      `deck_length` is 40 of 44), and a second deal reads 4 495 + 469 = 4 964 with a different
      distribution, seed 875

## Phase 9 — gates, docs, honesty

- [x] `tools/gg.sh` runs the suites (`test`, `gate`), the art gate (`art`), the mutation gate
      (`mutation`), the manifest and header check (`rom`), and the screenshot, tile-format, probe and
      CRAM decoders (`shot`, `format`, `probe`, `cram`)
- [x] `gamegear/README.md`: what is done, what is open, and what each number is
- [x] Every claim in the README is traceable: engine copy → the sync test; "the screens draw the
      state" → `test_ui.c` over the mock; "the ROM draws a real game" → `gg_rom.mjs`'s checks
- [x] Test: **all gates pass, and no doc claims more than the gates measure** — the README's numbers
      are the checks' numbers, and the omissions the tooling cannot see past (PSG sound, cart-RAM
      best score, the SMS 256×192 layout, a real-device frame rate) are listed as absent, in the
      README and in Phase 12

## Phase 10 — the face, 16×16, measured (the GB port's Phase 10, on this hardware)

The Game Boy report is the player's: a suit silhouette in one 8×8 cell of a 40×40 face is hard to
identify. The GG draws the same face at 160 px wide with 4bpp colour, so the same fix is available
and the same gate can prove it.

- [x] The centre icon is **16×16**: four tiles, doubled from the 8×8 spec, in the bank the VDP reads
- [x] The face spells its suit as a **letter** — `2H`, `10S`, `KC` — the alphabet the HUD, the
      engagement list and the end screen already use (`suit_letter(card)`)
- [x] The engaged ring sits where the icon is not
- [x] `tools/check_art.py`: the 16×16 icons' ink equals their 8×8 spec doubled, per suit, in the
      palette it draws with
- [x] `test/test_ui.c`: the face read back as rank **and letter** and all four centre cells, the deck
      walked to prove the letter is the kind the rules use (potion H, weapon D, monster S or C)
- [x] One spelling for a card's name: `card_face` (rank as the face spells it — A, 2..10, J, Q, K —
      then the suit's letter), used by the faces, the weapon strip, the engagement list and the card
      that ends a run. The suite **asks the screens** for the name (`card_face`, `card_rank_face`)
      instead of keeping its own copy, so a screen that spells it a second way fails
- [x] Test: **a room decoded off a screenshot spells its cards** — measured `8D`, `10H`, `10C`, `QC`,
      each with its 16×16 shape under it — and the end screen names the killer in the same notation:
      **`THE AS HITS YOU FOR 10`** for the rank-14 spade that ended the run. The rule, caught on the
      cartridge: the build before printed `THE 14S HITS YOU FOR 10`, a card no face on the table says
      (the SNES port prints 11..14 as numbers and its faces do too, so that is its notation)

## Phase 11 — gates closed, docs as the measured truth

- [x] The five gates, run in one pass, with their numbers written into the docs: rules **153 580**,
      fixtures **878**, sync **8 files**, UI **3 221**, mutation **159 mutants / 159 killed**, and the
      ROM's **21** emulator checks
- [x] The emulator gate's checks, each with the value it measured, in `tools/gg_rom.mjs`
- [x] `README.md` and this file state the state of the port as the gates measured it, with the same
      numbers, and the omissions listed

## Phase 12 — later, and honest about being later

- PSG music (the port plays no sound: the PSG is write-only through `$7F`/`$06` and nothing here
  drives it), a colour-driven title shell, the border registers `$C0`–`$C7`, cart-RAM best score
  through the Sega mapper, SMS 256×192 support, and a Master System build

## Phase 13 — the cartridge in a player's hands: the console is chosen by the file name

- [x] Reported from RetroArch / Genesis Plus GX, `.gg` opened directly: "I can see the idea of the
      graphics, but they're all garbled up and the text is garbled too." The gates are green on that
      same core, so the report is about **which hardware the core is emulating**, not about this code
- [x] Read the core: `load_rom()` sets `system_hw` from the **extension** — `.gg` → `SYSTEM_GG`,
      `.sms` → `SYSTEM_SMS2`, `.sgx` → `SYSTEM_SG`, anything else → `SYSTEM_MD` — taken from the last
      four characters of the name it was given; the header's country nibble is read afterwards, for the
      region, and chooses nothing. Mega Drive mode reads the name table at `$4000` and colour at
      `$C000`, where this cart writes `$3800` and port `$BF`; Master System mode reads the tiles as
      **2bpp chunky** while the art is 4bpp planar — indices right, every glyph mangled
- [x] Fixed the real defect the investigation turned up: `tools/gg_header.mjs` had written the **Mega
      Drive's** header layout — the checksum big-endian at `$7FFB/$7FFC`, the `88` split across
      `$7FFA`/`$7FFD`, and the product code left reading `B7 58`, digits that are not BCD. The fields
      are the 8-bit layout's now: `$7FFA/$7FFB` little-endian carrying the `58 58` marker,
      `$7FFC..$7FFE` the product code, `$7FFF` untouched as the byte that selects the console
- [x] Test: the **21** emulator checks re-run on the new bytes with nothing new failing, the gate's own
      header step reproducing the cart byte for byte (`1af2676e…`), and the title screen from the new
      cart the same file as before (`11ece20e…`, decoding `SCOUNDREL / A CARD CRAWL / SEED 12345 /
PRESS START`) — the step is inert, which is its contract
- [x] `gamegear/README.md`: a section on the file-name rule — the source lines, the three modes side by
      side, why no dual-mode cart can exist (in Mega Drive mode the Z80's map does not reach the VDP's
      window, so the palette cannot be written from this code), and the checklist for a player: the
      **unzipped `.gg`**, **System hardware: `auto`** (a core-wide option that persists across games),
      **Game Gear Extended Screen: off** — the core's `viewport.y = (144 - 192) / 2` is the crop this
      layout's `VIS_ROW0` 3 was measured from
- [x] The gate's own count, stated as the manifest reports it: **18** checks. The docs claimed 19

## Phase 14 — the picture, looked at: the art was in a format the VDP does not read

- [x] The report, twice, from the same core every gate runs on: _"I can see the idea of the graphics,
      but they're all garbled up and the text is garbled too"_ — then, after a header fix that changed
      nothing — _"yes all graphics and text are still garbled. I can see that my button presses are
      doing things, but nothing is readable."_ Presses landing says the Z80's VDP writes are arriving,
      so the cart was drawing and the picture was not the game
- [x] Ruled out, by measuring rather than arguing: the four modes forced on this port's own
      genesis_plus_gx. `auto` and pinned `game gear` — 160×144, `verify: true`, the game; pinned
      `master system` — 256×192, **one colour `#000000`**, black, not garbled; pinned
      `mega drive / genesis` — 256×192, 97 % black, 1 452 pixels differing; `gg_extra` on — the game,
      extended into the border. None of them is the reported picture, so Phase 13's file-name
      checklist is true and was not the explanation
- [x] **The cause**: the art was encoded as **nibbles** — 4 bytes a row, 2 pixels a byte, low nibble
      left, the Master System's 2bpp **chunky** shape — while the pattern fetch reads **four bitplanes
      a row**, MSB left (`tile[row*4 + plane]`). The VDP read the bytes as planes: every glyph became
      two vertical hairlines with colour fragments between them, the tile indices — the layout —
      exactly right. `build/title.png` of the old cart is the picture; the title screen of
      `1af2676e…` is `SCOUNDREL / A CARD CRAWL / SEED 12345 / … / PRESS START`
- [x] **The gates that agreed with themselves**, which is the phase's real finding:
      `tools/gg_tile_format.mjs` scored **PLANAR 360 of 360 cells, 24 non-blank tiles** for the garbled
      build — it decodes the art bytes under the layout being scored, and the VDP decodes the same
      bytes under the layout the VDP reads, so a full score is **guaranteed for any bytes** and measures
      the hardware's layout and the map's indices, not the art. `tools/check_art.py` decoded the bytes
      with the nibble reading and compared them to the canvas, so the round trip closed on the encoder's
      own assumption: encoder, decoder and gate were one assumption. `gg_hardware.h`'s `TILE_BYTES`
      comment stated the disproved format ("2 pixels a byte, low nibble = left pixel") while `assets/art.h`
      stated the real one — two documents, both quoted, one of them a lie about the bytes
- [x] Fixed: `make_art.py:encode` writes bitplanes a row; `check_art.py:decode` **inverts PLANAR** and
      compares to the canvas (the third party: not the bytes), and to `gb/tools/make_art.py` shape for
      shape; `gg_hardware.h` states the format the hardware reads; `gg_tile_format.mjs` carries a
      paragraph on what its score does **not** prove, in the file that learned it
- [x] Test: the fixed art gate **fails 31 checks against the old bytes** — the bytes-equal-the-generator
      check, "all 96 glyphs decode to the shape gb/tools/make_art.py draws", the four suit silhouettes,
      the four 16×16 faces, the suit letters, the 12 frame pieces, the wall, the slot, the ring — and
      passes on the new ones (144 inked tiles, 112 free, 64 palette bytes)
- [x] Test: the ROM re-measured, `1af2676e08ea9b13…` (link `e160f911…` twice, and the gate's own header
      step reproduces the cart byte for byte): **21 checks**, 360/360 cells with 24 non-blank tiles,
      CRAM 64/64 with 17 colours, map 0 of 576 cells, SAT 0 of 192, `flush_outside` 0 at the title, in
      the room, over 400 idle frames and through a run to death, `vblank_waits` = `frames`
      (107 / 148 / 145→545), boot ≈28 emulated frames (0 / 2 / 12 / 102 at 20 / 30 / 40 / 130),
      sums 4 555 + 409 = 4 964 and 4 491 + 473 = 4 964, a scripted seven-press run to `status` 2,
      timing **0.250 ms** mean, flash `checkOk: true`
- [x] Test: **the screenshots are looked at**, and the manifest's screen check says so in its `how`:
      the title, the room (`9D 6D 5S KS`, the green clubs, the yellow cursor box) and the end panel
      (`YOU WERE SLAIN / SCORE -161 / … / THE 7C HITS YOU FOR 4`) — a decode is a string match on the
      picture and was true of a screen no human could read
- [x] Flash, stated with its number: the run's **motion is 0.00030** and the tool's default `minMotion`
      is 0.0005, so with the default bound **the run fails the check's own "the frames hardly change"
      guard** — recorded, not hidden: the guard is calibrated on the picture's churn, and a legible
      card room churns less than the garbled build did (that one measured 0.00071: hairlines and colour
      fragments move more pixels than a glyph). The bound is set to 0.0002 for this check, the play is
      proven by the 35 delivered presses and the state they leave (deck 40 → 34, `status` 2), and the
      control fails as it must (8 flashes a second, flicker 0.216 at 8.0 Hz)
- [x] Found while reading the end panel: the **seed printed signed**. The chain narrowed the engine's
      `uint32_t` to `uint16_t` three times (`play.c`'s `seed_shown`, `screen_show`'s parameter,
      `shown_seed`) and printed it through the signed formatter — measured `SEED -31003` for a seed whose
      low 16 bits are `0x869D`. A seed has no sign, and the suite's check was `line_has(9u, "SEED")`:
      the label, which a minus sign satisfies. The chain is `uint32_t`, `sb_uint` prints it, the panel
      prints `SEED 2197328771` beside `SCORE -161`, and **5 new UI checks** pin the digits
      (`SEED 60000`, `SEED 4294967295`, `SEED 12345`, no `-` on the seed row, `-` on the score row):
      UI **3 216 → 3 221**. **The same defect is on the Game Boy port** — `gb/src/ui/gb/screen.c` has the
      identical `(int16_t)shown_seed` in both seed lines, with the same label-only suite check. Not
      fixed here: this branch is the Game Gear port, and the GB port's gates, ROM hash and docs are its
      own commit. Recorded so it is not lost
- [x] `diag/diag.c`: a second cartridge for a player whose screen is garbled — the same `display_init()`,
      the same `$0000` bank, the same planar format, the same 2-row budget, no game code. A 16-tile
      bar (16 colours on a core reading planes, stripes on one reading nibbles), a strip of tiles that
      disambiguate the layouts, and `$BF` / `$7E` / frames / START printed as glyphs. Its VRAM
      round trip is printed as two bytes, not a verdict, because genesis_plus_gx answers `0x00` for a
      VDP data-port **read** on a Game Gear image — measured in the mode where the picture is perfect.
      Measured: `BF` `0x9F` with bit 7 `SEEN`, `$7E` 89, 16 pens in 16 colours, `verify: true`,
      15 distinct colours, sha `4db6c8b5…`. **The decoder caught this cart's own layout defect**: its
      cells went to name-table column `col`, not `col + VIS_COL0`, so it drew `HW DIAGNOSTIC` six
      columns into the left border and two of the 16 pens fell off — the fix is the offset, the proof
      is the decode printing `...HW.DIAGNOSTIC....` across the window's 20 columns
- [x] Gates on the fixed tree: rules **153 580**, fixtures **878**, sync **8 files byte for byte**,
      UI **3 221**, mutation **159/159**, the art gate, `npm run check`, and the ROM's **21** emulator
      checks (the count moves when a check is added: 19 claimed, 18 measured, 21 now)

## Phase 15 — one engine for three cartridges: a rules fix is one fix

The Game Gear's engine was a copy, and so was the Game Boy's, and the copies were kept honest by a test
that compared bytes. The question the research folder asked (`research/common-library/`) was how much
of that duplication can go; the answer, measured, was 5 272 lines in 11 files, and the phase that
moves it costs one commit's risk. This is that phase, and the Game Gear is one of the three carts it
is measured on.

- [x] `common/src/game` — 8 files, 552 lines, sha256 `8e284c72dc8498b4…` — **the** engine, compiled by
      65816 (PVSnesLib's 816-tcc), sm83 (SDCC) and z80 (SDCC). The three copies are deleted; 22 files
      and 5 272 redundant lines leave the tree, 5 472 lines in all with the two superseded
      copy-comparison scripts (61 and 65 lines).
- [x] `common/test` — `test_rules.c` (1 340), `fixtures.c` (671), `test.h` (73): one rules suite and
      one shared-scenario runner, compiled by all three ports. The suite includes the engine as
      `"../src/game/cards.h"`, which resolves against the _suite's_ directory, so the same file builds
      for every port; the ports add `-I../../common` for their UI's `"src/game/game.h"`.
- [x] **The cartridge hashes did not move, and that is the phase's whole acceptance test.** Game Gear
      `1af2676e…` `cmp`-identical, 32 768 bytes, built from the shared tree by the same manifest;
      Game Boy `28a695bb…` `cmp`-identical; SNES `ae5cb00a4f0d8f54…`, 262 144 bytes, from a **clean**
      container build. A source's location cannot move a byte, because the toolchain is deterministic
      and no ROM source embeds a path.
- [x] The gates, all three ports, on the shared tree: rules **153 580** × 3, fixtures **878** × 3, UI
      **3 221** GG / **624** GB / **65 112** SNES, and the mutation gate **159 mutants, 159 killed, 0
      survived** in each port — each gate mutating one engine file. The SNES suite ran in its own
      container, which is the toolchain the port ships with.
- [x] `common/tools/engine_sync.py`, the ban, in every port's `make test`: no port tree owns an engine
      or suite file, and every port's build file must name the shared tree. Two things it caught, both
      real: `snes/src/game/rng.h` **reappeared** mid-session (the tree is under Syncthing, which has
      restored deleted files before) — the old comparison gate would have printed `identical` and
      called that a pass; and the SNES container has **no node**, so the gate is Python, because a gate
      that cannot run in the port's test command is a gate that does not run (`Error 127` said so).
- [x] The SNES build's two real discoveries, both written in `snes/Makefile` and in
      `research/common-library/02-constraints.md` §2.5: PVSnesLib globs `$(SRC)` by string
      concatenation, so a list yields the bare word `src`, which matches the directory and silently
      drops the port's own sources from the build (the word reached the generated `linkfile`); and
      `%.sfc: $(OFILES)` is expanded at the include, so sources added afterwards sit in the `linkfile`
      and never get built — `LOAD_FILE_DATA: Could not open file "../common/src/game/cards.obj"`, with
      the port's stale objects linked. The container mount is now the repo root, with `-w /src/snes`
      and `-w /src/snes/test`.
- [x] `census.py` gained `--then=<rev>`: it reads the trees out of git, so the pre-migration numbers
      stay re-runnable after the files move. That re-measurement corrected this folder's own
      denominators — the ports carry **31 066** tracked lines (**26 166** of code and tooling), so the
      redundancy was **17.0 %** and **20.1 %**, not the 16.8 % and 20.2 % a working tree with untracked
      build output printed. The redundant count itself, 5 272, is the same in both.
- [x] Open, on purpose: phase 0 (the ABI assert header — the shape is settled, `sizeof` asserts under
      `__SDCC`, offsets measured by the probe, because SDCC will not fold `offsetof`) and phase 3 (the
      fixture oracle's home; it is shared by reference today, so moving it is cosmetic).

## Phase 16 — one layout, asserted on three compilers: the state is 75 bytes here and 76 there

Phase 15 made the rules one file for three cartridges. A rules bug is now one fix — and the _shape_ of
the rules was still prose: the state's field offsets typed by hand in two ports' layout headers, the
widths asserted by two of three ports, and the SNES port's own emulator gate typing offsets in TOML. The
defect that shipped `SEED -31003` is a width defect, so phase 0 of `research/common-library/` — pin the
ABI — is the phase that closes the class. It landed, and it found a divergence on its first build.

- [x] `common/src/game/scoundrel_abi.h` — the layout published once and asserted on the compiler that
      owns it: **42 asserts**, 27 compiled by each handheld build, 22 by the SNES's. Widths (`uint8_t` 1,
      `int16_t` 2, `uint32_t` 4 — the seed's type — `player_t` 16, `ROOM_SIZE` 4, `DECK_SIZE` 44), the
      state's size, the pointer and arithmetic widths, and a **chain** proving the published offsets add
      up: each is the one before it plus a `sizeof` or an array length, and the last field ends at the
      size. Included at the end of `game.h`, so every translation unit that sees the engine sees the ABI.
- [x] **The finding.** 816-tcc sizes an `enum` as an `int`: `game_status_t` is **2** bytes there and 1 on
      SDCC's 8-bit ports, so the SNES's `game_state_t` is **76** bytes, not 75, and every offset from
      `score` up is one higher — `score` +68 against +67, `engaged_count` +75 against +74. Two comments
      in this tree (here, and in `gb/src/ui/gb/gb_layout.h`) claimed the 65816 made an `enum` one byte
      and the state 75 "on both": **measured false**, corrected in place. The Game Gear's layout is the
      handhelds' and is unchanged; the SNES port's own README had 76 right all along.
- [x] The assert spelling, chosen by measurement, not by taste. The textbook
      `typedef char name[(cond) ? 1 : -1]` is a hard error on 816-tcc and on gcc and **silent on SDCC** —
      the compiler that builds two of three cartridges. The `switch (0) { case 0: case (cond): }` trick is
      a real SDCC error and lives in a function body, and SDCC **emits the unused static function**: the
      Game Gear ROM moved at byte 290. What landed declares at file scope and never defines —
      `extern char sc_check_player_size[(cond) ? 1 : 2]; extern char sc_check_player_size[1];` — identical
      declarations when the fact holds, a constraint violation when it does not, **zero bytes of code**.
      SDCC also gets a `_Static_assert`, whose warning quotes the assert's name.
- [x] The teeth, shown in all three builds with one condition flipped false (`player_t == 17`): SNES
      `scoundrel_abi.h:157: error: invalid array size`, build stops; Game Gear and Game Boy
      `warning 215: static assertion failed: "player_size"` then `error 91: extern definition for
'sc_check_player_size' mismatches with declaration.`, build stops; the host, asked as a cartridge
      with `-DSC_TARGET_CART`, `error: conflicting types for 'sc_check_player_size'; have 'char[1]'`.
- [x] Three gates read the published numbers, all measured green on the current carts.
      `snes/tools/abi_probe.sh` prints 816-tcc's widths out of its own `.ps` (the measurement behind the
      finding above). `gamegear/tools/gg_probe.mjs` now compares the **cartridge's** published
      `off[14]`, `state_size`, `status_size` and `sizeof(void *)` against the header's, and exits 1 on a
      mismatch: **14 of 14, and 75 / 1 / 2**, from the cart in the emulator; breaking `SC_OFF_engaged`
      turns it red (`defect: engaged: header 72, cartridge 71`).
      `snes/tools/manifest_offsets.py` names every `ui_game+N` in the five luna manifests — **37 asserted
      keys, 12 distinct reads, 12 of 12 named**, extents derived from the list itself, so `engaged[2]`
      and `score.high` are names and not mysteries — and runs as `make manifest-test`; `ui_game+76` fails
      as outside the state, a comment that leads with a field the byte is not fails, and a copied
      handheld number prints as `status.high (the handhelds' score here)`.
- [x] Nothing moved, which is the acceptance test: `.gg 1af2676e…` and `.gb 28a695bb…` `cmp`-identical to
      the committed carts (build plus each port's header step), `.sfc ae5cb00a…` from a clean container
      build. Suites: rules **153 580** × 3, fixtures **878** × 3, UI **3 221** GG / **624** GB /
      **65 112** SNES. Mutation gates: **159 mutants, 159 killed** in each port, with the header in the
      tree. The `sync-test` ban now reports the shared tree as **9 files, 817 lines, sha256
      `848312bf9208f9a4…`** — the header is the ninth.
- [x] Open, in this phase's name: the Game Boy port has no probe **decoder**, so its probe's published
      offsets are recorded in `gb/README.md` and gated nowhere. The chain asserts them on sm83 at compile
      time and that cart is byte-identical to the one whose numbers were recorded; the gap is a script,
      and `gamegear/tools/gg_probe.mjs` is the model. And the seed print itself — the formatter that
      narrowed the width — is in the 8-bit kernel, which is phase 5's to move and fix.

## Phase 17 — the seed on the Game Boy's panel is the seed its run was dealt from

Phase 16 pinned the widths; the defect those widths describe was still on one cartridge. The seed
print was copied with the screens when the engine was copied, and only the Game Gear's copy got fixed:
the Game Boy's `shown_seed` was a `uint16_t` printed through the screens' **signed** formatter, so a
run dealt from 4 055 629 249 printed `SEED -575` on the end panel. Its suite's check was
`line_has(9u, "SEED")` — the label, which `-575` satisfies. On branch `gb-seed-print`, measured on the
cartridge before and after.

- [x] The fix, in the Game Gear's spelling: `gb/src/ui/gb/screen.c`'s `shown_seed`, `play.c`'s
      `seed_shown`, `screen_show`'s parameter and `play_seed()` are `uint32_t`, and a `sb_uint` prints
      the seed with no sign. `sb_num` keeps its `-` for the numbers that are quantities (score, health,
      damage). Stale prose went with it: both handhelds' `seed_of` comments said "the title shows the
      seed's low 16 bits", which stopped being true when the Game Gear was fixed.
- [x] The suite pins **digits** now, as the Game Gear's does: `SEED 60000`, `SEED 4294967295`,
      `SEED 12345` on the title, and on the end panel a signed `SCORE -` beside a seed line with **no**
      `-`. **629 checks, up from 624**; rules 153 580 and fixtures 878 unchanged. Teeth, measured by
      putting the old formatter back at the title line: `2 of 629 checks failed`,
      `line_has(9u, "SEED 60000")` and `line_has(9u, "SEED 4294967295")` — and the build fails
      outright (`-Werror=unused-function`) when both sites go back, which is its own guard.
- [x] **The bytes move, and that is a fix, not a phase.** `gb/scoundrel.gb` is
      `bd0f4c7b1a10297e…` (32 768 B, global checksum `0xcd3b`; the header checksum `0x04` covers only
      $0134..$014C and did not move). The pre-fix commit rebuilt in a worktree reproduces
      `28a695bb4b97d2df…` byte for byte, so the new hash is the change and not the toolchain. The Game
      Gear's cart is **unchanged** (`1af2676e…`, comment-only edits) and its suite is 3 221; both
      handheld mutation gates still kill **159 of 159**.
- [x] The gate is an A/B, because one screenshot proves nothing here: the same script on both carts —
      START pressed on the port's frame 7, so the game is dealt at frame 8, `seed_of(8)` =
      4 055 629 249, whose low 16 bits are 64 961, the number the probe page publishes (its entries are
      16-bit). The run is identical on both — three presses, health 17, 4, 0, room 3, 2, 1, engaged
      1, 2, 3, `status` 2, score 65 350 (−186), deck_sum 4 493, room_sum 7, killer `6S`,
      `verified:true`, the decoded panel with 0 unmatched cells — and the panels differ exactly where
      the defect was: `SCORE -186` + `SEED -575` on the old cart, `SCORE -186` + `SEED 4055629249` on
      the new one. Under 32 768 the two agree (the title's 12 345), which is why the title never looked
      wrong. New gate check: **"the seed on the panel is the seed the run was dealt from"**, and
      `gb/tools/gb_rom.mjs` now lists **20** checks.
- [x] The rest of the Game Boy gate, re-measured on the fixed cart: probe `0x5C4B` / 313 / 75 / 1,
      probe `$D100`, staged OAM `$D000`, map `$D300`, state `$D800` = the published pointer, the 14
      state offsets `0,1,2,15,16,20,21,65,66,67,69,70,71,74`, `map_dropped` 0 and `map_requeued` 0; the
      room's cursor box at y 56/88, x 8/40, tiles 12..15 and hidden on the end screen
      (`0 8 12 0 …`); title text unchanged with `SEED 12345` and `widest` 17, room 20, end 20 — the
      15-cell seed line pushed nothing off; 400 idle frames with `paints` 2 → 2 and
      `map_flush_bytes` 0; a frame 0.162 ms mean of 16.7 (min 0.123, p95 0.180, max 0.443), exclusive
      and quiet; `frame({op:'flash'})` over 900 playing frames `verdict:'ok'`, `checkOk:true`, control
      failing as it must, 0 flashes, 0 fields, no flicker. Two honest notes: the VRAM-vs-staged-map
      comparison over a **32×18** window reads 216 cells of difference (the 12 columns right of the
      20-column screen) on the fixed cart **and** on the pre-fix cart at every mark, so the recorded
      0-cell claim belongs to a narrower window than the one I measured; and the calltest page's `a`
      4 660 and `b` 222 re-read as recorded, while my reading of its `p`/`done` fields did not land, so
      that check is not re-claimed here.
- [x] Open, unchanged by this phase: the Game Boy still has no probe **decoder** script (phase 16's

## Phase 18 — the cartridge is an output: `scoundrel.gg` is untracked, and built from source

- [x] The defect was the tracked binary. `gamegear/scoundrel.gg` was committed as "the ROM of
      record", which made a file in the tree the artifact, and the hash a claim about that file
      rather than about a build — and made this port's cartridge the odd one out, since `gb/*.gb`
      and `snes/*.sfc` have always been outputs. `git rm --cached` took `scoundrel.gg` and
      `gamegear/diag/scoundrel-diag.gg` out of the index, and the two `!` negations are gone from
      `gamegear/.gitignore`: `git check-ignore -v` reports both paths against its `*.gg`, line 7.
- [x] Untracking is lossless **because the tree's ROM was the committed ROM**, measured first:
      `sha256sum gamegear/scoundrel.gg` and `git cat-file blob HEAD:gamegear/scoundrel.gg` hashed
      to the same `1af2676e08ea9b13…`, 32 768 B, and `git diff HEAD` on the path was empty. The
      file stays on disk, and a fresh clone builds it. The blobs stay in history: an older phase's
      cart is one `git cat-file blob <rev>:<path>` away. The repo does not get smaller, and needs
      not.
- [x] The rebuild is a command, not an implication: `./gamegear/tools/gg.sh rom` prints the
      manifest `tools/gg_rom.mjs` records — romdev's WASM SDCC 4.5.0, `gg_crt0.s` at codeLoc
      `0x100`, the four source units — and then runs `tools/gg_header.mjs --check`, which fails a
      ROM that has not had the step that makes the image a Game Gear cartridge. The diagnostic
      cart's recipe is printed by `tools/gg.sh diag`: `diag/diag.c`, `gg_runtime.c` and
      `assets/art.c`, the same manifest shape as the game.
- [x] The documents that leaned on the tracked cart, changed in this commit: `AGENTS.md`'s
      cartridge rule (no cartridge is in git, so a `git diff` claim about one is vacuous; the
      claim is `sha256sum` against the record, and the build is the manifest plus the header
      step), `README.md`'s "to play it" line (build it first), and `gamegear/.gitignore`'s own
      comment, which named the ROM of record as the exception. `README.md`'s engine-sync line is
      corrected here too: it claimed "8 files, byte for byte against the SNES port", the
      pre-migration compare, where the ban measures 9 files, 817 lines, `848312bf…` today.
- [x] Green on a tree that does not carry the cart: `make -C gamegear/test test` gives 153 580
      rules, 3 221 UI, 878 scenarios and the ban above; `npm run check` gives typecheck, lint,
      Prettier and 187 Vitest tests. Nothing reads a cartridge out of git: `tools/gg_rom.mjs` is
      the record, and `tools/gg.sh rom` reads the ROM in the tree.
- [x] Not rewritten: the dated claims in phases 15-17 that compared a built cart "byte-identical
      to the committed carts" were measurements on their dates. This phase is the date on which
      that sentence stopped describing the tree.
- [x] **The record's hash is a build of this tree, measured today**: the manifest `gg.sh rom`
      prints, built by romdev to `/tmp/gg-fresh/scoundrel.gg`, is 32 768 B at `e160f911ab1d5148…`
      from the link, and `tools/gg_header.mjs` on that file lands it on **`1af2676e08ea9b13…`** —
      byte for byte the cart that was in git, and the hash the record quotes. The tree's cart is
      untouched, and `tools/gg_header.mjs --check` passes it. Untracking is therefore a real
      handoff: the recipe reproduces the artifact, not merely claims to.
- [x] The fresh build found a defect, and it is fixed here. `gamegear/build/manifest.json` is the
      handoff file `tools/gg_rom.mjs --json-out` writes for the runtime that drives romdev, and it
      was **stale**: it named `gamegear/src/game/cards.c` and its three siblings, paths phase 15
      deleted. Nothing noticed, because it is a gitignored artifact and `gg.sh rom` only printed the
      recipe. `gg.sh rom` now runs `--json-out` before it prints, so the manifest on disk is this
      tree's — measured: every source it names exists, and the four engine entries are
      `common/src/game/*.c`. It was a trap for whoever built next: the stale manifest compiles the
      **pre-migration** engine, which is byte-identical, so a build from it would have reproduced
      `1af2676e…` and proved nothing — a gate that cannot pass a bug cannot catch one.
