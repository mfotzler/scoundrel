# 6. Decisions, and what is still unmeasured

## Decisions that are not mine to make

**1. Where the library lives.** `common/` at the repo root (root dirs today: `src snes gb gamegear web
tests scripts build dist research`) — recommended: it is visible to all three build systems, to
`npm run check`, and to a reader. Alternatives: `snes/common` (leaves the shared tree inside one port,
which the docs then have to explain), `libscoundrel/` (names it as a product, see 7).

**2. The SNES container mount.** The ROM build mounts `snes/` at `/src` (§2.5), so a root-level
`common/` needs `snes/tools/snes.sh:33-34` widened to the repo root with `-w /src/snes`. One line,
with the SELinux `:Z` label kept. **Fallback, if that is unwanted**: phases 1–4 run for the two
handhelds, the SNES keeps a copy with one sync test guarding it — 5 272 lines leave the handhelds'
trees, the repo net-shrinks by 2 636, and two of three mutation sweeps go. My recommendation: widen
the mount, and let phase 1 prove it on the SNES's own five luna manifests.

**3. The engine's `int` returns.** Keep them (phases 0–4 stay byte-identical, the ABI header asserts
the widths) or widen to `int16_t`/`uint8_t` (cleaner, and the ROM hashes move on all three carts).
Recommendation: keep, decide later. The width _bug class_ is closed by the assert either way; the seed
defect was in the UI layer's formatters, not the engine's `int`s.

**4. How far to go now.** Phases 0–4 are a day's work, byte-verifiable, and delete 22 files and 5 272
lines. Phase 5 (the 8-bit kernel) is a real design project that changes two cartridges. Recommendation:
land 0–4, look at the tree, then decide 5 with the kernel's API sketched on paper first
(§3.3's `uichw_*` list is the sketch).

**5. The Game Boy's signed seed, today.** `gb/src/ui/gb/screen.c:79,627,696` — a live defect in a
shipped ROM, found on the Game Gear and fixed there. It is one small commit with its own suite checks
(the five the Game Gear got). It does not need this refactor; the refactor makes it impossible to
reintroduce. **Recommendation: fix it now, on its own branch, and re-measure the Game Boy ROM.**

**6. Moving the fixture oracle.** `snes/fixtures/cases.txt` → `common/fixtures/cases.txt` touches more
files than it should: `tests/snes-fixtures.test.ts:28`, three test Makefiles, two port manifests, two
`mutate.mjs`, two `*.sh`, the engine header's own comment (`gb/src/game/game.h`, `gamegear/src/game/game.h`),
and six doc lines. It is the right home; it is the phase with the widest diff. Recommendation: do it
last of the byte-invariant phases, as a single commit that changes no rule.

**7. Is this a library, or a directory?** An internal `common/` needs no public API discipline. A real
library — documented, versioned, its own README, its own test suite, its header list published, the
ports as consumers — is a bigger promise: the ABI header becomes the contract, the fixture oracle
becomes the compliance test, and the UI kernel probably stays out of it (it is two ports' renderer
plumbing, not the game). Recommendation: name and scope it in the phase-0 commit message, and pick the
small promise unless a fourth port is planned.

**8. Is a fourth cartridge planned?** The kernel's value is ~2× today (632 lines shared by the
handhelds) and 3× if a fourth tilemap port exists (NES, PC Engine, MSX: the same staged-name-table
model). Rules, suite, fixtures and gate are 3× today. The answer changes phase 5's priority, not
phases 0–4's.

**9. Where the shared kernel's mutants live.** The gate supports layers (`gamegear/tools/mutate.mjs:45`
reads `MUTATE_GATE`), so `MUTATE_GATE=engine` on `common/src/game` runs once, and kernel mutants
(a formatter, the view diff, a paint row) ride with the ports that compile the kernel. The TSV's file
column names the shared tree; that is the one line the gate's list must say.

## What is measured and what is not

Measured, in this folder: byte-identity of 11 files across three ports (5 272 redundant lines of 26 030);
function-level similarity of the handheld UIs (26 identical / 396 lines, 9 ≥ 90 % / 236, 11 at 70–89 %,
7 < 70 %); the shim and SDK surface (10 / 17 / 45 declarations, 3 shared, 0 SNES overlap); the tool
similarities; the include mechanics (bare engine includes, both build systems flatten,
`gg_rom.mjs:52`, `snes/Makefile:35-42`); the container mount (`snes.sh:33-34`); determinism and
`__FILE__`-freedom; the three ROM hashes.

**Not measured** — the gaps, each with the cheap way to close it:

| Gap                                                                             | How to close it, cheaply                                                                                          |
| ------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------- |
| The SNES toolchain's `sizeof(int)` / `sizeof(long)` / pointer model             | Phase 0's assert header, compiled by the SNES build; print the widths from the same probe the luna manifests read |
| romdev's manifest with sources in a repo-root `common/`                         | One build of a copy-moved Game Gear tree, comparing the ROM hash to `1af2676e…` — the exact phase-1 test          |
| PVSnesLib's makefile with `../common/src/game/*.c`                              | `./snes/tools/snes.sh rom` in the container, then the hash of `scoundrel.sfc` vs `ae5cb00a…`                      |
| The SNES font's shapes versus the handhelds' `SHAPES` table                     | A shape-for-shape comparison of the 8×8 glyphs, not a text diff (the files are 5.7 % similar as text)             |
| How much of the Game Boy UI suite is kernel checks (629 lines)                  | The same function-name census, run over `gb/test/test_ui.c` and `gamegear/test/test_ui.c` (56.2 % as files)       |
| Whether `gen_fixtures.mjs` reads any engine path (it generates from TypeScript) | Read its file list; the fixture move must not touch it beyond the output path                                     |
| Whether a shared `.mjs` under `common/` passes ESLint unchanged                 | `npm run check` after phase 2 — the files are lint-clean where they stand, so this is a formality                 |

**One guarantee is given up, on purpose.** The sync test measures "the three copies are byte for byte
identical", which is a real measurement on three trees. After the move there is one tree, so the test
is vacuous and is deleted. Its job is taken by two stronger things: the ABI asserts, which fail the
compile, and the ROM hashes, which prove each port builds the same bytes it built before.
