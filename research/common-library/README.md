# One library for three cartridges

**Question.** The rules exist three times (`snes/src/game`, `gb/src/game`, `gamegear/src/game`), and
three ports carry their own UI, tests, tools and art. How much of that can become a single common
library the three ports compile, instead of copies kept in step by tests?

**Method.** Nothing below is an impression. Every number is measured off this tree: byte hashes over
the three port trees, function-level diffs of the two handheld UIs, the include and build mechanics
of all three toolchains, and the container mount the SNES build runs in. The measurements are in
[01-census.md](01-census.md), the constraints they imply in
[02-constraints.md](02-constraints.md).

## The answer, in one table

| Tier                                                                | What                                                                                                               | Shareable?                          | Verification                                   |
| ------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------ | ----------------------------------- | ---------------------------------------------- |
| **The engine**                                                      | 8 files, 552 lines, byte-identical three times, 0 file-scope globals, includes only `<stdint.h>` + its own headers | **Yes, today, unchanged**           | Every ROM's bytes must not change              |
| **The rules suite and the fixture runner**                          | `test_rules.c` 1 340, `fixtures.c` 671, `test.h` 73 — byte-identical three times                                   | **Yes, today, unchanged**           | The check counts must not move (153 580 / 878) |
| **The mutation list**                                               | `snes/tools/mutants.tsv`, already read by all three gates by relative path                                         | **Yes, and the gate runs 3× today** | 159 mutants killed, once                       |
| **The 8-bit UI kernel**                                             | 26 functions byte-identical between `gb` and `gamegear` (396 lines) + 9 at ≥90 % (236 more)                        | **Yes, for 2 of 3 ports**           | ROM bytes change; the emulator gates re-run    |
| **The shared UI test suite**                                        | `test_ui.c` is 56 % shared between the handhelds, 4 % with the SNES one                                            | Partly — the kernel's half          | UI check counts preserved per port             |
| **The renderer, art, crt0, ROM header, mocks, screenshot decoders** | The hardware surface: 3 shared function names out of 17 on the shim; 0 of the SNES SDK's 45                        | **No** — measured, not assumed      | Stays per port                                 |

**The size of the prize, measured.** 11 files are byte-identical across two or three ports: **5 272
redundant lines** — 16.8 % of the 31 291 lines the three ports carry, 20.2 % of their 26 030 lines of
code and tooling. On top of that, **632 lines** of the two handheld UIs are one kernel's worth of code
(396 of it byte-identical, function for function).

**The acceptance test for the whole migration is one sentence:** for every phase that claims not to
change behaviour, the three cartridges come out byte-for-byte identical to the baseline hashes —
`ae5cb00a…` `snes/scoundrel.sfc`, `28a695bb…` `gb/scoundrel.gb`, `1af2676e…` `gamegear/scoundrel.gg`
(the table in [04-migration.md](04-migration.md)). That test is valid because the toolchain is
deterministic — two builds of one manifest produce identical linked bytes (measured in the Game Gear
manifest's own checks: `e160f911…` twice) — and because no ROM source embeds a path: the six `__FILE__`
uses in the tree are all in the host test harness. So moving a source file's location cannot move a
byte of the cartridge, and "nothing changed" is a hash, not a promise.

## What the duplication costs, measured this week

- **The seed defect exists twice.** `gamegear/src/ui/gg/screen.c` printed `SEED -31003` and was fixed
  to `SEED 2197328771` (commit `7923fec`). The identical defect is **still in the cartridge you can
  ship today**: `gb/src/ui/gb/screen.c:79` `static uint16_t shown_seed;` and lines 627 and 696 print
  it through `(int16_t)`. One kernel, one fix. As it stands the fix is priced twice, and the second
  copy has no owner watching it.
- **The 159-mutant gate runs three times**, because the engine exists three times — 477 mutant
  compiles per full sweep — even though the list is already shared by reference (both handheld gates
  read `snes/tools/mutants.tsv`, their `mutate.mjs` line 49, with the comment "The list is the SNES
  port's … and that is the point").
- **Two ports carry the same fact about the engine struct by hand**: `OFF_HEALTH 0u`, `OFF_DECK 21u`,
  `OFF_DECK_LENGTH 65u`, `OFF_SCORE 67u` in `gb/src/ui/gb/gb_layout.h:172` **and**
  `gamegear/src/ui/gg/gg_layout.h:134`. If a field is ever inserted, that is two silent breaks.
- **The `engine_sync` test exists only because of the copies** — 61 and 65 lines, plus a Makefile
  target, plus the doc sections that explain it. A shared engine deletes it and replaces it with a
  compile-time assert, which is stronger: it fails the build, not a nightly gate.
- **The planar tile-format lesson was learned twice in shape**: the art's byte format is a fact per
  platform (2bpp GB, 4bpp planar Game Gear, 4bpp planar SNES with sprites), and each port had to
  build its own encoder and its own gate. The shared part is the _shape_ table, and the Game Gear
  already imports the Game Boy's (`gamegear/tools/make_art.py:38`, "Imported, never copied") — that
  is the pattern working, at one pair of ports.

## The plan, ranked

The phases and their acceptance tests are in [04-migration.md](04-migration.md). In short:

1. **Pin the ABI, change no paths.** An assert header (`sizeof`, field offsets) compiled on all three
   toolchains, and the probe pages that already print those numbers on cartridge. Hours. Zero risk.
2. **One engine, three builds.** Move the 8 files to `common/src/game/`; edit 3 Makefile lines,
   2 romdev manifests, 1 `snes/Makefile` wildcard, 1 container mount. The gate: three unchanged ROM
   hashes. This is 90 % of the value for one commit's risk.
3. **One rules suite, one fixture runner, one fixture oracle, one mutation run.** 2 084 lines ×3 → ×1,
   477 mutant compiles → 159.
4. **The 8-bit UI kernel** — the only phase with real design work and a real ROM change, and the one
   that carries the seed fix for both handhelds. Its seam is measured: the 7 functions that fall below
   70 % similarity are exactly the hardware-facing ones.
5. **Stop where the measurement says stop**: [05-not-shared.md](05-not-shared.md) is the list, with the
   numbers that justify each line.

## Read next

| File                                   | What is in it                                                              |
| -------------------------------------- | -------------------------------------------------------------------------- |
| [01-census.md](01-census.md)           | Every measurement: identical files, near-identical functions, tool overlap |
| [02-constraints.md](02-constraints.md) | The toolchain, ABI, linker, container and cost facts that shape the design |
| [03-design.md](03-design.md)           | The target tree, the seam, and the exact build-mechanic edits              |
| [04-migration.md](04-migration.md)     | Phases, each with an acceptance test and a rollback                        |
| [05-not-shared.md](05-not-shared.md)   | What stays per port, with the measurement that proves it                   |
| [06-questions.md](06-questions.md)     | The decisions that are yours, and what is still unmeasured                 |
