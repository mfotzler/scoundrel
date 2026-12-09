# 4. The migration, phase by phase

The rule that makes this safe is the one §2.6 buys: **phases 0–4 must leave all three cartridge
hashes unchanged.** Not "must not change behaviour" — hashes.

## Baseline, as of `7de2272`

| Cartridge               | Bytes   | sha256                                                             |
| ----------------------- | ------- | ------------------------------------------------------------------ |
| `snes/scoundrel.sfc`    | 262 144 | `ae5cb00a4f0d8f54c5156aab8d3fe6378ffc2eb9a88216840d8117e2de004dba` |
| `gb/scoundrel.gb`       | 32 768  | `28a695bb4b97d2dfceec9cb78f3d4712bfc195f092ba40372bf2511a1d53fabb` |
| `gamegear/scoundrel.gg` | 32 768  | `1af2676e08ea9b1304c1611bfe554d8b79b98a37d7f84ffd9da767d789e308ff` |

Every phase below names which of these may move. A phase whose list says _none_ and whose hash moved
is not finished, and the diff is the diagnosis.

**One hash has since moved, and it is not a phase.** On 2026-12-09 branch `gb-seed-print` fixed the
Game Boy's signed seed print (the defect §1.4 of the census records as live in that ROM), so
`gb/scoundrel.gb` is `bd0f4c7b1a10297e…` — 32 768 B, global checksum `0xcd3b`. A fix moves bytes by
definition; what keeps the record honest is that the **pre-fix commit, rebuilt in a worktree from the
same manifest, reproduces `28a695bb4b97d2df…` byte for byte**, so the new hash is the change and not
the toolchain, and the gate that caught the defect is a two-cart A/B over one script (`gb/tools/gb_rom.mjs`,
"the seed on the panel is the seed the run was dealt from"). `snes/scoundrel.sfc` and
`gamegear/scoundrel.gg` are unchanged, the latter comment-only, and every phase table's claim above is
dated to the commit it was measured at.

| Phase | Change                                           | Lines moved    | ROM hashes       | Cost  | Risk                                                    |
| ----- | ------------------------------------------------ | -------------- | ---------------- | ----- | ------------------------------------------------------- |
| 0     | Pin the ABI; no paths change                     | +1 file        | none             | hours | none — compile-time only                                |
| 1     | The engine → `common/src/game`                   | 552 × 3 → ×1   | **none**         | hours | the container mount (§2.5)                              |
| 2     | The rules suite + fixture runner → `common/test` | 2 084 × 3 → ×1 | none (host code) | hours | none                                                    |
| 3     | The fixture oracle → `common/fixtures`           | 1 file         | none             | < 1 h | none — the checksum guards it                           |
| 4     | One mutation gate                                | 1 path         | none             | < 1 h | none                                                    |
| 5     | The 8-bit UI kernel, incl. the seed fix for `gb` | 632 × 2 → ×1   | **gb, gg move**  | days  | real: the renderer, so the emulator gates are the judge |
| 6     | The art shape master                             | ~1 table       | art bytes only   | days  | measure first (06)                                      |

## Landed: phases 1, 2 and 4, measured on the shared tree

Executed at the commit this folder is in. The phase table above stays as the plan; this is what the
tree says now, with the numbers the gates printed.

| Phase                 | Acceptance test, as written          | Measured                                                                                                                                                         |
| --------------------- | ------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1 — the engine        | all three cartridge hashes unchanged | `.sfc ae5cb00a4f0d8f54…` 262 144 B from a clean container build; `.gb 28a695bb…` and `.gg 1af2676e…` `cmp`-identical to the baseline carts                       |
| 2 — the suite         | the check counts must not move       | rules **153 580** in all three ports from one `common/test/test_rules.c`; fixtures **878** × 3; UI unchanged per port: **65 112** SNES, **624** GB, **3 221** GG |
| 4 — the mutation gate | every mutant killed, one list        | **159 mutants, 159 killed, 0 survived, 0 unapplied** in each of the three gates, each gate mutating one `common/src/game` file                                   |
| — the ban             | the copies stay gone                 | `make sync-test` in all three ports, and in the SNES container: 8 files, 552 lines, sha256 `8e284c72dc8498b4…`                                                   |

The edits that the plan did not predict, each now written in the file it bit:

- **`snes/Makefile`.** The plan said "1 wildcard". The SDK's `snes_rules` globs `$(SRC)` by string
  concatenation, so `SRC` is one directory and a list silently deletes the port's own sources from the
  build (the glob yields the bare word `src`, which matches the _directory_, and that word then lands
  in the generated `linkfile`). The shared sources are appended to `$(CFILES)` after the include, in
  the slot the engine's own glob used to fill, so the linker's order — and the cartridge's bytes —
  stand still; `$(OFILES)` is recomputed; and the link gains `$(ROMNAME).sfc: $(OFILES)`, because
  `%.sfc: $(OFILES)` was expanded at the include, before the shared files had names. Without that last
  line the build dies at `LOAD_FILE_DATA: Could not open file "../common/src/game/cards.obj"` while
  linking the port's stale `.obj` files.
- **The container mount widened** (§2.5), exactly as the constraint said: `$ROOT:/src`, `-w /src/snes`
  for the ROM, `-w /src/snes/test` for the suite.
- **The suite travels by the suite's own path.** `test_rules.c` includes `"../src/game/cards.h"`, which
  resolves against `common/test/`, so one file compiles from every port's test build; the ports add
  `-I../../common` for their UI's `"src/game/game.h"` and `-I../../common/test` for `test.h`.
- **The gates in `common/` are Python, not node.** The SNES port's `make test` runs in the container
  image — make, gcc, clang, python, no node — and the sync gate returned `Error 127`.
- **The mutation harnesses learned where a rule lives.** Each `mutate.mjs` now maps the list's
  `src/game/…` file column to the shared tree (`home()`), copies `common/` beside the port's copy of
  the tree, and digests both trees for its "the tree is as it was" guard.
- **Phase 3 is open**: the fixture oracle is still `snes/fixtures/cases.txt`, read by relative path
  from all three ports (`FIXTURES := ../../snes/fixtures/cases.txt`). It is shared by reference
  already, so moving it is cosmetic and was left alone.

## Landed: phase 0, measured on all three compilers

The plan is left below as the plan, including the prediction it got wrong. This is what the tree says.

`common/src/game/scoundrel_abi.h`: 42 asserts, included at the end of `game.h`. Each **cartridge**
build compiles its own set — the SNES 22, each handheld 27 — and the **host** suites compile none, which
is the guard §2.8 forces. The two handhelds' `OFF_*` macros are expansions of the published list, so the
fourteen numbers are typed once; the SNES's fourteen are published beside them, and its manifests are
gated against that list.

| The plan's acceptance test                                     | Measured                                                                                                                                                                                                                                                                                                                                                                                                    |
| -------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 1. All three ROM builds compile with the asserts active        | **and the hashes did not move**: `.gg 1af2676e…` and `.gb 28a695bb…` `cmp`-identical to the committed carts (build + each port's header step), `.sfc ae5cb00a…` from a clean container build. The plan said "Hashes: none", and the first attempt proved the claim needed earning: the assert form that worked on SDCC was a function body, SDCC emitted it, and the Game Gear ROM moved at byte 290 (§2.9) |
| 2. The asserts have teeth, shown by breaking one               | broken on all three. SNES: `scoundrel_abi.h:157: error: invalid array size`, build stops. Game Boy and Game Gear: `warning 215: static assertion failed: "player_size"` then `error 91: extern definition for 'sc_check_player_size' mismatches with declaration.`, build stops. Host, asked as a cartridge (`-DSC_TARGET_CART`): `error: conflicting types for 'sc_check_player_size'; have 'char[1]'`     |
| 3. The host suites stay green                                  | rules **153 580** × 3, fixtures **878** × 3, UI **624** GB / **3 221** GG / **65 112** SNES; the SNES suite green in its container, `make sync-test` reporting the shared tree as 9 files, 817 lines, sha256 `848312bf9208f9a4…` (the header is the ninth file)                                                                                                                                             |
| 4. The Game Gear probe still prints 75 / 1 / 2 and the offsets | it does, and the decoder now **compares** them with the header: `abi … 14 published offsets vs the cartridge's 14 - match`, exit 0. Breaking `SC_OFF_engaged` turns it red (`defect: engaged: header 72, cartridge 71`)                                                                                                                                                                                     |

**The finding of the phase, as the plan said to record it.** The widths do **not** agree across the
toolchains. 816-tcc sizes `game_status_t` as an `int`: **2 bytes**, where SDCC's 8-bit ports make it 1,
so the SNES's `game_state_t` is **76** bytes and every offset from `score` up is one higher than the
handhelds' — `score` +68 against +67, `engaged_count` +75 against +74. Measured out of 816-tcc's own
assembly by `snes/tools/abi_probe.sh` (§2.9), and its `long` is 2 bytes and its pointers 4 while
SDCC's are 4 and 2. Two comments in this tree, and the widths table in §2.1, claimed the 65816 made an
`enum` one byte and the state 75 "on both": all three places are corrected, with the measurement
cited. Nothing in the tree was broken by the divergence — the SNES UI reads the state through the
struct, and each cartridge compiles the engine itself — and the SNES port's own README had the right
number (76) all along, in its own layout note (`snes/README.md:214`).

Three gates read the published numbers, measured green on the current carts: `abi_probe.sh` (the
SNES widths), `gg_probe.mjs` (the cartridge's offsets against the header, exit 1 on a mismatch), and
`snes/tools/manifest_offsets.py` (every `ui_game+N` in the five luna manifests, named from the header's
SNES list, extents derived from the list itself: 37 keys, 12 distinct reads, 12 of 12 named; red for
`ui_game+76`, red for a comment that leads with a field the byte is not, and `ui_game+67` prints as
`status.high (the handhelds' score here)`). The last runs as `snes/test/Makefile manifest-test`, part of
`make test`.

**Open, in phase 0's name**: the Game Boy port has no probe decoder of its own, so its published offsets
are recorded in `gb/README.md` and not gated. The chain asserts them on sm83 at compile time, and that
cart is `cmp`-identical to the one whose probe numbers were recorded, so its report is bit-for-bit the
measured one. The gap is a decoder script, and it is the same script `gg_probe.mjs` already is.

## Phase 0, as planned — pin the ABI, change no paths

Add `common/src/game/scoundrel_abi.h` (§3.2) and `#include` it from each port's `game.h` **while the
three copies still exist**. It publishes `SC_OFF_LIST` — the offsets the two handhelds type by hand —
and asserts the `sizeof` facts in the **cartridge** builds: the handhelds under `__SDCC`
(`gb_layout.h:200`, `gg_layout.h:150` already do this, so it is a move, not an experiment), the SNES
under a `SC_TARGET` define its ROM build passes, which gives that port the layout check it does not
have today (0 `_Static_assert` in `snes/src`).

**Acceptance.**

1. All three ROM builds compile with the asserts active, so the widths agree on 65816, sm83 and z80.
2. **The asserts are shown to have teeth**: break one deliberately (`sizeof(game_state_t) == 76u`) and
   each of the three ROM builds fails to compile; then revert. A check that has never been seen failing
   is a claim, and the Game Gear port's art gate — 31 failures against the old bytes — is the standard.
3. The host suites stay green, rules **153 580** and fixtures **878** in all three ports, which proves
   the guards keep the host's 80-byte layout out of the asserts (§2.8).
4. The Game Gear probe still prints 75 / 1 / 2 and the 14 offsets, the numbers `1af2676e…` printed.

**Hashes.** None: a typedef assertion emits no code.

**If an assert fires**, that is the finding of the phase, and it belongs in 06 — a real width
mismatch between the toolchains is a fact to record, not to paper over.

## Phase 1 — one engine, three builds

`git mv` the eight engine files to `common/src/game/`; apply the edits in §3.5, including
`snes/tools/snes.sh`'s mount. Delete `gb/tools/engine_sync.mjs`, `gamegear/tools/engine_sync.mjs` and
the `sync-test` target.

**Acceptance.**

1. `sha256sum` of all three ROMs equals the baseline table. This is the phase: identical source text,
   a deterministic toolchain, no `__FILE__` in ROM code (§2.6) — so a hash that moved means a real
   change slipped in (a header edit, a basename collision, a lost `-I`).
2. `make -C {snes,gb,gamegear}/test test` — rules **153 580** and fixtures **878** per port, unchanged;
   the Game Gear UI suite **3 221**, the Game Boy's **481**, the SNES's **65 112**, unchanged.
3. `npm run check` (typecheck, lint, prettier, 187 tests) green.
4. The Game Gear's **21** emulator checks re-run and every number in `gamegear/README.md`'s table still
   describes the cart: the map at 0 of 576 cells, SAT 0 of 192, CRAM 64/64, `flush_outside` 0,
   `vblank_waits` = `frames`, the sums 4 555 + 409 = **4 964**.
5. One mutation sweep on the shared engine: **159 mutants, 159 killed**.

**Rollback.** One commit. The phase is a move plus path edits; reverting restores the copies.

**Fallback, if widening the container mount is unwanted**: ship phases 1–4 for the two handhelds and
keep the SNES copy, with a single sync test comparing `snes/src/game` against `common/src/game`. That
is a strict improvement — 5 272 lines leave the two handhelds' trees (the repo net-shrinks by 2 636,
since the SNES keeps its copy), and two of the three mutation sweeps go — and it leaves the SNES
container untouched. The mount change is one line, and this is the phase to decide it.

## Phase 2 — one suite, one runner

Move `test_rules.c`, `fixtures.c`, `test.h` to `common/test/`; the three test Makefiles compile the
shared file with the shared engine. No other file changes (the includes gain `../../common/…`).

**Acceptance.** Check counts identical: **153 580** rules, **878** fixtures, per port. The suites are
host-compiled, so no ROM is touched; the SNES suite runs in the container's `-w /src/snes/test`
working directory from phase 1, so verify it there.

## Phase 3 — the oracle's home

`snes/fixtures/cases.txt` → `common/fixtures/cases.txt`; `gen_fixtures.mjs`'s output path and three
`FIXTURES :=` lines follow.

**Acceptance.** `node snes/tools/gen_fixtures.mjs` regenerates a file **byte-identical** to the moved
one — the file's trailing checksum is the designed guard for exactly this claim. The three fixture
runners print the same **878**.

## Phase 4 — one mutation gate

`mutants.tsv` → `common/tools/`, its file column naming the shared tree; the three gates' TSV path
collapses to one, and the engine gate runs once.

**Acceptance.** 159 mutants, 159 killed, 0 survived, 0 unapplied — the number every port has been
reporting. Per-port UI mutant lists (renderer-specific) stay where they are; if a port has none, the
gate reports that, and it is stated in the docs, not implied.

**The saving, counted:** 159 mutant compiles per sweep instead of 477, and the gate a reviewer reads
names one tree.

## Phase 5 — the kernel, the only phase with real code movement

Lift the 632 lines (census 1.2) into `common/src/uicore/`, with the per-port `uichw_*` header carrying
the seven hardware operations. Move the handhelds' shared UI checks into `common/test/test_uicore.c`
against a mocked `uichw_*`; each port keeps its `test_ui.c` for its own renderer.

**This is where the seed defect dies for both carts.** The kernel's formatter is one
`sb_uint(uint32_t)`; `gb`'s `(int16_t)shown_seed` (census 1.4) cannot be written in the kernel's API,
and the shared suite pins `SEED 4294967295` for both ports. The Game Boy ROM's bytes move, and its
title and end screens start printing an unsigned seed — a visible fix, not a side effect.

**Acceptance, per cart, because the ROMs change:**

- Game Gear, 21 checks: the map is the staged map (0 of 576 cells), SAT the staged table (0 of 192),
  CRAM 64/64 with 17 colours, `flush_outside` 0 at the title, in the room, over 400 idle frames and
  through a run to death, `vblank_waits` = `frames`, timing ≈0.250 ms, flash `checkOk` — and the
  screenshots **looked at**, not only decoded. This port's history says why: a decoded
  `SCOUNDREL / A CARD CRAWL / PRESS START` was a screen no human could read.
- Game Boy: its own emulator gate, plus the new seed checks, plus a screenshot looked at.
- Suites: the handhelds' UI check counts recorded before the move and reported after, with any change
  explained line by line (moving a check to the shared suite is a stated change, not a loss).
- The mutation gate: the kernel gets mutants of its own (a formatter, the view diff, a paint row), and
  the count is stated as the gate measures it.

**Rollback.** Two commits, kernel and suite: reverting restores two self-contained ports.

## Phase 6 — the art shape master, measure before committing

The Game Gear already imports the Game Boy's shape table (census 1.5); promoting it to
`common/tools/art_shapes.py` is the same pattern, formalised. **The encoders and the art gates stay
per port** — 2bpp chunky, 4bpp planar, 4bpp planar-with-sprites, and the gate that inverts the
platform's layout and compares to the canvas. That is the planar lesson applied on purpose: the canvas
is the shared third party, the layout is the platform's, and a single shared encoder is how the
`SEED`-shaped bug reaches three cartridges at once.

The SNES's art lineage is 16×16 with its own font bank (census 1.3, 5.7–10 % similarity). Whether its
glyph shapes are the handhelds' shapes under a different scale is **unmeasured** (06); the phase is
only worth doing if the overlap is real, and the measurement is a shape-for-shape comparison, not an
impression.

## Phase 7 — the record

The docs' discipline is that a number is stated as the gate measured it. Every phase above changes
counts the docs quote (the sync test disappears; the mutation count stays 159 and the sweeps drop from
three to one; the shared suites get one home). The Game Gear port's history is the warning: the docs
claimed **19** emulator checks, the manifest measured **18**, and the fixed cart measures **21**.
Re-run, then write; and prettier wants a second pass over markdown tables.

## The standing gates, for every phase

```sh
npm run check                                   # typecheck, lint, prettier, 187 tests
make -C gb/test test                            # rules, GB UI, fixtures, the ban
make -C gamegear/test test                      # rules, GG UI, fixtures, the ban
./snes/tools/snes.sh test                       # the same five, in the port's container: rules, SNES
                                                # UI, fixtures, the ban, and manifest-test
./snes/tools/snes.sh mutation                   # 159 mutants; node, so host-side by design
node gb/tools/mutate.mjs                        # 159 mutants, the same list, per port
node gamegear/tools/mutate.mjs
./gb/tools/gb.sh rom && ./gamegear/tools/gg.sh rom     # rebuild + each port's header step
sha256sum snes/scoundrel.sfc gb/scoundrel.gb gamegear/scoundrel.gg   # vs the baseline table
```

The ABI leg, added by phase 0, runs on the host and on the silicon, and each cartridge is measured on
its own core, because a shared library merges no measurement:

```sh
./snes/tools/abi_probe.sh                        # 816-tcc's widths, out of its own .ps
python3 snes/tools/manifest_offsets.py           # every `ui_game+N` in the luna manifests, named
node gamegear/tools/gg_probe.mjs <probe-dump>    # the cartridge's offsets vs the header: 14 of 14
LUNA=luna ./snes/tools/snes.sh luna              # the SNES's five manifests, on an emulator
```

Plus the per-cart emulator gates themselves — the Game Gear's 21 checks, spelled by
`gamegear/tools/gg_rom.mjs`, the Game Boy's probe page, the SNES's five luna manifests.
