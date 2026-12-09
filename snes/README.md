# SNES Port

Port of Scoundrel (TypeScript/Node original: see `../README.md`) to the Super
Nintendo. This folder holds the research, the recommended stack, the porting
design, and the port itself.

## Current state

Working, tested code:

| Piece                                         | Status                                                                                 |
| --------------------------------------------- | -------------------------------------------------------------------------------------- |
| `../common/src/game` — rules engine in pure C | Done: 153 580 host unit checks, 878 shared-scenario checks. One copy, three cartridges |
| `src/ui/snes/ui.c` — screens + input map      | Done, 65 112 headless test checks through a mock SDK (`test/mock/`)                    |
| `src/ui/snes/main.c` — hardware bring-up      | Done                                                                                   |
| Shared scenarios (`fixtures/cases.txt`)       | Done: the same file drives the TypeScript tests and the C runner, checksum-pinned      |
| Mutation gate (`tools/mutants.tsv`)           | Done: **159 wrong rules, 159 killed**                                                  |
| `scoundrel.sfc` — 256 KB LoROM FastROM        | Builds clean: 65% ROM used (incl. 16 KB art), 6% WRAM, wlalink header                  |
| Playable text-mode game                       | Yes: title → room (4 cards, HUD, cursor) → game over, D-pad + A/B/X/Start              |
| Flicker-free frame loop                       | Done, see "Frame budget" below                                                         |
| Card art (125 tiles, 64×64 cards)             | Done, see "Card art" below                                                             |
| Dungeon wall on the text layer                | Done, see "Dungeon background" below                                                   |
| Emulator CI (`luna test`)                     | Done: 5 manifests play the real ROM, 0 skipped                                         |
| Music                                         | Not started (`snesmod`)                                                                |

The engine has **no** hardware includes; the UI has **no** rules. Same boundary as
`src/game` / `src/ui/cli` in the TypeScript original.

## Testing

Four gates, each proving something the others cannot. All of them run on the host with no SNES
toolchain — the rules are pure C and the UI compiles against a mock SDK — and the last one runs the
real ROM on a cycle-accurate emulator.

```sh
make -C snes/test test      # the rules, the UI, the shared scenarios
./snes/tools/snes.sh test   # the same, inside the container toolchain (SteamOS has no compiler)
./snes/tools/snes.sh mutation   # every wrong rule in tools/mutants.tsv, through that gate (~40 s)
./snes/tools/snes.sh rom        # scoundrel.sfc
./snes/tools/snes.sh luna       # build it, convert its symbols, run snes/tests
```

| Gate                                                        | Checks                  | What it is, and what only it can see                                                                                                                                                                                                                                                                                                                                                |
| ----------------------------------------------------------- | ----------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `test/test_rules.c`                                         | 153 580                 | The rules, unit tested — one suite for three cartridges, in `../common/test`: the deck and its order, the register, the shuffle (a permutation, deterministic, a card may stay home, no favourite seat), the room's three actions, every effect of every kind of card, the win, the loss, the score. The statistical and structural properties live here — no scenario spells them. |
| `test/test_ui.c`                                            | 65 112                  | The screens and the pad through `test/mock/`, the SDK mocked: sprite art per card, the cursor, the messages, the wall, the DMA discipline, eight scripted playthroughs that draw with **zero** VRAM writes. The only gate that sees the exact cards a seed puts on screen.                                                                                                          |
| `test/fixtures.c`                                           | 878                     | `fixtures/cases.txt` — the same scenarios the TypeScript suite reads, with the checksum at the end of the file proving both read the same bytes. This is the oracle: the rules move to it, never the other way. It is also the only gate that plays whole games far enough to empty the deck, so it alone sees the win condition bite.                                              |
| `tools/mutants.tsv`                                         | 159 mutants, 159 killed | The rules stated wrongly, one at a time, each one applied to a copy of the tree and run through `make test`. A mutant that passes is a rule the tests cannot see.                                                                                                                                                                                                                   |
| `tools/abi_probe.sh` + `../common/src/game/scoundrel_abi.h` | 22 asserts, 10 widths   | The layout, measured off 816-tcc's assembly and asserted on it: `game_status_t` is **2** bytes here and 1 on SDCC's 8-bit ports, so `game_state_t` is **76** and `score` sits at +68, one above the handhelds' +67. The port's first build with the header failed on exactly that — `research/common-library/02-constraints.md` §2.9                                                |
| `tools/manifest_offsets.py`                                 | 37 keys, 12 offsets     | The luna manifests read the state by offset, in files no C compiler opens. This names every one from the published list, extents derived from the list itself (`engaged[2]`, `score.high`), and fails on an offset outside the state or a comment that claims another field. `make manifest-test`                                                                                   |
| `snes/tests/*.toml`                                         | 5 manifests             | The real ROM on luna: WRAM by symbol, OAM, the PPU, the DMA discipline, and checkpoints **inside** `engage_card`.                                                                                                                                                                                                                                                                   |

The rules and the UI suites are the port's own; the scenarios are shared with the TypeScript
implementation, which is what makes a rule change safe in two languages. `tools/gen_fixtures.mjs`
regenerates every expectation in `fixtures/cases.txt` from the TypeScript rules, and the C runner
reports any scenario where the two part company.

### The mutation gate (the tests are proved to be able to fail)

Stryker has TypeScript mutators; nothing generates 65816 mutants, so the port ships its own list of
wrong rules and the harness to run them. `tools/mutants.tsv` is five tab fields per mutant — the
name, the text the rule says, the text the wrong rule says, the file, and the number of sites that
text sits at — and find and replace are literal text, so the list reads as a checklist of everything
the rules commit to. `tools/mutate.mjs` applies one mutant to a scratch copy, runs the same gate,
and digests `src` before and after: a mutant applied to `src/` would be a mutated specification.

```sh
./snes/tools/mutate.sh --check          # apply every mutant, build nothing: find a stale entry fast
./snes/tools/mutate.sh --only=potion    # a slice
MUTATE_GATE=rules-test ./snes/tools/mutate.sh --report=c.tsv   # one layer, to attribute coverage
```

Run one layer at a time, the three suites are each load-bearing:

| Layer           | kills | uniquely                                                                                                                                         |
| --------------- | ----- | ------------------------------------------------------------------------------------------------------------------------------------------------ |
| the rules suite | 155   | 25 — the register's period, the shuffle's seats, the weapon's wear limit, a deck shorter than a room, the cap on hit points                      |
| the scenarios   | 109   | 2 — the win and the completion at a deck of three, which only a whole game reaches                                                               |
| the UI suite    | 74    | 2 — a tap triple that keeps the register's period, and an unshuffled deck: both are legal rules, and only a pinned screen of exact cards notices |

Four donor mutants are deliberately not on the list, and the file's footer explains why: a mutant
only tests a rule if a state exists for the wrong rule to show in. Three of the four are unreachable
by construction (the status term of `can_avoid` is implied by its engagement term, since hit points
only fall by engaging a card; `can_complete_room`'s deck term is only ever asked about a deck of
three or more; the engagement list is already clear before an avoid) and the fourth is an equivalent
mutant — xorshift32 has 64 full-period tap triples, so moving a tap to another good triple is not a
wrong rule.

### The seed probe

The screens seed the shuffle from the frame START is pressed on, so a scripted input buys a specific
deck — and a test that asserts exact cards has to know that deck. `tools/seed_probe.c` runs the same
pure-C rules the cartridge runs and prints the room a seed deals and what engaging it costs:

```sh
cc -std=c99 -O1 -Icommon/src/game snes/tools/seed_probe.c common/src/game/{cards,deck,game,rng}.c -o build/seed_probe
./build/seed_probe 46 46   # the room tests/death.toml is pinned to
./build/seed_probe         # frames 20..140, marked where a room kills the player
```

## Frame budget (why it flickered, and what fixed it)

PVSnesLib's default VBlank handler (`consoleVblank`) copies the **whole 2 KB text
map** (`scr_txt_font_map`) to VRAM on every VBlank where `scr_txt_dirty` is set, and
`consoleDrawText` sets that flag _and_ runs `vsprintf` for each line. The first UI
redrew all ~30 lines every frame, so a redraw spanned many frames and each VBlank
flush kept catching a half-drawn map — visible flicker.

Three changes, in `src/ui/snes/ui.c` and `Makefile`:

1. **Redraw only on visible change.** The UI snapshots everything the screens show
   (screen, cursor, health, deck, room, weapon, attached monsters, message, score)
   and redraws only when that snapshot differs from what is already on screen. Idle
   frames draw nothing and flush nothing.
2. **Write tiles directly instead of `consoleDrawText`.** `scr_txt_font_map` is two
   bytes per tile (tile index = ASCII − 32, then the attribute byte), so the UI
   formats a line with `sprintf` only where the text is dynamic and copies it into
   the map itself. A full screen redraw costs a few thousand cycles instead of tens
   of thousands of `vsprintf` calls, so it finishes inside one frame.
3. **FastROM** (`export FASTROM := 1`): the frame loop and the VBlank handler run out
   of ROM, and slow-ROM memory waits eat about half the VBlank budget.

The mock SDK models this (`scr_txt_dirty`, the per-frame flush, tile-encoded map), so
`test/test_ui.c` asserts it: 20 idle frames cause exactly one flush, each input causes
exactly one, and a full playthrough never flushes more times than it presses buttons.

## Card art

Cards are drawn as **sprites**, not text, which keeps the frame budget intact: the
VBlank ISR already copies the OAM table to the PPU, so a card costs no VRAM transfer.

- **Generator:** `tools/make_art.py` + `tools/artcore.py` draw every tile in pure
  Python (no image library needed) and write `assets/cards.pic`, `assets/cards.pal`,
  `assets/cards.png` (the same art as a viewable sheet) and `assets/art.h`. The
  header fixes the tile numbers, so the tile pool and the C code cannot drift apart.
- **Tile pool:** `cards.pic` is 4bpp sprite data in the layout the sprite hardware
  reads. Sprite tiles live in a grid **16 tiles wide**, so a 16×16 tile is _not_ four
  consecutive tiles: its sub-tiles sit at grid slots _p_, _p_+1, _p_+16, _p_+17
  (top-left, top-right, bottom-left, bottom-right), and eight 16×16 tiles share a
  pair of grid rows, so tile _N_ is at _p_ = (_N_/8)×32 + (_N_%8)×2. Each grid slot
  is 32 bytes: planes 0+1 interleaved per row, then planes 2+3, bit 7 = leftmost
  pixel. The palette is written in index order so index 0 stays transparent.
- **Why not `gfx4snes`:** the tool dedups identical 8×8 tiles and reorders the pool,
  which silently shifts every tile number out from under `art.h`, and it sorts its
  `.pal` by color frequency. The byte layout it uses is reproduced exactly —
  `tools/check_art.py` encodes two sheets that ship with the SDK (an 8×8 one and a
  16×16 one) and compares with the shipped `.pic` byte for byte. `make test` runs it.
- **Layout:** 125 tiles — 8 potion faces, 9 weapon faces, 13 monster faces, 3 frame
  tiles, a blank tile, a cursor; each face is 4 tiles (2×2) drawn at 32×32. A card is
  **4×4 tiles (64×64 px)**: a frame border around a 2×2 face, so four cards are 64
  sprites of the 128 OAM entries, plus the cursor.
- **Tile budget:** the sprite layer addresses **one 16 KB block** (`REG_OBSEL =
address >> 13`), and a 4bpp 16×16 tile costs 128 B, so the pool is capped at 128
  tiles. 44 cards fit in 30 faces because two faces are shared on purpose: **clubs are
  the monster tiles through the violet palette**, and **the rank 10 potion is the rank
  9 bottle through a radiant gold palette** (a 4bpp tile carries no colors of its own,
  so the palette offset in the OAM entry is what makes them a different card). The
  frame is 3 tiles mirrored with the hardware hflip/vflip. `check_art.py` fails if the
  pool overflows 16384 B — an overflow wraps tile numbers and renders as aliasing
  garbage.
- **Tile addressing:** `gfxoffset` names a grid slot, so 16×16 tile _N_ is
  `gfxoffset (N/8)*32 + (N%8)*2` — `SPRITE_TILE(n)` in `ui.h`. The SDK's own
  `AnimatedSprite` example uses `sprTiles = {0,2,4,...,14,32}`, which is exactly
  that formula; `check_art.py` decodes that demo's sheet at its own numbers to prove
  it, and `test_ui.c` asserts the formula as literals.
- **OAM ids:** `oamSet`/`oamSetEx` take **byte offsets** into the OAM table, whose
  entries are 4 bytes, so sprite _n_ is id _n_ × 4 — `SPRITE_ID(n)` in `ui.h`.
  Passing plain sprite numbers writes half an entry into the neighbouring sprite
  and scatters the cards over the screen. Every PVSnesLib example with more than
  one sprite multiplies by 4 (`i * 4`, `i << 2`).
- **In the ROM:** `cards_data.asm` links the tile pool and palette into `.rodata1`;
  `main.c` uploads them once at boot with `oamInitGfxSet`.
- **Upload sizes are literals, never `&end - &start`.** 816-tcc evaluates a
  far-pointer difference **byte-wise** — the pcode is `lda.b tcc__r0 / sbc.b
tcc__r1 / sta.b tcc__r0`, and the constant folder keeps only the low byte,
  while the caller pushes the neighbouring zero-page byte as the high half.
  For a 16384-byte pool that turned the tile DMA into a 24 KB copy of ROM over
  VRAM. `art.h` publishes `ART_TILE_BYTES`/`ART_PALETTE_BYTES` and
  `make_art.py` checks them against the files it writes. The SDK demos are safe
  only because their art is small.
- **VRAM map:** sprite tiles `$0000` (the one 16 KB block `REG_OBSEL` selects),
  text font `$4000`, map `$6800`. The text console is a background, so
  `consoleSetTextGfxPtr`/`consoleSetTextMapPtr` must be set _before_
  `consoleInitDefaultText` and must match `bgSetGfxPtr`/`bgSetMapPtr`; its
  defaults ($0800) sit inside the sprite tile block and are not what BG0 reads.
  `main.c` asserts the block size and the font placement at compile time.
  Measured on the emulator, the chip's addresses are double these: the font is
  uploaded through `$2116`, whose destination unit is a VRAM _word_, and
  `bgSetMapPtr` writes SC0x1, whose unit is $100 words — so the font is really
  at `$08000` and the map at `$0D000`, and `$4000`/`$6800` hold nothing. They
  are self-consistent (BG0 reads what the console wrote) and clear of the
  sprite block either way, but a VRAM assert must use the doubled addresses.
- **Text layer:** the 32×32 tile map, 8 px per cell. `put_text` refuses to
  write column 31, so the one-column right margin is a UI invariant; the HUD
  is left-aligned at column 1, the title and results blocks are centered
  (`put_center`), and the widest line the UI prints is 30 columns.
  `test_ui.c` measures every line at its widest possible value (a 12-point
  damage, a deck full of attached monsters, a five-digit score) and re-checks
  every frame of every playthrough, so a line running off the edge fails the
  build.
- **`CARD_NONE` is $FF, which packs as a club.** It is a sentinel, not a card:
  `is_monster(CARD_NONE)` is true and `card_rank(CARD_NONE)` is 65. Every use
  compares against `CARD_NONE` before the card is handed to a predicate, so no
  path feeds the sentinel to the card helpers — and no card can ever _be_ $FF,
  since a packed card is `(suit << 6) | (rank - 2)`.
- **`padsDown` is edge-triggered**, not "held": the VBlank ISR stores
  `pad_keys`, and `pad_keysold = pad_keys` afterwards, so a held button fires
  once and cannot fire again until it is released. (Checked against the SDK's
  own `vblank.asm` — the UI does not need its own "was pressed last frame"
  memory.) Scripted input is measured in frames, and **a press must be held at
  least two of them**: the pad is latched inside the VBlank handler, so a mask
  set for a single frame is gone before that handler reads it. Measured on the
  emulator: one frame never fires, two frames always do. The headless mock
  latches immediately, so a scripted press is stricter on hardware than in
  the tests.
- **`game_state_t` is 76 bytes in the ROM, and 80 in the host tests.**
  `game_status_t` is `int`-sized — 2 bytes on the 816, 4 on the host — and `int16_t score` wants
  2-byte alignment. So in the ROM `room_length` is +20, `deck_length` +65, `status` +66, `score` +68,
  `must_complete_room` +70, `potion_used_this_room` +71, `engaged` +72..74 and `engaged_count` +75;
  on the host the last five sit four bytes higher. Every field the luna manifests read is addressed by
  its ROM offset, in decimal, and new fields have to be **appended** so the offsets a manifest already
  asserts stay its own. Anyone reading the state from outside the C code (a debugger, a
  `[asserts.values]` key, a WRAM peek) uses the ROM offsets. **The numbers are not prose any more:**
  `../common/src/game/scoundrel_abi.h` publishes them as `SC_SNES_OFF_*`, chains them so a compiler
  proves they add up to 76, and asserts the widths on 816-tcc itself; `tools/abi_probe.sh` is how the
  widths were measured (out of the compiler's own `.ps`), and `tools/manifest_offsets.py`, run by
  `make manifest-test`, names every offset the five manifests read. The two handheld cartridges are
  **not** this layout: SDCC's 8-bit ports make the `enum` one byte, so their state is 75 bytes and
  `score` is +67 — which is why the header publishes two lists, and why the probes and the manifests
  are gated against them.

The headless tests check the sprite layer directly: every card's 16 sprites carry the
face tiles, frame tiles and flips the screen should show, every card of a built deck
maps onto a face that exists in the pool (with the two shared faces asked for in the
palette that makes them readable), the cursor sprite moves with the D-pad, every OAM id
lands on an entry boundary, and eight full playthroughs re-check the art of every room
they visit while performing **zero** VRAM/DMA writes.

## Dungeon background

The cards are played in a dungeon, and the dungeon is the **text layer itself**:
no third background, no extra VRAM block, nothing to upload per frame. The wall's
tiles, its map and its palette are all shared with the text console, which is
what makes it cheap - and what took the emulator to find:

- **A map cell names its tile with EIGHT bits, and the font owns every one of
  those 256 numbers.** A background addresses one 16 KB tile block, so the wall
  cannot "follow the font" in it: its tiles take over the font's never-printed
  half. The console prints ASCII 32..126 (glyph 32 is tile 0), so tiles
  `ART_BG_TILE_BASE` = 128..255 - the font's own ASCII 160..255, diacritics and
  box drawing nobody prints - are the wall's. `ui_init` uploads the 38 wall
  tiles (36 stone + 2 torches, 1216 B) into the font's block right _after_ the
  console uploaded the font: that overwrite is the whole design. Proven in the
  emulator: a torch tile sits at `$09480` / `$094a0`, byte for byte as
  `assets/dungeon.pic` holds it, and the font's blank space glyph at `$08000` is
  still blank. (`luna test`, `[asserts.blocks]`.)
- **The wall shares the palette the text prints in** - BG palette 0, CGRAM entry
  0, 16 colors. Index 0 is what a text space is drawn in, so it is the mortar
  between the bricks and dark by construction; index 1 is the ink, `$7FFF`, which
  the SDK's boot palette already put there, so uploading the wall's palette
  cannot make the text illegible. Indices 2..13 are stone, 14 and 15 the flame
  and its core. `test_ui.c` reads all sixteen back out of the mock's CGRAM.
- **Bricks are 24×16 px with a 1 px joint**, so a tile knows its place in the
  grid: 3 column classes × 2 row parities × whole/chipped × 3 light levels = 36
  stone tiles, drawn from one row of `STONE_LEVELS` (joint, bevel, face, pits).
  Chipped bricks are keyed on the tile's own grid position, so the same cell of
  the same wall always cracks the same way, with the grit in the color of the ink.
- **Four torches, one tile each, in rows 18 and 24** - the only rows no screen
  prints text on (`PRINTED_ROWS` is spelled out from `ui.c` and asserted),
  alternating the two heights so no two read as one stamp. Their light is
  modelled at the three levels worth drawing: cold, the edge of the reach, and
  right beside the flame. At the edge only the mortar is warmed (a joint is a
  line of color a tile of stone cannot hide, so the halo is warm mortar lines and
  not a square of paint), and only the stone beside the flame burns warm all over.
- **The card band (rows 4..13) is the one region that is not wall.** The sprites
  draw over it and the text layer shows through them, so a wall cell there would
  show the wall through every gap between a card's tiles; those rows are painted
  with blank glyphs instead. `check_band_is_blank` asserts every band cell is a
  glyph cell carrying the attribute the text writes.

`paint_wall()` fills the whole map - the same 2 KB the VBlank handler flushes
anyway, and never on a frame that did not change - and the screens print their
lines over it, so a cell is either a glyph or a piece of wall.

Two copies of the truth keep this honest. `assets/wall.h` publishes the map, the
torch cells and the palette; `test_ui.c` states the brick grid, the chipping
hash, the torchlight and the torch alternation **again**, so a UI that painted
something close to the art fails a check. And `tools/check_art.py` proves the
background model itself against the SDK's own `Mode1Png` demo - its `.png`,
`.pic`, `.map` and `.pal` all ship: decoding its `.pic` at the number its map
names reproduces its sheet tile for tile (a background's tiles are the plain grid,
tile N at byte N*32, _not_ the sprite grid the card art uses), a cell is two
bytes (tile number, then attribute), and that demo's own pool holds 392 tiles
while its map never names one past 255 - the eight-bit tile number, proved by a
vendor artifact rather than by us.

## Rules of engagement

These are not style preferences; they are what keeps a 65816 port testable. The first port wrote
them, and the merged port keeps them:

- **Integers only.** No `float`, no `double`, no division that a card game needs. Health, ranks,
  damage and the score fit in 8 or 16 bits. The shuffle takes an integer straight out of the RNG, and
  the RNG is xorshift32, not the float LCG the TypeScript uses. `int` is 16 bits on the 816, so score
  and damage are `int16_t`.
- **Fixed sizes, no allocation.** A 44-card deck, a 4-card room, an engagement list of 3, 13 attached
  monsters, a 44-byte `game_state_t` block. Nothing is `malloc`ed, nothing is freed, no recursion.
- **No hardware on the logic side of the boundary.** `../common/src/game` may not include `pvsneslib.h` (it
  includes no header that touches hardware at all); `src/ui/snes` may not contain a rule. The UI
  derives its own text from the state, and the engine returns 0 / -1 — it has no message ids and no
  strings.
- **Derived state is read through functions, and written through.** `game_status` and `game_score`
  read from the rest of the state, because a stored value can drift; the state also carries
  `status`/`score` because the screens, the manifests and the debugger read them by offset — so every
  action writes them through, and the tests pin that the stored fields and the functions never
  disagree.
- **State is handed in, never returned.** An aggregate (deck, room, player, game) is not a return
  value, and not a local in a function that also takes one by value. 816-tcc addresses a stack frame
  through one label with 8-bit displacements, so a struct returned by value needs a destination the
  caller owns: the two assembler errors that established this were a 16-bit frame displacement and a
  returned struct that silently memcpy'd past the caller's object. Take the state in, write it out.
- **Declarations at the top of a block, C89 shape.** The engine is built by 816-tcc, which is C99-like
  and quirky, and by the host compiler with `-Wall -Wextra -Werror`; the engine is the part that has
  to build both ways, so it stays plain.
- **Every rule change needs both sides green.** `npm test` (TypeScript, and the shared scenarios)
  and `make -C snes/test test` must both pass, and `./snes/tools/snes.sh mutation` must still kill
  every mutant: a rule the tests cannot see is a rule that will silently change. When a rule changes,
  `fixtures/cases.txt` moves first — `node snes/tools/gen_fixtures.mjs` regenerates it from the
  TypeScript rules, which are the oracle.

## Building

SteamOS ships no compiler or `make`, so the toolchain lives in a podman container
(`tools/Containerfile`: Arch + `make` + `gcc`). PVSnesLib is a manual download; the
scripts mount it from `~/pvsneslib/pvsneslib` (override with `PVSNESLIB_HOME`).

```sh
./snes/tools/snes.sh toolchain   # build the container image (once)
./snes/tools/snes.sh test        # rules engine + headless UI tests
./snes/tools/snes.sh mutation    # the wrong-rule gate, on the host (~40 s)
./snes/tools/snes.sh rom         # build scoundrel.sfc
./snes/tools/snes.sh luna        # build it, convert its symbols, `luna test tests`
./snes/tools/snes.sh fmt         # clang-format over the port's C (fmt-check as a gate)
./snes/tools/snes.sh clean
```

`RUNTIME=podman|docker` picks the container runtime (autodetected, printed on each run);
`PVSNESLIB_HOME` says where the SDK is, and `LUNA` where the emulator is.

Header dependencies are said out loud in `snes/Makefile`: the SDK's rules know
only that one build stage comes from the one before it (`.ps` from `.c`, `.asm`
from that, `.obj` from that), so a header change is not a prerequisite of any of
them. Without that line a header-only edit — moving `CARD_Y`, changing
`MAX_ATTACHED`, regenerating a tile in `assets/art.h` — leaves the old bytes in
the ROM. Luna caught exactly that: with `CARD_Y` moved and no `.c` touched, the
ROM kept drawing at `y=32` and the manifest said so (`oam.sprites.0.y: 0x28
violates eq 0x20`).

Install the SDK with:

```sh
curl -sL -o pvsneslib.zip https://github.com/alekmaul/pvsneslib/releases/download/4.8.0/pvsneslib_480_64b_linux_release.zip
sha256sum pvsneslib.zip   # 2ff760177c05fb1cf9f7eb33f5d430ffbac5bccaa90996d70f322f08405cee49
unzip -q pvsneslib.zip -d ~/pvsneslib
```

Run the ROM in any SNES emulator. Mesen2 reads `scoundrel.sym` for source-level
debugging; **luna** reads it in a sectioned spelling that `tools/sym2luna.py`
writes (`scoundrel.luna.sym`), which is what lets `luna test` assert engine
values by name, and is what its MCP server peeks by symbol.

## Emulator CI (luna)

Mesen2 remains the debugger of choice, but the automated playthrough the plan
called for is **luna's**: it is cycle-accurate, it is headless, and its test
runner asserts the machine itself instead of a screenshot.

```sh
./snes/tools/snes.sh luna             # build, convert symbols, run snes/tests
./snes/tools/snes.sh luna --only room # one manifest
LUNA=luna ./snes/tools/snes.sh luna --update   # recapture fbhash / VRAM blocks
```

One TOML per behaviour (`snes/tests/`), and the values it can read are the ROM's
own — `[asserts.values]` keys go through the `.sym`, so a manifest asserts
`"ui_game+65" = 40`, i.e. the engine's `deck_length` after an avoided room:

- `boot.toml` — the title screen: `fbhash` pins the picture, `wdm_empty` that no
  `SNES_ASSERT` fired, `inidisp`/`bgmode` the PPU is in the mode we asked for,
  `footprint` that the card art reached VRAM, and `dma.unsafe_writes = 0` that no
  DMA→VRAM byte was written while the display was drawn.
- `avoid.toml` — START deals a room, B avoids it. The rules engine's answer does
  not depend on the shuffle, so every value is exact: an avoided room is not
  consumed (it joins the bottom of the deck, so the deck holds 40 cards), the new
  room is a full 4, and `must_complete_room` is set. It also pins the sprite
  geometry the chip's OAM actually holds: `sprites.0` at `x=0`, `y=32`,
  `w=h=16`, `priority=3`, and `visible = 65` — 4 cards × 16 sprites plus the
  32×32 cursor.
- `midroom.toml` — START, A on the card under the cursor, then B: avoiding is all
  or nothing, and the window closed the moment that card was engaged. The refuse
  must not move anything, so `room_length` is still 3, the deck still holds 40,
  `must_complete_room` is still 0, and the message on screen is "TOO LATE TO AVOID
  NOW" — read out of WRAM as `ui_message` byte by byte (`0x54 0x4f 0x4f 0x20`).
- `room.toml` — three cards engaged completes a room, measured from the inside by a checkpoint on
  `engage_card` (`at_symbol`, `hit = 3`): the third arrival reads the state _before_ that card goes
  away, so `room_length` is 2 and nothing has been dealt yet.
- `death.toml` — the third card of a room kills the player, so the room is **never completed**. That
  state is invisible at the frame granularity: three cards engaged is the win, and no hit points is a
  loss. The manifest pins the engine's fields exactly — `engaged_count` 3, `room_length` 1, and
  `deck_length` **40**, the number that proves no completion ran — and its checkpoint on the third
  arrival at `engage_card` catches the moment before the fatal card is applied (8 hit points, 2 cards
  engaged, a full deck). The room is a specific room, bought by the frame START is pressed on, so
  `tools/seed_probe.c` is what names it; a fourth A after the death changes nothing, which is the
  no-moves rule read off the machine.

`luna mcp` is the interactive version of the same surface — 148 tools over
stdio, the same `luna-api` the CLI and GUI call. `snes/tools/sym2luna.py`
converts wlalink's symbol file into the spelling its reader wants (it reads
`[labels]` sections of `bank:offset` pairs, and rejects the path separators
816-tcc puts in its file-scope statics, so the UI's variables are given short
names: `ui_game`, `ui_cursor`, `ui_message`…). With that loaded, the MCP session
plays the game and reads it back:

- `set_joypad` + `step_until_frame` press START, fight monsters, and complete
  three rooms; `peek_memory {symbol: "ui_game"}` returns `game_state_t` every
  frame, so the script steers on the engine's own numbers and the fight messages
  match the damage the engine took.
- `decode_sprites`, `peek_vram` and `peek_cgram` show what the PPU holds (that is
  how the doubled font/map addresses above were found); `render_vram_tiles`,
  `render_sprite_sheet` and `render_palette` rip the assets as PNGs.
- `enable_hw_strict` journals what a real console would have refused: the
  playthrough ends with **zero** faults, so our VRAM/OAM/DMA traffic is
  console-legal. `enable_wdm_log` says no assertion fired.
- `enable_profile` folds master cycles per symbol, `.sym`-labelled: on a
  1.33 M-instruction run `WaitForVBlank` is 40% (the idle spin, as it should
  be), and the divisions 816-tcc generates for `%` cost ~15% — a number worth
  watching against the VBlank budget. `take_dma_trace` measures the VRAM traffic
  per scanline slot.
- `save_state` / `load_state` snapshot the machine, `mem_search_*` is Mesen2's
  cheat search over WRAM, `loop_probe` says whether the CPU is hung, and
  `wram_snapshot` gives a hash to diff two runs against.

## CRT burn-in mitigation

What ghosts into a CRT tube is a colour that never changes, and the pale gold the
card backgrounds are filled with is the biggest such area on screen: it sits behind
the cards for hours. The first attempt moved the pixels - the whole card band and
the text layer drifting 1-2 px down through 0, 1, 2 every 240 frames via
`bgSetScroll` - and on the emulator it looked like a game with a loose frame.

So the colour moves instead. The parchment is one palette entry (index 10) that all
three sprite palettes carry, so `ui.c` fades _that_: a triangle in sixteenths of
brightness, 16 down to 6 and back, one step every eight frames - eight seconds a
cycle - written with `setPaletteColor`, three CGRAM entries whenever the step
changes. Nothing else moves: `mock_sprite_y` stays at `CARD_Y`, `bgSetScroll` is no
longer called, the sprite table is not rewritten, and the text map is never flushed
on the fade's account (`test_ui.c` counts all of that, and a full walk of the fade
asserts the exact colour of each palette at every step). Measured on the emulator
(`tools/probe_parch.py` in the scratch harness): each level holds for exactly eight
frames, the two ends plateau for sixteen, all three palettes move together, and the
sprites stay at `y=32`.

One caveat the emulator found: the palette is written from the frame loop, which
runs _after_ `WaitForVBlank` returned, i.e. in the first active-display period.
`CGRAM` is safe to write then - the PPU only reads it while rendering - but it is a
mid-frame write, so the frame that changes a colour can show it on one pixel. The
fade is deliberately slower than that matters.

## TL;DR recommendation

| Concern           | Pick                                | Why                                                                                                                                                                               |
| ----------------- | ----------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Language          | **C**                               | Rules engine ports cleanly from TS; every serious SNES toolchain supports C                                                                                                       |
| SDK               | **PVSnesLib 4.8.0** (Nov 2026)      | The main open, MIT-licensed SNES dev kit; bundles its own compiler (816-tcc), assembler/linker (WLA-DX), graphics converter (gfx4snes); prebuilt releases for Linux/Windows/macOS |
| Assembly          | **ca65** (cc65 suite) for hot paths | Best 65816 macro assembler, Mesen2 source-level debug support                                                                                                                     |
| Emulator/debugger | **Mesen2**                          | Best-in-class SNES debugger, `.sym`-based source debugging, Lua scripting for automated playthrough tests                                                                         |
| Watch list        | **llvm-mos**, **OpenSNES**          | llvm-mos is the shipping path for the SNES Celeste demake (its SNES SDK target is still a draft PR); OpenSNES is a promising new all-in-one SDK                                   |

The rules engine should be written as **pure C with zero hardware dependencies** so it
compiles two ways: natively on the host (for unit + mutation tests, mirroring the
`src/game` boundary) and under the SNES toolchain (for the ROM). This preserves the
project's core rule: game logic separate from UI.

## Target hardware (what we have to work with)

| Resource | Spec                                                                                           | Impact on Scoundrel                                                              |
| -------- | ---------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------- |
| CPU      | Ricoh 5A22 (WDC 65C816) @ 1.59 MHz (3.58 MHz with FastROM)                                     | Plenty for a card game; no timing pressure                                       |
| RAM      | 128 KB WRAM ($0000–$1FFF) + 64 KB VRAM                                                         | Game state is tiny (~100 bytes); all cards fit easily                            |
| Display  | 256×224 (NTSC), 256 colors, 8 BG layers, modes 0–7, 128 KB tile data banks                     | Card grid + text screens are trivial for the PPU                                 |
| Sprites  | 128 sprites/frame (256 OAM), 8/16/32 px                                                        | Not needed; tiles are enough for cards                                           |
| Math     | **No floating point.** Hardware 8×8 multiply/divide unit at `$2134–$2137`                      | Integer-only rules (already true in our design); hardware unit helps RNG/scaling |
| Input    | 2 controllers @ `$4218` (D-pad, A/B/X/Y/L/R)                                                   | Menu-driven card selection maps naturally to D-pad + A/B                         |
| Audio    | SPC700 + DSP, streamed MOD music via `snesmod`                                                 | Optional title/game music later                                                  |
| ROM      | Cartridge images (`.sfc`), LoROM is the homebrew default; 512 KB is a comfortable LoROM budget | Game + art fits in well under 512 KB; no enhancement chips needed                |
| Region   | NTSC 60 Hz / PAL 50 Hz                                                                         | Detect region at boot (standard PVSnesLib practice)                              |

## Toolchain landscape (2026)

| Toolchain                     | C compiler?                                                 | Native 65816 codegen?                                                                   | License         | Notes                                                                                            |
| ----------------------------- | ----------------------------------------------------------- | --------------------------------------------------------------------------------------- | --------------- | ------------------------------------------------------------------------------------------------ |
| **PVSnesLib**                 | 816-tcc (C99-like) + 816-opt                                | Yes (tcc targets 816)                                                                   | MIT             | Bundles everything incl. asset tools; examples for BG/sprites/input/audio; the de-facto open SDK |
| **libSFX**                    | No (ca65 assembly framework)                                | n/a (asm)                                                                               | open            | Bare-metal framework by David Lindecrantz; powers SuperFX projects; ca65/ld65 included           |
| **cc65 suite**                | cc65 compiles **6502 only** (runs in emulation mode — slow) | ca65 assembles full 65816                                                               | Zlib            | Great assembler, no SNES C target; use for asm, not for our C engine                             |
| **llvm-mos**                  | Yes, modern LLVM                                            | Assembler/linker yes; codegen is 8-bit 6502-style (no 16-bit register mode, no banking) | Apache-2        | SNES Celeste demake ships with it; SNES SDK target is a draft PR — promising, not settled        |
| **OpenSNES**                  | Ships its own cross-compiler                                | —                                                                                       | open            | New SDK with Makefile-driven starter projects; worth evaluating                                  |
| **vbcc / Calypsi / WDCTools** | Yes                                                         | Yes (native 65c816)                                                                     | commercial/eval | Best codegen; licensing matters for commercial use                                               |
| **snes-build-tools**          | Wraps PVSnesLib + 816-tcc + WLA-DX                          | —                                                                                       | MIT             | New (2026) clone-to-running wrapper with templates; could bootstrap our setup                    |

Key references: SNESdev Wiki (snes.nesdev.org), SFC Development Wiki (sfc.dev),
nocash's fullsnes register spec, awesome-snesdev curated list.

## Porting design

### Module mapping (keeps the existing architecture)

```
snes/
├── README.md            ← this file: research, design, build and test instructions
├── Makefile             ← includes PVSnesLib's snes_rules (auto hdr.asm + linkfile)
├── scoundrel.sfc        ← the ROM, 256 KB LoROM FastROM
├── scoundrel.luna.sym   ← wlalink's .sym in the spelling luna reads (tools/sym2luna.py writes it)
├── fixtures/
│   └── cases.txt        ← the shared scenarios: the same bytes drive the TS tests and the C runner
├── ../common/src/game/  ← **shared with the two handhelds**: pure C rules, NO hardware includes
│   │   ├── cards.h/.c   (suit/rank helpers, packed 1-byte cards, the reduced deck)
│   │   ├── deck.h/.c    (build_deck 44 cards, shuffle, draw, bottom, monster_sum)
│   │   ├── game.h/.c    (create_game, avoid, engage, complete, the predicates, status, score)
│   │   ├── rng.h/.c     (xorshift32 — a seed passed in, so a test fixes the deck)
│   │   └── scoundrel_abi.h (the layout, published and asserted: 22 of its 42 asserts are compiled by
│   │                        THIS port's compiler, and the offsets the luna manifests read are on it)
├── ../common/test/      ← the shared rules suite, the shared-scenario runner, the harness
├── src/
│   └── ui/snes/         ← PVSnesLib code ONLY: no rules
│       ├── main.c       (hardware bring-up + frame loop)
│       └── ui.c/.h      (title/room/game-over screens, cursor, messages, the wall, the fade)
├── assets/              ← generated art: cards.pic/.pal/.png, dungeon.pic/.map/.pal, art.h, wall.h
├── test/                ← host tests, built by the host compiler
│   ├── Makefile         (test, rules-test, ui-test, fixture-test, sync-test, manifest-test, mutation)
│   ├── test.h           (the check harness: test_case() names the scenario, CHECK_* the assertions)
│   ├── test_rules.c     (the rules, unit tested: 153 580 checks — in ../common/test, one suite)
│   ├── test_ui.c        (the screens on a mock SDK: 65 112 checks)
│   ├── fixtures.c       (the shared scenarios: 878 checks, plus the invariants)
│   └── mock/            (snes.h/.c: the SDK mocked — text console, pad, sprites, VRAM, DMA)
├── tests/               ← luna manifests: avoid, boot, death, midroom, room
└── tools/
    ├── snes.sh          (toolchain | test | rom | luna | mutation | clean, in the container)
    ├── Containerfile    (the toolchain image: Arch + make + gcc + 816-tcc)
    ├── mutants.tsv      (159 wrong rules)  ·  mutate.mjs/mutate.sh (the gate that kills them)
    ├── gen_fixtures.mjs (regenerates fixtures/cases.txt from the TypeScript rules)
    ├── seed_probe.c     (what room a seed deals — for tests that pin exact cards)
    ├── make_art.py + artcore.py + check_art.py + pngread.py   (the art pipeline)
    ├── sym2luna.py      (wlalink .sym → luna's spelling, so manifests assert by name)
    ├── abi_probe.sh     (this toolchain's widths, measured out of 816-tcc's own .ps)
    └── manifest_offsets.py (every `ui_game+N` the luna manifests read, named from the ABI header)
```

### TypeScript → C mapping

| TS construct                  | C equivalent                                                          |
| ----------------------------- | --------------------------------------------------------------------- |
| `Card { suit, rank }`         | `uint8_t` packed: 2 bits suit + 4 bits rank (rank−2) — 44-byte deck   |
| `GameState` (readonly)        | plain `struct` passed by value/pointer; no allocation                 |
| `readonly Card[]`             | fixed-size arrays (`uint8_t deck[44]`, `uint8_t room[4]`)             |
| `rng: () => number`           | `uint32_t rng_next(uint32_t *state)` xorshift32, seed injectable      |
| `Math.floor(rng() * n)`       | `rng_next() % n` (rejection-free modulo bias is fine for a card game) |
| enums/unions (`Suit`, `Rank`) | `enum` + packed constants                                             |
| Vitest suite                  | same test cases in C, run natively with gcc/clang on the host         |

The engine is pure integer math — damage floors, caps, sums — so it ports 1:1.
Keep it C89-compatible so any 65816 compiler (816-tcc, vbcc, Calypsi) can build it.

### UI plan

- **Screens:** title → room (4 cards + HUD: health, deck size, weapon + attached monsters)
  → game over (score). Menu cursor over cards; D-pad moves, A engages, B avoids/backs out
  (and is refused once any card of the room is engaged — it is all or nothing), X toggles
  weapon use when fighting.
- **Graphics:** 16×16 4bpp tiles on the sprite layer; 125 tiles (30 card faces drawn
  2× at 32×32, 3 frame tiles, blank, cursor) = the full 16 KB the sprite layer
  addresses; 8×8 font for text. PVSnesLib mode 1 with the text console on BG0 and
  cards as 4×4-tile sprites. Asset pipeline: `tools/make_art.py` writes the tile pool
  and palette directly in the gfx4snes byte layout, verified by `tools/check_art.py`.
- **Loop:** fixed-step UI gated on vblank; joypad read at `$4218`; no per-frame heavy work.

### Testing strategy (mirrors the repo's quality gates)

| Gate             | Host (TypeScript)             | SNES port equivalent                                                                                                                                                                        |
| ---------------- | ----------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Unit tests       | Vitest                        | **Done** — `test/test_rules.c` (153 580 checks) and `test/test_ui.c` (65 112, mock SDK incl. the sprite layer and the DMA discipline)                                                       |
| Shared scenarios | `tests/snes-fixtures.test.ts` | **Done** — `fixtures/cases.txt` is read by both: the TypeScript test and `test/fixtures.c` (878 checks), with the file's checksum proving the same bytes. The oracle.                       |
| Mutation tests   | Stryker                       | **Done** — `tools/mutants.tsv` + `tools/mutate.mjs`: 159 wrong rules, 159 killed, tree byte-identical. No 65816 mutant generator exists, so the list is the generator.                      |
| Typecheck/lint   | tsc, ESLint                   | **Done** — `-Wall -Wextra -Werror` on every host binary; wlalink validates the ROM header/checksum                                                                                          |
| Playthrough test | scripted CLI answers          | **Done twice** — 8 scripted games in the mock, and `luna test snes/tests` plays the real ROM (5 manifests: WRAM by symbol, OAM, the PPU, the DMA discipline, checkpoints inside the engine) |
| `npm run play`   | terminal                      | ROM in Mesen2/luna; flashcart (SD2SNES / Everdrive) for real hardware                                                                                                                       |

A rule change is only finished when both sides are green: `npm test` and
`make -C snes/test test`, with `./snes/tools/snes.sh mutation` still killing every mutant.

## Risks & open questions

1. **816-tcc is not full C** (C99-like, quirky). Mitigation: keep the engine C89-pure,
   isolate compiler-specific code in the UI layer. Verified in practice: it builds the engine
   and UI clean with `-Wall`; `uint32_t` is `unsigned long long` (32-bit) in this toolchain
   and `int` is 16-bit, so the engine uses `int16_t` for score and damage.
2. **No package manager for the SDK** — PVSnesLib is a manual download + `$PVSNESLIB_HOME`.
   Mitigation: version pinned (4.8.0, checksum in this README) and `tools/snes.sh` mounts it.
3. **Toolchain maturity**: llvm-mos/OpenSNES are exciting but not settled; PVSnesLib is the
   safe default. Re-evaluate in a spike.
4. **Asset pipeline is new territory** (bitplane conversion, palettes, VRAM budgeting) —
   solved for the card art: `tools/make_art.py` writes the tile pool and palette itself,
   `tools/check_art.py` proves the byte layout against a shipped `.pic`, and
   `assets/art.h` pins the tile numbers. Remaining unknowns: tilemap backgrounds and
   larger palettes (mode 3/4), if the game ever wants more than the 16-color sprite set.
5. **Mutation testing on C** — solved by owning the list: no 65816 mutant generator exists (Mull
   targets LLVM), so `tools/mutants.tsv` is a hand-written catalogue of the rules stated wrongly and
   `tools/mutate.mjs` is the harness. It is less automated than Stryker and more honest: every entry
   names a rule, the footer says which donor mutants are impossible to kill and why, and the gate
   refuses to run a mutant whose source text has moved.
6. **No host compiler on SteamOS** (immutable system). Solved: everything builds in the podman
   container from `tools/Containerfile`.

## Suggested next steps

1. ~~Install PVSnesLib + build hello-world~~ — done (4.8.0, container toolchain).
2. ~~Port `src/game` to C with the host test harness~~ — done, Vitest cases ported 1:1.
3. ~~Text-only room screen with D-pad input~~ — done, playable.
4. ~~Add card art on the sprite layer~~ — done, 125 tiles at 64×64 per card; the tile
   pool is written by `tools/make_art.py` (gfx4snes dedups and reorders tiles, which
   breaks fixed ids).
5. ~~Scripted playthrough test against the real ROM in CI~~ — done with `luna test`
   (`snes/tests/`, driven by `tools/snes.sh luna`) rather than Mesen2 Lua: the runner
   asserts machine state, not screenshots, and has checkpoints inside the engine.
6. ~~Wire mutation testing over the host build of `src/game`~~ — done as `tools/mutants.tsv` +
   `tools/mutate.sh`: 159 mutants, 159 killed. Stryker/Mull have no 65816 mutators, so the port states
   its own wrong rules.
7. Polish: title music (`snesmod`), card flip animation, art pass 2 (potion ranks read
   too similar, monster silhouettes must survive 2× upscale).
