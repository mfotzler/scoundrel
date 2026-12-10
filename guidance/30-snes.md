# 30. SNES port

Answers: **what does a 65816 C port look like, what does the chip require of you, and what breaks
silently?** Per-platform source of truth: romdev's own `platform({op:'doc', platform:'snes',
name:'mental_model'})` and `name:'troubleshooting'`, plus the hardware references in
[`links.md`](links.md). Every Scoundrel figure below is labelled with its file:line and the date
2026-12-10; none of them is a baseline for your game.

## 1. Toolchain

- SDK: **PVSnesLib** (Scoundrel pins 4.8.0: URL + `sha256sum` recorded, `snes/README.md:422-424`),
  outside the tree, with `PVSNESLIB_HOME` / `SNES_SDK=` overrides.
- Compiler: **816-tcc** (C99-like, quirky) + `816-opt`, assembled by `wla-65816`, linked by `wlalink`.
  `.c` files go through 816-tcc, `.asm` files go straight to wla.
- C dialect: **`int` is 16-bit**, `uint32_t` is `unsigned long long`, no floating point, declarations
  at the top of a block (`snes/README.md:695,324-626`).
- Everything builds in the repo's container (Scoundrel: Arch + `make` + `gcc` + `cmake flex bison
patch git which`, `SNES_TASKS.md:348-349`), including `fmt-check`, because the host has no
  `clang-format`.
- The SDK's binaries carry an **x86-64 ISA claim**. On an x86-64-v2 CPU the first tool fails with
  `CPU ISA level is lower than required` (exit 2) and the second dies by **signal** (exit 132, "Illegal
  instruction (core dumped)"). `readelf -nW <bin>` is the pre-flight. Building the SDK from the same
  pinned sources with `CC="gcc -march=x86-64-v2"` yields a chain that runs on v2, v3 and v4 alike, and
  its cartridge is byte-identical to the zip's (`snes/README.md:356-391`).
- **Two traps in that SDK build, both ending in exit 0:** `make -j8` races on one generated
  `comp_defs.asm` (the run reports success with all four ROM modes sharing one `crt0_snes.obj`), and a
  command-line `CC=` lands on the variable where 816-tcc belongs (the library comes out empty, 0
  `816-tcc` lines, exit 0). Both are caught by **checks on the artifacts**, not on the log: distinct
  per-mode object hashes, and "816-tcc ran" (`SNES_TASKS.md:397-408`).
- The SDK checkout **is** `PVSNESLIB_HOME`, because the SDK's `compiler/Makefile` hard-codes
  `BIN_DIR := ../devkitsnes/bin`. Serialise the `tools/` step: its sub-Makefiles append to one shared
  `../libbase.a`.

## 2. The chip, with the numbers that bind

Scoundrel's figures are examples of the shape; the hardware numbers come from
[snes.nesdev.org](links.md) and are labelled as external.

| Surface      | The rule, and the number that bites                                                                                                                                                     |
| ------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| CPU          | 5A22/65C816 @ 1.59 MHz (3.58 MHz with FastROM); 128 KB WRAM + 64 KB VRAM (external)                                                                                                     |
| Sprites      | 128 sprites/frame in a 1 024-byte OAM table, **4 bytes per entry**, so sprite _n_ is at id _n_ × 4                                                                                      |
| Sprite tiles | the layer addresses **one 16 KB block** (`REG_OBSEL = address >> 13`); a 4bpp 16×16 tile is 128 B → **128 tiles max**                                                                   |
| BG tiles     | one 16 KB block per BG; a map cell is 2 bytes (tile number, attribute) and **the tile number is 8 bits**, so 256 numbers, all of them                                                   |
| Palette      | CGRAM, 16 colours per palette, 15-bit BGR (`$7FFF` = white); a 4bpp tile carries no colours — the palette offset in the OAM entry is what makes two identical tiles two different cards |
| Text layer   | 32×32 tiles, 8 px cells; a text map cell is 2 bytes (index = ASCII − 32, attribute)                                                                                                     |
| Sentinels    | a `$FF` sentinel can pack as a real value: Scoundrel's `CARD_NONE` is `$FF`, which decodes as a club, is `is_monster()` true, and has rank 65 (`snes/README.md:204-207`)                |
| Margins      | the text print refuses column 31, so a one-column right margin is a UI invariant (`snes/README.md:195-196`)                                                                             |

## 3. VRAM: the overlap nobody warns you about

The SDK's text console has **its own** VRAM defaults, and they sit inside the sprite tile block:

- `consoleSetTextGfxPtr` / `consoleSetTextMapPtr` must be set **before** `consoleInitDefaultText`, and
  must match `bgSetGfxPtr` / `bgSetMapPtr`. Its defaults (`$0800`) land inside the sprite tiles, and
  are not what BG0 reads (`snes/README.md:185-188`).
- The addresses you pass are **VRAM words**; the chip's addresses are double them. Pass `$4000`/`$6800`
  and the font is really at `$08000`, the map at `$0D000`, and `$4000`/`$6800` hold nothing. Your VRAM
  asserts must use the **doubled** addresses (`snes/README.md:191-193`).
- Sprite tiles live in a **grid 16 tiles wide**: a 16×16 tile _N_ is built from grid slots
  _p_, _p_+1, _p_+16, _p_+17 with _p_ = (_N_/8)×32 + (_N_%8)×2. Background tiles use the plain grid
  (_N_ × 32), **not** the sprite grid. Mixing the two is silent.

## 4. The trap that cost the most: pointer arithmetic on sizes

> **Upload sizes are literals, never `&end - &start`.**

816-tcc evaluates a far-pointer difference **byte-wise** (the pcode is
`lda.b tcc__r0 / sbc.b tcc__r1 / sta.b tcc__r0`), the constant folder keeps only the low byte, and the
caller pushes the neighbouring zero-page byte as the high half. For a 16 384-byte tile pool that turned
a tile DMA into a 24 KB copy of ROM over VRAM. The SDK's own demos are safe only because their art is
small (`snes/README.md:175-181`).

So: the generator publishes `ART_TILE_BYTES` / `ART_PALETTE_BYTES` as literals, and the generator
**checks them against the files it wrote**. Same rule for sprite indices: OAM sprite _n_ is _n_ × 4, and
passing plain numbers writes half an entry into the neighbouring sprite (every SDK example with more
than one sprite multiplies by 4).

## 5. Frame budget

The default VBlank handler copies the **whole 2 KB text map** on every VBlank where the dirty flag is
set, and the console's draw function sets that flag _and_ runs `vsprintf` per line. Redrawing ~30 lines
every frame spans frames, so each VBlank flush catches a half-drawn map: **visible flicker**. The fix,
in the order it worked (Scoundrel `snes/README.md:105-127`, and its suite asserts it: 20 idle frames →
exactly one flush, each input → exactly one flush, a full playthrough never flushes more times than it
presses buttons):

1. **Redraw only on visible change.** Idle frames draw nothing and flush nothing.
2. **Write tiles directly**, not through the console's formatted print: a full redraw costs a few
   thousand cycles instead of tens of thousands of `vsprintf` calls, so it fits in one frame.
3. **FastROM** (`export FASTROM := 1`): slow-ROM memory waits eat about half the VBlank budget.

Measured discipline: DMA→VRAM byte counts per frame (`0` written while the screen is drawn over 26 816
/ 28 864 / 30 912 / 30 912-byte frames, `snes/README.md:529-535`), the worst frame at the 1 024-word
bound, and a profile over ~1.33 M instructions that named `WaitForVBlank` at 40% (the idle spin, as it
should be) and the divisions 816-tcc generates for `%` at ~15%. **Name the cost centres with numbers,
and the biggest one will be your idle wait.**

## 6. Art pipeline

Do **not** use the SDK's `gfx4snes`: it dedups identical 8×8 tiles and reorders the pool, which
silently shifts every tile number out from under your header, and it sorts its `.pal` by colour
frequency (`snes/README.md:145-147`).

Own the format and gate it (Scoundrel: `tools/make_art.py` + `tools/artcore.py` draw every tile in pure
Python, write `cards.pic` / `cards.pal` / `cards.png` / `assets/art.h`; `tools/check_art.py` is the
gate):

```sh
make -C snes check-art        # the art gate; `make test` runs it before the C tests
```

The move that makes the gate real: it **encodes two sheets that ship with the SDK and compares with
the shipped `.pic` byte for byte** (`snes/README.md:147-149`), and it fails if the pool overflows
16 384 B, because an overflow wraps tile numbers and renders as aliasing garbage. The generator checks
the byte counts it publishes. The header pins the tile numbers, and the data `.asm` only _names_ the
`.pic`/`.pal`, so **make cannot see that the object embeds them** — declare the prerequisites
explicitly (`cards_data.obj: assets/cards.pic assets/cards.pal`) or a regenerated sheet never reaches
the ROM. Scoundrel's suite proves the same thing from the other side: eight full playthroughs re-check
the art while performing **zero** VRAM/DMA writes.

Budget, as a shape: the sprite block is 16 384 B, a 4bpp 16×16 tile is 128 B, so the pool caps at 128
tiles (Scoundrel: 125 — 30 faces drawn twice at 32×32, 3 frame tiles, blank, cursor — with two faces
**shared on purpose** and re-coloured by the OAM palette offset, `snes/README.md:150-162`).

## 7. Formatting: a red gate that is not your fault

The container image is rolling, so its `clang-format` moves. Scoundrel measured 2026-12-10 at HEAD:
`clang-format 23.1.5` reports **4 055** diagnostics over **17 files** and `make fmt-check` exits **2**,
byte-identical on a toolchain branch, with the note "not measured: how many bytes a reformat moves,
and which clang-format produced the current spelling" (`snes/README.md:833-842`).

Treat that as a **known-bad with a measured number**, in the port README, not as a red gate:

- keep a `.clang-format` in the tree (without one, the formatter rewrites ~2 500 hand-aligned lines to
  LLVM style),
- record the formatter's version with the number,
- do **not** run the autoformat on a whim: it moves the bytes of every ROM, and the ROM is the claim
  ([`40-cartridge-of-record.md`](40-cartridge-of-record.md)).

## 8. luna, and the emulator loop

Two roles, both worth having:

- **The CLI test runner** (`luna test snes/tests`) asserts the machine, from declarative TOML: the
  picture hash, WRAM by symbol, OAM, the PPU mode, DMA discipline, and **checkpoints inside a function**
  (`at_symbol` + a condition + `hit = 3`).
- **The MCP/HTTP loop** (`luna mcp`, 148 tools) for the interactive diagnosis, the frame-by-frame
  sweeps, and the "what does the cart actually print" checks.

Protocol details that cost Scoundrel real time:

- Frame counts are **offset by one** between the manifests (power-on counts) and a loop that counts its
  own steps from the load. Calibrate `k` by meeting the manifest's pins: **k = 1 meets 13 of 13 values
  and the pinned picture; k = 2 meets 5 of 13** (`snes/README.md:512-517`).
- `decode_sprites()`'s `visible` flag is false for every entry on this cart, so "visible" has to be
  counted as "entry with a non-zero tile" to reproduce the manifests' 64/65 (`snes/README.md:545-546`).
- A DMA trace must be **drained every frame and capped** (20 000 events): a whole-run trace overflows
  the emulator's 16 MiB stdout and kills the session (`snes/README.md:543-545`).
- A header-only edit — moving a sprite's Y, changing a cap, regenerating one tile — **does not retrigger
  the ROM build** if your Makefile only watches `.c`. Scoundrel's Makefile has a guard line for
  exactly that, and the emulator caught the missing rebuild (`oam.sprites.0.y: 0x28 violates eq 0x20`,
  `snes/README.md:413-417`).
- A playtest window needs a display: on a headless machine SDL picks the `offscreen` driver and the tool
  refuses, with that reason. Say so in the port README; do not chase it.
- Input is latched **inside the VBlank handler**, so a press held for one frame is gone before the
  handler reads it: a scripted press must be **≥ 2 frames**. The headless mock latches immediately, so
  hardware is stricter than your tests (`snes/README.md:212-217`).
- `pad_keysold = pad_keys` after reading, so a held button fires once and cannot fire again until
  released (`snes/README.md:480-481`).

## 9. A CRT trick that generalises

Ghost burn-in is caused by **a colour that never changes**, not by pixels that never move. Scoundrel's
first attempt moved the pixels (the card band drifting 1-2 px through 0,1,2 every 240 frames via
`bgSetScroll`) and it read as a game with a loose frame. The fix fades the **palette entry** the card
backgrounds are filled with: a triangle in sixteenths of brightness, 16 → 6 → back, one step every
eight frames, three CGRAM entries per step — and nothing else moves (`snes/README.md:652-674`).
Measured on the emulator: each level holds exactly eight frames, the ends plateau for sixteen, all three
palettes move together, the sprites stay at `y=32`.

The caveat, in the same sentence: CGRAM is safe to write because the PPU only reads it while rendering,
**but** it is a mid-frame write, so the frame that changes a colour can show it on one pixel — the fade
is deliberately slower than that matters.

## 10. Not measured (Scoundrel, 2026-12-10)

Carried so the next port does not infer them: no per-scanline 8-sprites-per-line limit, no OAM size in
bytes beyond "4 bytes per entry", no stated WRAM byte budget beyond "6% WRAM", no DMA-transfer timing
table, `hit = 3` checkpoint counting is unverified outside the CLI, CGRAM beyond the pinned 16 colours
is unpinned, DMA in one frame overflowed the trace cap, the SDK was not built at a real `-v3` floor,
and a browser session was never the subject of the pad gates.
