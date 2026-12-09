# 3. The design

Three rules come straight out of [02-constraints.md](02-constraints.md) and decide everything else:

1. **Move the files, don't mirror them.** Both build systems flatten directories, so a shared file and
   a copy of it under a port are two lookups of two names, and one of them is dead code the gates will
   keep measuring.
2. **The library owns no memory and knows no addresses.** Arguments cross this link, data globals do
   not (§2.2), so the shared code takes the caller's state and pages as parameters.
3. **The hardware seam is a header the kernel includes, compiled per cart** — not a function-pointer
   table (§2.3), and not shared with the SNES renderer at all.

## 3.1 The tree

```
common/
  src/game/            cards.{c,h} deck.{c,h} game.{c,h} rng.{c,h}      moved as-is, zero edits
                       scoundrel_abi.h                                    new: the width/offset asserts
  fixtures/cases.txt                                                  moved: the oracle, generated
  test/                test_rules.c fixtures.c test.h                   moved as-is, one include edit
                       test_uicore.c                                    new: the kernel's suite
  src/uicore/          uicore.h uicore.c                                the 2-port kernel (632 lines)
                       uicore_hw.h                                      the ops a port must supply
  tools/               mutants.tsv mutate.mjs gen_fixtures.mjs          moved: one gate, one generator
                       art_shapes.py                                    the master shape table
snes/    gb/  gamegear/                                                unchanged in spirit:
  src/ui/…/…_hw.h, screen.c, art.c + make_art.py (the port's encoder), crt0, linker, ROM header,
  test/test_ui.c, test/mock/*, tools/<port>_rom.mjs, tools/*_screen_text.mjs
```

`common` over `shared`, `lib`, `core`: it is the noun the tree needs no explanation of, and it is
already the word the Makefiles use in spirit (`FIXTURES := ../../snes/fixtures/cases.txt` is a
`common/fixtures` path wearing a port's name).

## 3.2 The ABI header — landed, and what the design got wrong

`common/src/game/scoundrel_abi.h` is in the tree: 42 `SC_ASSERT` sites, included at the end of
`game.h`, so every translation unit that sees the engine sees the layout. Each cartridge build compiles
22 of them (the SNES) or 27 (each handheld): seven widths all three share, and the layout of the one
that owns them. The two handhelds' `OFF_*` macros are now expansions of the published list, so the
fourteen numbers are typed once; the SNES's luna manifests are checked against its list by a gate.

```c
/* The published offsets, in the struct's field order. */
#define SC_OFF_deck_length 65u     /* the handhelds' state: a 1-byte `enum`, 75 bytes total   */
#define SC_SNES_OFF_deck_length 65u
#define SC_SNES_OFF_score 68u      /* the SNES's state: a 2-byte `enum`, 76 bytes total       */

/* A passing assert costs no bytes; a failing one stops the build on all three compilers. */
#define SC_ASSERT(name, cond) \
    extern char sc_check_##name[(cond) ? 1 : 2]; \
    extern char sc_check_##name[1]; \
    typedef char sc_assert_##name[(cond) ? 1 : -1]

/* The chain: the list is the layout, because these sizes are the compiler's and the last field ends
   at the state's size. `status → score` is `sizeof(game_status_t)`, which is the divergence. */
SC_ASSERT(off_score, SC_SNES_OFF_score == SC_SNES_OFF_status + sizeof(game_status_t));
SC_ASSERT(state_size_covers_the_list, SC_STATE_SIZE == SC_OFF_engaged_count + sizeof(uint8_t));
```

Four things the design section said, measured against the tree it produced.

1. **"A toolchain whose widths differ fails the build."** True, and the first build proved it: the
   SNES compile stopped at `scoundrel_abi.h:87: error: invalid array size`. It stopped because 816-tcc
   sizes an `enum` as an `int` — **2 bytes**, not the 1 byte two comments in this tree claimed — so its
   state is **76** bytes, not 75, and every offset from `score` up is one higher. §2.9 is the
   measurement, `snes/tools/abi_probe.sh` is the tool, and the header now publishes and asserts **two**
   layouts, not the one the design assumed. Nothing was broken by this: the SNES UI reads the state
   through the struct, and each cartridge compiles the engine itself.
2. **The typedef-array assert, the design's chosen spelling, is silent on SDCC** — the compiler that
   builds two of the three carts. The duplicate-case trick, which is a real SDCC error, lives in a
   function body, and SDCC emits the unused `static` function: the Game Gear ROM moved at byte 290.
   What landed is the extern-array-size conflict, which is file scope, emits nothing, and is a
   constraint violation on all three (§2.9's table). The bytes did not move: `1af2676e…`, `28a695bb…`
   and `ae5cb00a…` are the same three hashes as before the header.
3. **"No `offsetof` asserts, deliberately."** Still right about `offsetof`. Not a limit on the offsets:
   a chain of `sizeof`s and array lengths proves the published numbers add up to the state's size, and
   that proof runs on sm83, z80 and 816-tcc. `offsetof` pins absolute positions, and that job stays
   where §2.8 said it must — the probe pages, on the silicon.
4. **The offsets have three homes, not two.** The design counted the two handhelds' hand-typed lists.
   The SNES port types them too, in TOML: 37 asserted keys of 12 distinct offsets across five luna
   manifests, six of which are the same number as the handhelds' and five of which are not. So the
   header's SNES list is not decoration: `snes/tools/manifest_offsets.py` names every manifest offset
   from it, with extents derived from the list itself, and runs as `snes/test/Makefile manifest-test`.

Three gates read the published numbers, and all three are measured green on the current carts:
`snes/tools/abi_probe.sh` (the widths, out of 816-tcc's assembly), `gamegear/tools/gg_probe.mjs` (the
cartridge's own `off[14]`, 75 / 1 / 2, against the header — 14 of 14, exit 1 on a mismatch, proven by
breaking one number), `snes/tools/manifest_offsets.py` (the manifests — 12 of 12 reads named, proven by
an out-of-range offset and a comment that claims the wrong field). The Game Boy has no probe decoder of
its own; its report is recorded in `gb/README.md`, and this port's ROM is byte-identical to the one that
printed those numbers, so its report is bit-for-bit what was recorded. That is the one gap phase 0
leaves, and it is a decoder script, not an assertion.

What phase 0 does **not** touch is the seed print itself. The width that shipped `SEED -31003` is now
asserted on every cartridge compiler (`sizeof(uint32_t) == 4`), and a formatter that narrows it is the
defect — which lives in the 8-bit kernel's string buffer, and is phase 5's to close. **The Game Boy's
copy of that formatter was fixed two days later, outside this migration** (branch `gb-seed-print`,
2026-12-09: `sb_uint`, and the cart measured printing `SEED 4055629249` where the pre-fix cart printed
`SEED -575`), so what is left for phase 5 is one kernel with **one** pair of formatters over both
handhelds, not two pairs that can drift again.

## 3.3 The kernel, and its seam

The kernel is the 632 lines census 1.2 puts in the top two buckets, over the two tilemap handhelds:

| Group             | Functions                                                                                                                                                          |
| ----------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| String buffer     | `sb_init` `sb_ch` `sb_str` `sb_num` `sb_uint` `str_len` `copy_text` — **one number formatter, signed, and one unsigned, for the seed**                             |
| Card naming       | `card_face` `card_rank_face` `suit_letter` `suit_tile` `centre_tile` `card_engaged` — one spelling per card, the rule the SNES port also holds in its own notation |
| Screen model      | `view_changed` `screen_redraw` `screen_show` `publish_view` `publish_state` `mark_dirty_row` `screen_rows_dirty` `clear_rows_dirty`                                |
| Paints            | `draw_hud` `draw_card` `draw_engaged` `paint_over` `paint_room` `paint_title` `draw_message` `draw_line` `draw_center` `draw_right` `fill_rect` `fill_all`         |
| The game loop     | `play_boot` `play_frame` `play_pad` `handle_input` `move_cursor` `new_game` `engage` `avoid` `say_hit` `seed_of`                                                   |
| Messages          | `msg_init` `msg_num` `msg_str` `msg_ch`                                                                                                                            |
| Probe bookkeeping | `field_offset` `probe_offset` `probe_clear`                                                                                                                        |

The port supplies the seven operations census 1.2 identifies as unshareable, in one header the kernel
includes (`uicore_hw.h`), the ones its shim declares today:

```c
/* what the port owes the kernel — all of it already exists, per port, today */
void uichw_put(uint8_t row, uint8_t col, uint8_t tile, uint8_t attr);   /* the cell write */
void uichw_flush_rows(uint8_t budget_rows);                             /* the row stream, in blanking */
void uichw_cursor(const uint8_t slots[4]);                              /* four sprites, or a tile box */
void uichw_init(const uint8_t *tiles, uint16_t bytes, const uint8_t *pal);
void uichw_probe(const uint8_t *page);                                  /* the address-spelled page */
uint8_t uichw_pad(void);                                                /* the frame's pad bits */
void   uichw_frame(void);                                               /* the frame boundary */
```

And the kernel is handed its memory, per §2.2 — no file-scope mutable state, exactly the discipline
`screen_init` and the spelled pages already impose:

```c
typedef struct {
    uint8_t *map;        /* the staged name table  (GG: $D300, GB: its mirror) */
    uint8_t *sat;        /* the staged sprite table (GG: $D000)                */
    uint8_t *probe;      /* the probe page          (GG: $D100)                */
    game_state_t *state; /* GG: (game_state_t *)$DB00                          */
    uint8_t rows_per_flush;  /* GG: 2u, measured; GB: its own budget           */
} uicore_pages_t;
```

**What does _not_ move**: the geometry (`VIS_COL0 6`, `VIS_ROW0 3`, the 20×18 window's pixel
coordinates), the tile index table, the VDP register set, the frame-boundary mechanism (the Game Gear's
is the V-counter at `$7E` because **bit 7 of `$BF` is never raised on a Game Gear image**; the Game Boy's
is a `LY`/`STAT` comparison; the SNES's is its NMI), the palette bytes, the CRT0 and linker config.
Those live in the port's `gg_layout.h` / `gb_layout.h`, which the kernel reads.

## 3.4 The suite and the tools

- `common/test/test_rules.c` and `fixtures.c` need **one edit each**: `#include "../src/game/cards.h"`
  → `#include "../../common/src/game/cards.h"`. Valid from `snes/test`, `gb/test` and `gamegear/test`
  alike, because all three are two levels under the root (§1.1). Check counts must not move.
- `common/test/test_uicore.c` is the kernel's suite: the checks census 1.4 shows were missing —
  `SEED 60000`, `SEED 4294967295`, `SEED 12345`, no `-` on a seed row, `-` on a score row — written
  once against a mocked `uichw_*`, and inherited by both handhelds. Each port keeps its own
  `test_ui.c` for what only it does (the row stream's scanline timing, the sprite slots, the SNES's
  65 112 checks).
- `common/tools/mutants.tsv` + `mutate.mjs`: the TSV's file column becomes `common/src/game/…`, and
  the engine gate runs **once** (159 mutants, not 477). Per-port UI mutants stay per-port: they mutate
  the port's own renderer, and the gate's list is per-port for exactly that reason.
- `common/fixtures/cases.txt`: the oracle moves from `snes/fixtures/`, so three `FIXTURES :=` lines and
  `gen_fixtures.mjs`'s output path change. Its trailing checksum is the guard that the runners still
  read the same bytes, and it must not move.
- `common/tools/art_shapes.py`: gb's `SHAPES` table becomes the master, with the Game Gear's
  `importlib` import (already the pattern, `make_art.py:38`) and each port's encoder — 2bpp chunky,
  4bpp planar, 4bpp planar-with-sprites — kept in the port. **The lesson of the planar bug is
  honoured**: the encoder is per-platform, the gate that inverts it is per-platform, and the canvas is
  the shared third party. A single shared encoder is exactly the thing that must not be built.

## 3.5 The build edits, file by file — as executed

| Build system                                       | Edit, and what the build added to the plan                                                                                                                                                                         |
| -------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `snes/test/Makefile`                               | `COMMON := ../../common`, `ENGINE := $(COMMON)/src/game/*.c`, `RULES`/`FIXTURE_RUNNER`/`TEST_H` name `common/test`, `-I$(COMMON) -I$(COMMON)/test`; gains `sync-test`                                              |
| `gb/test/Makefile`, `gamegear/test/Makefile`       | The same, by `../../common`. `FIXTURES` still points at `../../snes/fixtures/cases.txt` — phase 3 is open, the oracle is shared by reference today                                                                 |
| `snes/Makefile`                                    | Not a wildcard: append `$(wildcard ../common/src/game/*.c)` to `CFILES` **after** the include, in the engine's old slot so link order is unchanged, recompute `OFILES`, and add `$(ROMNAME).sfc: $(OFILES)` (§2.5) |
| `snes/tools/snes.sh`                               | Mount the repo root, `-w /src/snes` for the ROM build, `-w /src/snes/test` for the suite, keep `:Z` for podman (§2.5)                                                                                              |
| `gb/tools/gb_rom.mjs`, `gamegear/tools/gg_rom.mjs` | A `home(rel)` resolver: an engine key keeps its `src/game/x.c` name, so the translation units are named as they always were, and resolves against `common/`                                                        |
| `*/tools/mutate.mjs`                               | `home(file, portRoot, sharedRoot)` maps the list's `src/game/…` column to the shared tree; `common/` is copied beside the port's copy; the tree digest covers both                                                 |
| `*/tools/engine_sync.*`                            | Two comparison scripts (61 and 65 lines) deleted; one **ban** in `common/tools/engine_sync.py`, in Python, run by every port's `make test` (§2.5, no node in the image)                                            |
| `.gitignore`                                       | The shared engine gains the SNES build's `*.ps *.asm *.asp *.obj *.dbg`: the ROM build drops intermediates beside its sources, in the shared tree as in the port's                                                 |
| The ports' ROMs of record                          | Unchanged: they stay in the ports, where the docs quote their hashes                                                                                                                                               |

## 3.6 What the shared library buys that the copies cannot

The copies can prove the **engine's bytes** agree (the sync test, `153 580` rules checks, `878` shared
scenarios). They cannot prove the **ports' decisions** agree: `rank_label` versus `card_face`, `sb_num`
versus `sb_uint`, one seed signed and one unsigned, two hand-typed offset tables. Every one of those is
a rule about the _game_ that lives in a port, and the gates are written per-port, so a rule can be true
on one cart, false on another, and green on both — which is precisely how the seed bug survived on the
Game Boy after being fixed on the Game Gear. The kernel is where the game's visible decisions stop
being per-port.
