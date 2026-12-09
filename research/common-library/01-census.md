# 1. The census: what is duplicated, measured

Method, so every number here can be re-run: `python3 research/common-library/census.py --then=fdcd79c`.
That revision is the one the census was taken on — one engine copy and one suite copy per port — and
the flag reads the trees out of git, so the numbers below survive the migration they recommended.
Plain `census.py` measures the tree as it stands, and its section 5 is the after-state. It walks the
three port trees (vendor, build and cache directories excluded), hashes every source, computes
line-sequence similarity between candidate pairs (`difflib.SequenceMatcher`, `autojunk=False`), parses
C function bodies by brace matching, and classifies each shared-name function by similarity. Files
counted: `.c .h .s .py .mjs .tsv .txt .sh .json .md`, **the files git tracks** — the first draft of
this document measured a working tree and so counted 225 lines of untracked build output, which moved
the denominators and nothing else. Two denominators, both measured at `fdcd79c`: the whole port trees
(sources, tools, fixtures and the port's own docs) are **snes 9 359, gb 10 258, gamegear 11 449 —
31 066 lines**; the code and tooling under `src/`, `assets/`, `test/`, `tools/` is **8 495 / 8 260 /
9 411 — 26 166**.

## 1.1 Byte-identical, across ports

Eleven files exist in three ports with **identical bytes**. Redundant lines are the copies beyond the
first: **5 272**, which is 17.0 % of the ports' 31 066 lines and 20.1 % of the 26 166 lines of code and
tooling.

| Lines | ×ports | The files           | Role                       |
| ----- | ------ | ------------------- | -------------------------- |
| 1 340 | 3      | `test/test_rules.c` | The rules suite            |
| 671   | 3      | `test/fixtures.c`   | The shared-scenario runner |
| 245   | 3      | `src/game/game.c`   | The engine                 |
| 111   | 3      | `src/game/game.h`   | The engine                 |
| 73    | 3      | `test/test.h`       | The suite's harness        |
| 56    | 3      | `src/game/deck.c`   | The engine                 |
| 54    | 3      | `src/game/cards.h`  | The engine                 |
| 40    | 3      | `src/game/cards.c`  | The engine                 |
| 27    | 3      | `src/game/deck.h`   | The engine                 |
| 10    | 3      | `src/game/rng.c`    | The engine                 |
| 9     | 3      | `src/game/rng.h`    | The engine                 |

Engine 552 lines × 3; test core 2 084 × 3. Nothing else in the tree is byte-identical across ports —
the rest of the duplication is near-identical, which is a different problem with a different seam.

**Why they are identical at all**: each port mirrors the same relative layout, so the shared files can
include by relative path — `test_rules.c:23` `#include "../src/game/cards.h"` compiles from
`snes/test`, `gb/test` and `gamegear/test` unchanged, and `gb/test/Makefile:30` names the shared
oracle as `FIXTURES := ../../snes/fixtures/cases.txt`. All three test directories sit at the same depth
two levels under the root. **That is the fact that makes a shared suite possible without editing it**: a
shared file included as `../../common/src/game/cards.h` is equally valid from all three.

## 1.2 The two handheld UIs: function-level

`gb/src/ui/gb/{screen.c,play.c,ui.c}` beside `gamegear/src/ui/gg/{screen.c,play.c,ui.c}`. File
similarity: `screen.c` 75.1 % (1 060 / 1 184 lines), `play.c` 87.6 % (337 / 348), `play.h` 75.6 %,
`ui.c` 14.8 %. Function similarity over the 53 shared-name functions:

| Bucket           | Functions | Lines | What it is                                            |
| ---------------- | --------- | ----- | ----------------------------------------------------- |
| Byte-identical   | 26        | 396   | One kernel, written twice                             |
| ≥ 90 % similar   | 9         | 236   | The same code, re-worded for the platform's constants |
| 70 – 89 %        | 11        | 204   | Same shape, platform's geometry and row budget inside |
| < 70 %           | 7         | 380   | **The hardware seam** — see below                     |
| All shared names | 53        | 1 216 |                                                       |

The 26 identical functions, with the lines they cost twice:

```
screen.c  view_changed 63   screen_redraw 27  centre_tile 19  sb_num 17  suit_tile 13  card_engaged 13
          copy_text 9   sb_init 9   fill_rect 9   str_len 8   sb_str 8   mark_dirty_row 7   sb_ch 7
          suit_letter 4
play.c    publish_state 45  engage 44  msg_num 20  avoid 18  move_cursor 14  msg_init 9
          msg_str 8   play_frame 7   play_pad 6   seed_of 4
ui.c      field_offset 4   probe_offset 4
```

The 9 at ≥ 90 %: `draw_card` 96.1 % (51), `paint_over` 95.2 % (42), `draw_hud` 97.4 % (39),
`screen_show` 96.7 % (30), `publish_view` 95.5 % (22), `draw_engaged` 94.7 % (19), `draw_line` 90.9 %
(11), `screen_rows_dirty` 90.9 % (11), `new_game` 90.9 % (11). **632 lines in the top two buckets.**

The 7 below 70 % are exactly the port's own hardware, which is the seam the design has to respect:
`screen_flush` 34.7 % (the row stream and its VDP writes), `screen_init` 51.1 % (the tile-set upload
and the display registers), `ui_probe_report` 4.0 % (the probe page, an address-spelled page),
`ui_run` 45.3 % (the frame loop), `put` 42.1 % (the cell write), `draw_cursor` 29.3 % (four sprites
versus a tile-plot cursor), `draw_help` 60.0 %. Nothing in that set is shareable, and nothing outside
it needs to be.

Naming drift, the cost of two copies: `gb` has `rank_label`/`card_label`, `gamegear` has
`card_rank_face`/`card_face`/`suit_letter_tile` — **the same rule, "a card is named the way its face
names it", spelled with two vocabularies**, and `gamegear` has `sb_uint` where `gb` has only
`sb_num`. That is how the seed's sign diverged between them (1.4).

## 1.3 Test suites and tooling

| Pair                                       | Similarity    | Lines             | Reading                                                      |
| ------------------------------------------ | ------------- | ----------------- | ------------------------------------------------------------ |
| `test_rules.c` snes ↔ gb ↔ gg              | **100 %**     | 1 340 × 3         | One suite, three copies, no per-port content at all          |
| `fixtures.c` snes ↔ gb ↔ gg                | **100 %**     | 671 × 3           | The same shared-scenario runner                              |
| `test.h` snes ↔ gb ↔ gg                    | **100 %**     | 73 × 3            | The harness, including its `__FILE__` asserts                |
| `test_ui.c` gb ↔ gg                        | 56.2 %        | 629 / 901         | Half the handheld UI suite is one suite                      |
| `test_ui.c` snes ↔ gb / snes ↔ gg          | 3.7 / 3.8 %   | 1 173             | The SNES UI suite is its own thing (and 65 112 checks of it) |
| `mutate.mjs` gb ↔ gg / snes ↔ gb           | 91.8 / 79.6 % | 219–223           | Three copies of one gate, all reading the same TSV           |
| `engine_sync.mjs` gb ↔ gg                  | 76.2 %        | 61 / 65           | Two copies of the guard that exists only for the copies      |
| `test/Makefile` gb ↔ gg / snes ↔ gb        | 61.8 / 34.5 % | 65–85             | Same targets, per-port compiler and page layout              |
| `seed_probe.c` snes ↔ gb                   | 76.8 %        | 69 × 2            | Two probes of one seed path (`gamegear` has none)            |
| `*_rom.mjs` gb ↔ gg                        | 41.8 %        | 318 / 343         | Two manifests, deliberately: the platforms differ            |
| `screen_text.mjs` gb ↔ gg                  | 33.2 %        | 228 / 393         | Two decoders: 2bpp chunky versus 4bpp planar                 |
| `check_art.py` gb ↔ gg                     | 24.8 %        | 188 / 312         | Two art gates, one canvas                                    |
| `make_art.py` gb ↔ gg                      | 19.9 %        | 500 / 396         | Low **by design**: gg imports gb's shapes (1.5)              |
| `make_art.py` snes ↔ gb, `artcore.py` ↔ gb | 5.7 / 10.0 %  | 1 082 / 539 / 500 | The SNES art is a second lineage (16×16, a font bank)        |

## 1.4 The tax, in this week's commits

- **One defect, two cartridges.** `SEED -31003` was found and fixed on Game Gear
  (`gamegear/src/ui/gg/screen.c`: `shown_seed` and `sb_uint` are now `uint32_t`, `7923fec`). The
  identical chain is live in the shipped Game Boy ROM: `gb/src/ui/gb/screen.c:79`
  `static uint16_t shown_seed;`, printed at 627 and 696 as `sb_num(&sb, (int16_t)shown_seed)`. The
  Game Gear's suite now pins the digits; the Game Boy's still checks the label.
  **Closed on 2026-12-09, on branch `gb-seed-print`**, by the same commit's measurements: the chain is
  the Game Gear's fix (`sb_uint`, `uint32_t` all the way), the Game Boy's suite now pins digits (629
  checks), and the two carts were run through one script — `SEED -575` on the pre-fix cart,
  `SEED 4055629249` on the fixed one, the run identical. The Game Boy's ROM bytes moved
  (`28a695bb…` → `bd0f4c7b…`), which is what a fix looks like; the census's counts of duplicated
  drawing code are unchanged, and this is the class of defect that duplication is priced in.
- **Three mutation sweeps** over one engine: 159 mutants per port (`*/tools/mutate.mjs:49` —
  `join(repo, 'snes/tools/mutants.tsv')`), so 477 mutant compiles per full sweep of a shared library.
- **The engine's struct offsets, hand-spelled twice**: `gb_layout.h:172` and `gg_layout.h:134` both
  declare `OFF_HEALTH 0u … OFF_DECK 21u, OFF_DECK_LENGTH 65u, OFF_SCORE 67u`. The probe dumps that
  the docs quote are decoded through those numbers.
- **The guard for the copies**: `engine_sync.mjs` × 2, the `sync-test` Makefile target, the doc
  sections that explain the arrangement, and the habit of re-grepping after every write because a
  synchroniser has reverted shared files before.

## 1.5 Facts that make the engine a library already

Measured over `snes/src/game/*.c|h`, all three copies identical:

- **0 file-scope mutable globals.** Every function is pure over a caller-supplied
  `game_state_t *`. (The count of file-scope definitions is 0.)
- **0 hardware includes.** The includes are `<stdint.h>` and its own four headers, by bare name
  (`game.c:11` `#include "game.h"`) — no path assumptions to unwind.
- **A published ABI, measured on cartridge and partly enforced at compile time.** The Game Gear probe
  prints `sizeof(game_state_t)` 75, `sizeof(game_status_t)` 1, `sizeof(void *)` 2 and the 14 state
  offsets; the Game Boy fills `state_size`, `status_size`, `probe_size` (`gb/src/ui/gb/ui.c:78-80`); the
  emulator gate compares the report with the published list. The two handhelds **do** assert two of
  those facts where a compiler sees them — `_Static_assert(sizeof(game_state_t) == 75u)` and
  `sizeof(game_status_t) == 1u`, guarded by `#ifdef __SDCC` at `gb_layout.h:200-202` and
  `gg_layout.h:150-152` — and record from experience why they assert nothing else: SDCC does not fold
  `offsetof` in a constant expression (`gb_layout.h:190-199`), and a host build of the same sources
  lays the state out at 80 bytes, so the asserts must not run there. The SNES port has **0
  `_Static_assert` in `snes/src`**: its gate reads symbols. What is asserted nowhere, on any port, is
  the fact that shipped the seed bug — the seed's width — and the offsets are hand-typed in two ports'
  layout headers and quoted in prose by the gates (1.4).
  **Superseded by phase 0**, a day later: the seed's width, the state's size, the `enum`'s width, the
  pointer width and the arithmetic widths are now asserted on all three cartridge compilers
  (`common/src/game/scoundrel_abi.h`, 42 asserts — 22 compiled by the SNES build, which had none), the
  offsets are typed once and gated on the silicon (`gg_probe.mjs`) and in the luna manifests
  (`manifest_offsets.py`), and the sentence above's quiet assumption that the SNES layout is the
  handhelds' is **measured false**: 816-tcc sizes the `enum` as an `int`, so its state is 76 bytes and
  `score` sits at +68, not +67 (02-constraints.md §2.9).
- **The API's width-sensitive spots, listed**: `int` returns in `can_avoid`, `avoid_room`,
  `is_weapon_usable`, `can_engage_card`, `engage_card(…, int use_weapon)`, `can_complete_room`,
  `complete_room` (`game.h:82–109`), `is_same_card`, `is_potion`, `is_weapon` (`cards.h:41–44`), and
  `cards.c:34` `int is_red`. Every one returns 0/1, so 16-bit versus 32-bit `int` is harmless today —
  and it is exactly the spot where a shared build needs an assert, because the seed bug of 1.4 is a
  width bug in the layer above.
- **The art shapes are already shared by import, one pair at a time**:
  `gamegear/tools/make_art.py:38` loads `gb/tools/make_art.py` with `importlib` — "Imported, never
  copied: the two handhelds draw the same shapes, and a gate compares the packs" — and the Game Gear's
  art gate compares its packs against gb's `SHAPES` table. The pattern exists in the tree.
