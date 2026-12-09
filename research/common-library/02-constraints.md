# 2. The constraints that decide the shape

A shared library is only worth having if it compiles, fits in flash, keeps the frame budget, and can
be verified. All six constraints below are measured in this tree; each one says something specific
about the design.

## 2.1 Three toolchains, one source

| Port      | Compiler                                                   | Widths, as documented/measured                                                                                                                                               |
| --------- | ---------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| SNES      | PVSnesLib's 65816 C, in a container (`snes/tools/snes.sh`) | `uint32_t` is `unsigned long long` (32-bit) in this toolchain — `snes/README.md:590`; its `enum` is one byte, as SDCC's 8-bit ports' is (`gb_layout.h:202`)                  |
| Game Boy  | SDCC's sm83 (romdev's WASM build)                          | `int` 16-bit, `long` 32-bit; the port pins `sizeof(game_state_t) == 75` and `sizeof(game_status_t) == 1` with `_Static_assert` under `#ifdef __SDCC` (`gb_layout.h:200-202`) |
| Game Gear | SDCC's z80 (romdev's WASM build)                           | `int` 16-bit, `long` 32-bit, `sizeof(void *)` **2** printed by the cart's own probe; the same two `_Static_assert`s at `gg_layout.h:150-152`                                 |

The engine's API returns `int` in ten places (census 1.5). It returns only 0/1, so nothing truncates
today. **The design consequence is to pin the widths in the source, where a compiler enforces them** —
the same class of defect already shipped twice (the seed, census 1.4: a `uint32_t` seed narrowed to
`uint16_t` in three hops and printed through a signed formatter). A shared copy is the right moment
for an `scoundrel_abi.h` that asserts the layout facts the ports' probe pages and docs already publish,
and fails any toolchain whose widths differ from the asserted ones — inside the limit §2.8 states,
which is a hard one.

The SDCC ports are **C89** in practice: 0 occurrences of `for (int` in `gb/src` and `gamegear/src`,
declarations at the top of each block. A shared file must be C89-clean to compile on all three, which
the engine already is.

## 2.2 A shared module must not own state

Measured on Game Gear hardware, and the reason `gamegear/README.md` has a section called _"Closed: the
pages are addresses the code spells"_: on this link, a plain cross-translation-unit **data global** is
not resolved — the defining module plays its own object and the referencing modules play one at
`$0000`, the program's bytes. The calltest page proves what does work: arguments cross (the page reads
`34 12` = `0x1234`, `de 00 00 00` = `0x000000de`, `db 01` = the state's page in the core's 64 KiB view
of WRAM).

That is a hard rule for the library's shape: **a shared module takes the caller's memory, it never
keeps its own.** The engine already obeys it perfectly (0 file-scope globals, every function over a
caller's `game_state_t *`). The UI kernel obeys it too, by necessity — `screen_init` is given the tile
data, the state is a spelled address (`$DB00` on Game Gear), and the staging pages are
`MAP_RAM $D300`, `SAT_RAM $D000`, `PROBE_RAM $D100`. A shared kernel inherits the rule, so its API
must be page-taking and pointer-passing by construction, not by convention.

## 2.3 The hardware seam is small, measured, and must stay in the port

The handhelds' hardware ABI is `gb/src/ui/gb/gb_shim.h` (10 declared operations) and
`gamegear/src/ui/gg/gg_shim.h` (17). **Three names overlap: `display_init`, `display_on`, `sfx_play`.**
The SNES port's surface is the PVSnesLib SDK — its mock declares **45 functions, 0 of them shared by
name** with either shim.

So the seam is not "a hardware abstraction layer for three consoles". It is:

- **a two-port seam**, whose shape is measured by census 1.2: the seven functions below 70 % similarity
  (`screen_flush`, `screen_init`, `ui_probe_report`, `ui_run`, `put`, `draw_cursor`, `draw_help`) are
  the port's own;
- **no SNES seam at all** — its UI is a different rendering model (a 16 KB font bank in BG1, sprites,
  DMA), and the code similarity to the handhelds is 4 %.

The seam should be **a per-port header of operations that the shared kernel includes**, compiled
directly into each cart. A function-pointer table is the wrong instrument on these CPUs: an indirect
call costs a `push`/`call far` and a segment dance on z80/sm83, in a frame path that is measured at
**0.250 ms** per frame with a VDP budget of two name-table rows per blanking.

## 2.4 Include mechanics: both build systems flatten directories

- romdev's manifest registers every header **twice**, as `"<dir>/<name>"` and bare `"<name>"`, and
  `gamegear/tools/gg_rom.mjs:52` says why: _"the build flattens the translation units, so
  `src/game/cards.h` and the engine's own `cards.h` are separate lookups."_
- `snes/Makefile:35-42` says the same about PVSnesLib's makefiles, in a comment about why a header
  list has to be flattened down: `src/game/game.h` and `src/ui/snes/ui.h` are not the same shape.

Consequence: a `common/` directory is fine — the engine's includes are bare (`#include "cards.h"`) —
**provided no basename collision is introduced**. `cards.h`, `deck.h`, `game.h`, `rng.h` collide with
nothing in the tree today. A shared `game.h` and a per-port `game.h` must never coexist, which is
another argument for moving the copies rather than symlinking them.

## 2.5 The SNES container could not see the repo root — widened, and what that took

`snes/tools/snes.sh` used to read:

```sh
podman) MOUNT_VOL="$SNES:/src:Z" ;;
docker) MOUNT_VOL="$SNES:/src" ;;
```

The container mounted **`snes/`** at `/src` and ran `make -w /src` for the ROM and `-w /src/test` for
the host suite. **A `common/` directory at the repo root was not visible inside the SNES build.** The
change is the one predicted — mount `$ROOT` at `/src`, work in `/src/snes` for the ROM and
`/src/snes/test` for the suite, keep the `:Z` label podman needs for SELinux — and it is in the script.

What the one line did not cover, and the build found:

- **`SRC` is one directory.** `snes_rules` globs `$(SRC)/*.c` as a string, so a list yields the bare
  word `src` — the directory matches, the port's own `src/ui/snes/*.c` vanish from `$(CFILES)`, and the
  word reaches the generated `linkfile`. Sources join the build by appending to `$(CFILES)` after the
  include.
- **`%.sfc: $(OFILES)` is expanded at the include**, so a shared source added afterwards is in the
  `linkfile` but not in the link's prerequisites. `$(ROMNAME).sfc: $(OFILES)` says it again.
- **The image has no node.** make, gcc, clang, python: a gate the SNES suite runs has to be Python, or
  it is `Error 127`.

The two handheld builds need nothing of the kind: their manifests pass absolute source and header paths
to romdev's WASM toolchain (`gg_rom.mjs:37-59` lists them under `src/game`, `assets`, `src/ui/gg`), and
this session built a second cartridge from a subdirectory with absolute paths, so pointing those
entries at `common/src/game` is an edit, not an experiment. **Not measured end-to-end for a
repo-root-relative shared dir; listed in 06.**

## 2.6 Byte-invariance: why "nothing changed" is checkable

- Two builds from one manifest produce **identical linked bytes** — `e160f911…` twice, one of the Game
  Gear manifest's 21 checks. The header step reproduces the tree cartridge `1af2676e…` **byte for byte**.
- No ROM source embeds a path: the tree's six `__FILE__` uses are all in the host harness
  (`*/test/test.h:33,36`); there is no `__DATE__` or `__TIME__`.

Therefore moving a source file cannot change a cartridge. That turns every phase that claims
"no behaviour change" into a **hash comparison** — the strongest acceptance test available, and the one
this project's discipline wants (docs quote hashes, gates measure them).

Phases where the code genuinely moves (the UI kernel) change the bytes, and there the acceptance test
is the per-cart emulator gate: the Game Gear's **21 checks** (map 0 of 576 cells, SAT 0 of 192, CRAM
64/64, `flush_outside` 0, a scripted run to death, the decoded screenshots **looked at**), the Game Boy's
own, the SNES's five luna manifests.

## 2.7 Two smaller ones, stated so they are not surprises

- **Prettier formats `.mjs` and `.md`, not `.py`** (measured: `No parser could be inferred for
…/make_art.py`). A shared `.mjs` tool joins `npm run check`'s format pass; shared Python needs no
  config.
- **One shared tree, three builds, one synchroniser.** This workspace is a syncthing share and a shared
  header has silently reverted before. A `common/` directory concentrates that exposure: a reverted
  file there breaks three carts, not one. Cheap mitigation: the ROM hashes in the docs, and the
  `sync-test` habit of re-grepping after a write.

## 2.8 The compiler folds `sizeof`, not `offsetof` — and the host's layout is not the cartridge's

The Game Boy port already discovered the limits of compile-time ABI assertion, in
`gb/src/ui/gb/gb_layout.h:188-215`, and the shared library has to inherit them:

> Only the cartridge's compiler is asserted: a host `int` is 32 bits, so its `enum` is 4 bytes and the
> state is 80 — the layout the emulator checks do not read.

> Offsets, not asserts: SDCC cannot do this one at compile time. Its `<stddef.h>` `offsetof` does not
> parse in a constant expression (`"'health' not a structure/union member"`), and an address-of
> expression is "not a constant expression" in a `_Static_assert`, so only the two `sizeof` facts below
> survive on this target … The offsets are proved by the cartridge reporting them — the probe at
> `PROBE_RAM`, below — and the emulator checks comparing what it reports with the numbers above.

> the first draft here claimed a 76-byte state and a 2-byte `enum`, and a check reading the wrong byte
> would never have said so, because a wrong byte usually reads a number that looks right.

Three consequences, all of them design rules:

1. **One shared source, two layouts.** The host suites compile the same `.c` files with a host
   compiler, where the state is **80** bytes, and the cartridge compiles them at **75**. That is why
   both handheld ports guard their asserts with `#ifdef __SDCC` (`gb_layout.h:200`,
   `gg_layout.h:150`). A shared `scoundrel_abi.h` inherits that: its asserts are `__SDCC`-guarded, and
   nothing in it may assume the host's layout.
2. **The offsets are measured on the cartridge, not asserted in the compiler** — the ports fill the
   probe by taking each field's address off a null pointer at boot, and the emulator gate compares that
   report with the published `OFF_*` list. A shared header publishes the list once; it cannot check it
   at compile time on the SDCC targets. (The page-layout asserts do work: `gg_layout.h:338`
   `_Static_assert(SAT_RAM + SAT_RAM_BYTES <= PROBE_RAM, …)`.)
3. **The SNES port has no static asserts at all** (measured: 0 `_Static_assert` in `snes/src`): its
   gate reads its symbols through luna. So a shared ABI header gains the SNES port a check it does not
   have, and the handhelds a home for the checks they already wrote.
