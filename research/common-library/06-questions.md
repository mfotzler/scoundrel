# 6. Decisions, and what is still unmeasured

## Decisions that are not mine to make

**1. Where the library lives.** **Answered by the tree: `common/` at the repo root** (root dirs today:
`src snes gb gamegear common web tests scripts build dist research`). It is visible to all three build
systems, to `npm run check`, and to a reader. The alternatives named below are now the ones a reader
would have to be told about.

**2. The SNES container mount.** **Widened.** `$ROOT:/src`, `-w /src/snes` for the ROM,
`-w /src/snes/test` for the suite, the SELinux `:Z` label kept. The fallback — share the handhelds and
guard the SNES's copy with a comparison test — is not in the tree, and the ban in
`common/tools/engine_sync.py` refuses it: a port that owns an engine copy now fails `make test`. What
the one line did not buy is in §2.5: `SRC` is one directory, the link's prerequisites need restating,
and the image has no node.

**3. The engine's `int` returns.** Keep them — phase 0 is in, and the widths are now asserted on all
three cartridge compilers: 16-bit `int` on every cartridge, 32-bit `long` on SDCC and **16-bit on
816-tcc**, 4-byte `uint32_t` everywhere (§2.9) or widen to `int16_t`/`uint8_t` (cleaner, and the ROM hashes move on all three carts).
Recommendation: keep, decide later. The width _bug class_ is closed by the assert either way; the seed
defect was in the UI layer's formatters, not the engine's `int`s. **Phase 0 is still open, so the
assert is not in the tree: the widths are today proven only by the three cartridges hashing what they
always hashed.**

**4. How far to go now.** **Phases 0, 1, 2 and 4 landed** — 22 files and 5 272 lines gone, three
cartridge hashes unchanged, three gates killing 159 of 159, and the layout pinned by 42 asserts on the
compilers that ship the cartridges. Phase 3 (the fixture oracle's home) is cheap and open. Phase 5 (the 8-bit kernel) is a real design project that
changes two cartridges. Recommendation: land 0 and 3 next, look at the tree, then decide 5 with the
kernel's API sketched on paper first (§3.3's `uichw_*` list is the sketch).

**5. The Game Boy's signed seed, today.** **Done 2026-12-09 on branch `gb-seed-print`.**
`gb/src/ui/gb/screen.c:79,627,696` was the defect this folder cites as its price: fixed in the Game
Gear's spelling (`sb_uint`, `uint32_t` through `screen_show`/`seed_shown`), with the digits asserted
(629 checks, up from 624; the old formatter put back at one site fails 2 of them), the stale
"the title shows the seed's low 16 bits" comments on both handhelds corrected, and the ROM
re-measured: the same script on the pre-fix and fixed carts, the same run, `SEED -575` against
`SEED 4055629249`, `bd0f4c7b…` in place of `28a695bb…`, with the pre-fix commit rebuilding to
`28a695bb…` exactly. The refactor is still what makes it un-reintroducible: the two formatters live in
the 8-bit kernel phase 5 moves, and `sizeof(uint32_t) == 4` is asserted on all three cartridge
compilers.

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

Measured, in this folder: the three compilers' widths and both state layouts (75 on the handhelds, 76
on the SNES, 80 on the host — §2.9, `abi_probe.sh`, the probe pages, the luna manifests); byte-identity
of 11 files across three ports (5 272 redundant lines of the
ports' 26 166 lines of code and tooling, 31 066 lines whole); function-level similarity of the
handheld UIs (26 identical / 396 lines, 9 ≥ 90 % / 236, 11 at 70–89 %, 7 < 70 %); the shim and SDK
surface (10 / 17 / 45 declarations, 3 shared, 0 SNES overlap); the tool similarities; the include
mechanics (bare engine includes, both build systems flatten, `gg_rom.mjs:52`, `snes/Makefile:35-42`);
the container mount (`snes.sh`); determinism and `__FILE__`-freedom; the three cartridge hashes; and
after the move, the shared tree itself — 8 engine files, 552 lines, `8e284c72dc8498b4…`, one suite of
2 084, three ports' suites at 153 580 / 878 and 65 112 / 624 / 3 221, three gates at 159 killed of 159.

**Not measured** — the gaps, each with the cheap way to close it. The two build-system gaps in the
first draft are closed and marked so:

| Gap                                                                             | Status, and the cheap way to close the rest                                                                                                                                                                                                                                                                                                                    |
| ------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| romdev's manifest with sources in a repo-root `common/`                         | **Closed**: both handheld ROMs built from `common/src/game` and are `cmp`-identical to `28a695bb…` / `1af2676e…`                                                                                                                                                                                                                                               |
| PVSnesLib's makefile with `../common/src/game/*.c`                              | **Closed**: a clean container build produced `scoundrel.sfc ae5cb00a4f0d8f54…`, 262 144 bytes                                                                                                                                                                                                                                                                  |
| The SNES toolchain's `sizeof(int)` / `sizeof(long)` / pointer model             | **Closed, and the answer is that it differs**: `int` 2, `long` **2**, `long long` 4, pointers **4**, `game_status_t` **2**, `game_state_t` **76** — measured out of 816-tcc's own `.ps` by `snes/tools/abi_probe.sh`, asserted on that compiler in `scoundrel_abi.h` (§2.9). The first SNES build with the header failed on it: that is the gap closing itself |
| The SNES emulator gate (the luna manifests) on the moved build                  | Open, and nearly worthless: the cartridge is byte-identical, and an emulator gate is a function of the bytes. `LUNA=luna ./snes/tools/snes.sh luna` closes it for the price of running it                                                                                                                                                                      |
| The SNES font's shapes versus the handhelds' `SHAPES` table                     | A shape-for-shape comparison of the 8×8 glyphs, not a text diff (the files are 5.7 % similar as text)                                                                                                                                                                                                                                                          |
| How much of the Game Boy UI suite is kernel checks (629 lines)                  | The same function-name census, run over `gb/test/test_ui.c` and `gamegear/test/test_ui.c` (56.2 % as files)                                                                                                                                                                                                                                                    |
| Whether `gen_fixtures.mjs` reads any engine path (it generates from TypeScript) | Read its file list; the fixture move must not touch it beyond the output path                                                                                                                                                                                                                                                                                  |
| Whether a shared `.mjs` under `common/` passes ESLint unchanged                 | **Closed**: `npm run check` runs on the tree with `common/` in it                                                                                                                                                                                                                                                                                              |

**One guarantee is given up, on purpose.** The sync test measured "the three copies are byte for byte
identical", which is a real measurement on three trees. After the move there is one tree, so that test
is vacuous. It is replaced by a **ban** — `common/tools/engine_sync.py`, run by every port's
`make test`: no port tree owns an engine or suite file, and every port's build must name the shared
tree. The ban is stronger in the way that matters, and weaker in one way worth naming: it never
verifies that the three ports' _compilers_ agree about the struct, and it cannot (SDCC will not fold
`offsetof` — §2.8). That job stays where it has always been, on the cartridge, in the probe pages, and
in the `sizeof` asserts phase 0 would add.
