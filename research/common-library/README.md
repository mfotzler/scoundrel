# One library for three cartridges

**Question.** The rules exist three times (`snes/src/game`, `gb/src/game`, `gamegear/src/game`), and
three ports carry their own UI, tests, tools and art. How much of that can become a single common
library the three ports compile, instead of copies kept in step by tests? _(Asked at `fdcd79c`; the
first two tiers of the answer have since landed, and the files named above are gone.)_

**Method.** Nothing below is an impression. Every number is measured off this tree: byte hashes over
the three port trees, function-level diffs of the two handheld UIs, the include and build mechanics
of all three toolchains, and the container mount the SNES build runs in. The measurements are in
[01-census.md](01-census.md), the constraints they imply in
[02-constraints.md](02-constraints.md), and `census.py` re-runs them: `--then=fdcd79c` measures the
tree the census was taken on, out of git, and plain `census.py` measures the tree as it is now.

## The answer, in one table

| Tier                                                                | What                                                                                                               | Shareable?                                      | Verification                                    |
| ------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------ | ----------------------------------------------- | ----------------------------------------------- |
| **The engine**                                                      | 8 files, 552 lines, byte-identical three times, 0 file-scope globals, includes only `<stdint.h>` + its own headers | **Landed, unchanged**                           | Every ROM's bytes must not change               |
| **The rules suite and the fixture runner**                          | `test_rules.c` 1 340, `fixtures.c` 671, `test.h` 73 — byte-identical three times                                   | **Landed, unchanged**                           | The check counts must not move (153 580 / 878)  |
| **The mutation list**                                               | `snes/tools/mutants.tsv`, already read by all three gates by relative path                                         | **Yes, and the gate runs 3× today**             | 159 mutants killed, once                        |
| **The layout, as numbers**                                          | the widths and 14 state offsets: hand-typed in two ports' headers, and 37 more keys typed in TOML by the SNES gate | **Landed: one header, 42 asserts, three gates** | the three hashes, the probe page, the manifests |
| **The 8-bit UI kernel**                                             | 26 functions byte-identical between `gb` and `gamegear` (396 lines) + 9 at ≥90 % (236 more)                        | **Yes, for 2 of 3 ports**                       | ROM bytes change; the emulator gates re-run     |
| **The shared UI test suite**                                        | `test_ui.c` is 56 % shared between the handhelds, 4 % with the SNES one                                            | Partly — the kernel's half                      | UI check counts preserved per port              |
| **The renderer, art, crt0, ROM header, mocks, screenshot decoders** | The hardware surface: 3 shared function names out of 17 on the shim; 0 of the SNES SDK's 45                        | **No** — measured, not assumed                  | Stays per port                                  |

**The size of the prize, measured.** 11 files are byte-identical across two or three ports: **5 272
redundant lines** — 17.0 % of the 31 066 lines the three ports carry in git, 18.6 % of their 28 288
lines of code and tooling. (The denominators are git-tracked files, because that is what
`census.py --then=fdcd79c` re-measures; the first draft of this document quoted 31 291 / 26 030 from a
working tree that also held untracked build output. The redundant line count is the same in both:
5 272.) On top of that, **632 lines** of the two handheld UIs are one kernel's worth of code
(396 of it byte-identical, function for function).

## What landed, measured on the shared tree

Phases 2 and 3 — one engine, one rules suite, one fixture runner, one mutation list — are in the tree
now. `census.py`'s section 5 prints the state, and `make sync-test` in every port is the gate:

| What               | Measured after the move                                                                                                                                                                                                                                                                                                                                                                                                                       |
| ------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| The engine         | `common/src/game`, 8 files, 552 lines, sha256 `8e284c72dc8498b4…` — one copy, compiled by 65816, sm83 and z80                                                                                                                                                                                                                                                                                                                                 |
| The ABI header     | `scoundrel_abi.h`, the tree's 9th shared file (817 lines in all, sha256 `848312bf9208f9a4…`): 42 asserts, 22 compiled by the SNES build and 27 by each handheld, and both offset lists                                                                                                                                                                                                                                                        |
| The gates on it    | `snes/tools/abi_probe.sh` (816-tcc's widths, from its `.ps`), `gg_probe.mjs` (the cartridge's 14 offsets vs the header: 14 of 14, exit 1 on a mismatch), `snes/tools/manifest_offsets.py` (the luna manifests: 37 keys, 12 reads, all named)                                                                                                                                                                                                  |
| The rules suite    | `common/test`, 3 files, 2 084 lines (`test_rules.c` 1 340, `fixtures.c` 671, `test.h` 73), sha256 `857b5b481de4a722`                                                                                                                                                                                                                                                                                                                          |
| The cartridges     | `ae5cb00a4f0d8f54…` `.sfc` 262 144 B, built clean in the container; `28a695bb…` `.gb`, `1af2676e…` `.gg` — all three `cmp`-identical to the baseline. **Dated 2026-12-09:** branch `gb-seed-print` moves the Game Boy's cart to `bd0f4c7b1a10297e…`, because its signed seed print is a defect and a fix moves bytes; the pre-fix commit rebuilt in a worktree reproduces `28a695bb…` exactly, and the SNES and Game Gear carts are unchanged |
| The suites         | rules 153 580 × 3, fixtures 878 × 3, UI 65 112 (SNES) / 624 (GB) / 3 221 (GG), sync ban × 3                                                                                                                                                                                                                                                                                                                                                   |
| The mutation gates | 159 mutants, **159 killed** in each of the three ports, over one engine file                                                                                                                                                                                                                                                                                                                                                                  |
| Deleted            | 22 files of engine and suite copies, 5 272 redundant lines, and the two `engine_sync.mjs` comparison scripts (61 and 65 lines) — replaced by one 134-line ban                                                                                                                                                                                                                                                                                 |

Three findings came out of doing it, and each is now written where it bit:

- **PVSnesLib's `SRC` is one directory, not a list.** `snes_rules` globs `$(SRC)/*.c` by string
  concatenation, so a list yields the bare word `src` — which matches the _directory_, silently drops
  `src/ui/snes/*.c` from the build, and lands the word `src` in the generated `linkfile`. The next
  stage of that build linked the port's stale `.obj` files and died on
  `LOAD_FILE_DATA: Could not open file "../common/src/game/cards.obj"`. The Makefile now appends the
  shared sources after the include, in the slot the engine's own glob used to occupy, and re-declares
  the link's prerequisites, because `%.sfc: $(OFILES)` was expanded before they had names.
  (`snes/Makefile`, and 03-design.md §3.5.)
- **A gate that cannot run in the port's test command is a gate that does not run.** The SNES port's
  `make test` runs in the container image, which has make, gcc, clang and python and **no node**:
  the sync gate came back `Error 127`. It is Python now, and every port's `make test` runs it.
- **The three cartridge compilers do not agree about the state, and phase 0's first build said so.**
  816-tcc sizes an `enum` as an `int` — **2 bytes** where SDCC's 8-bit ports make it 1 — so the SNES's
  `game_state_t` is **76** bytes and every offset from `score` up is one higher: `score` +68 against
  +67. Two comments in this tree claimed the 65816 made an `enum` one byte and the state 75 "on both";
  measured false, and corrected in the files that said it. The header asserts each layout on the
  compiler that owns it, and the fix is not cosmetic: the SNES port's five luna manifests read the state
  by offset (`"ui_game+65"`), 37 asserted keys in a file no C compiler opens. (02-constraints.md §2.9
  has the widths, the assert spelling each compiler fails on, and why the typedef-array form — the
  obvious one — is **silent on SDCC** and the function-body trick moves the ROM at byte 290.)
- **The ban caught a copy the comparison gate would have blessed.** Mid-session, `snes/src/game/rng.h`
  reappeared in the port tree — the tree is under Syncthing, which has silently restored deleted files
  here before. The old gate compared trees, so a restored byte-identical copy was an **`identical`
  pass**; the new gate calls it a defect, which is the whole argument for banning copies instead of
  counting them.

**The acceptance test for the whole migration is one sentence:** for every phase that claims not to
change behaviour, the three cartridges come out byte-for-byte identical to the baseline hashes —
`ae5cb00a…` `snes/scoundrel.sfc`, `28a695bb…` `gb/scoundrel.gb`, `1af2676e…` `gamegear/scoundrel.gg`
(the table in [04-migration.md](04-migration.md)). That test is valid because the toolchain is
deterministic — two builds of one manifest produce identical linked bytes (measured in the Game Gear
manifest's own checks: `e160f911…` twice) — and because no ROM source embeds a path: the six `__FILE__`
uses in the tree are all in the host test harness. So moving a source file's location cannot move a
byte of the cartridge, and "nothing changed" is a hash, not a promise.

## What the duplication costs, measured this week

- **The seed defect existed twice, and the two copies were fixed two months and one commit apart.**
  `gamegear/src/ui/gg/screen.c` printed `SEED -31003` and was fixed to `SEED 2197328771`
  (commit `7923fec`). The identical chain — `gb/src/ui/gb/screen.c:79` `static uint16_t shown_seed;`,
  printed at 627 and 696 through `(int16_t)` — **shipped in the Game Boy cartridge until 2026-12-09**:
  measured on the cart, the end panel said `SEED -575` for a run dealt from 4 055 629 249, and its
  suite's check was the label (`line_has(9u, "SEED")`), which `-575` satisfies. Fixed with the Game
  Gear's `sb_uint`, on its own branch (`gb-seed-print`), with the Game Boy's suite asserting digits
  (629 checks, up from 624) and a two-cart A/B as its gate: same script, same run, three presses,
  health 17, 4, 0, score −186, killer `6S` on both carts, `SEED -575` on the pre-fix cart against
  `SEED 4055629249` on the fixed one. One kernel, one fix — and the price of two copies is what the
  second cart paid in the meantime.
- **The 159-mutant gate ran three times, because the engine existed three times** — 477 mutant
  compiles per full sweep — on a list that was already shared by reference (both handheld gates read
  `snes/tools/mutants.tsv`, their `mutate.mjs` line 49, with the comment "The list is the SNES port's
  … and that is the point"). The three gates stay, and they should: the same 159 wrong rules proven
  on 65816, sm83 and z80 is worth 477 compiles. What went away is the _file_: after the move each of
  the three gates mutates one engine, and all three measured 159 killed, 0 survived.
- **Two ports carry the same fact about the engine struct by hand**: `OFF_HEALTH 0u`, `OFF_DECK 21u`,
  `OFF_DECK_LENGTH 65u`, `OFF_SCORE 67u` in `gb/src/ui/gb/gb_layout.h:172` **and**
  `gamegear/src/ui/gg/gg_layout.h:134`. If a field is ever inserted, that is two silent breaks. The
  engine move does not fix this; phase 1 does, and it is still the cheapest open phase.
- **The `engine_sync` test existed only because of the copies** — 61 and 65 lines, plus a Makefile
  target, plus the doc sections that explain it. It compared two trees and printed `identical`, which
  is the weakest possible thing a gate about copies can do: mid-session, when the copies were deleted,
  Syncthing restored `snes/src/game/rng.h` in the port tree, and the comparison gate called that a
  **pass**. The replacement is a ban, in `common/tools/engine_sync.py`: no port tree owns an engine or
  suite file, and every port's build has to name the shared tree. It failed on the restored file the
  moment it appeared. (It is not a compile-time assert, and cannot be: SDCC will not fold `offsetof`
  in a constant expression — 02-constraints.md §2.8 — so the offsets stay measured on the cartridge by
  the probe, and the `sizeof` facts are the ones a compiler can police.)
- **The planar tile-format lesson was learned twice in shape**: the art's byte format is a fact per
  platform (2bpp GB, 4bpp planar Game Gear, 4bpp planar SNES with sprites), and each port had to
  build its own encoder and its own gate. The shared part is the _shape_ table, and the Game Gear
  already imports the Game Boy's (`gamegear/tools/make_art.py:38`, "Imported, never copied") — that
  is the pattern working, at one pair of ports.

## The plan, ranked

The phases and their acceptance tests are in [04-migration.md](04-migration.md). In short, with the
state of each as of this writing:

1. **Pin the ABI, change no paths.** An assert header (`sizeof`) compiled on the cartridge builds, and
   the probe pages that already print those numbers on cartridge. Hours, zero risk. **Not done** — the
   shape is settled (02-constraints.md §2.8: SDCC folds `sizeof`, not `offsetof`, and the host lays
   the state out at 80 bytes where the cartridge uses 75), and `03-design.md` §3.2 is the sketch.
2. **One engine, three builds.** **Landed.** The 8 files moved to `common/src/game/`; the edits were 3
   test Makefiles, 2 romdev manifests, 1 container mount, and the `CFILES`/`OFILES`/link-prerequisite
   block in `snes/Makefile`. The gate: three unchanged cartridge hashes, and they held.
3. **One rules suite, one fixture runner, one mutation list.** **Landed.** 2 084 lines × 3 → × 1, and
   the list was already shared by reference. Each port's gate mutates the one engine: 159 killed per
   port, and a full three-port sweep is 477 compiles **by design** — that is what "proven on three
   CPUs" costs, and it is a measurement, not the duplication. What died is the _file_: one engine
   edited per rule, and the mutation list is one list.
4. **The 8-bit UI kernel** — the only phase with real design work and a real ROM change, and the one
   that carries the seed fix for both handhelds. Its seam is measured: the 7 functions that fall below
   70 % similarity are exactly the hardware-facing ones. **Not done.**
5. **Stop where the measurement says stop**: [05-not-shared.md](05-not-shared.md) is the list, with the
   numbers that justify each line. Honoured: the renderers, art, crt0, headers, mocks, decoders and
   emulator gates all stayed per port.

## Read next

| File                                   | What is in it                                                              |
| -------------------------------------- | -------------------------------------------------------------------------- |
| [01-census.md](01-census.md)           | Every measurement: identical files, near-identical functions, tool overlap |
| [02-constraints.md](02-constraints.md) | The toolchain, ABI, linker, container and cost facts that shape the design |
| [03-design.md](03-design.md)           | The target tree, the seam, and the exact build-mechanic edits              |
| [04-migration.md](04-migration.md)     | Phases, each with an acceptance test and a rollback                        |
| [05-not-shared.md](05-not-shared.md)   | What stays per port, with the measurement that proves it                   |
| [06-questions.md](06-questions.md)     | The decisions that are yours, and what is still unmeasured                 |
