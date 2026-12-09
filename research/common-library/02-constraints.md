# 2. The constraints that decide the shape

A shared library is only worth having if it compiles, fits in flash, keeps the frame budget, and can
be verified. All six constraints below are measured in this tree; each one says something specific
about the design.

## 2.1 Three toolchains, one source

| Port      | Compiler                                                   | Widths, **measured off the compiler** (§2.9), and where they are asserted now                                                                                                                                               |
| --------- | ---------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| SNES      | PVSnesLib's 65816 C, in a container (`snes/tools/snes.sh`) | `int` 2, `long` **2**, `long long` 4, `uint32_t` is `unsigned long long` (`snes/README.md:590`), pointers **4** (far), `game_status_t` **2**, `game_state_t` **76** — so this port's state is **not** the handhelds' layout |
| Game Boy  | SDCC's sm83 (romdev's WASM build)                          | `int` 2, `long` 4, pointers 2, `game_status_t` **1**, `game_state_t` **75**                                                                                                                                                 |
| Game Gear | SDCC's z80 (romdev's WASM build)                           | `int` 2, `long` 4, pointers **2**, `game_status_t` **1**, `game_state_t` **75** — the probe page prints all three, which is how the first draft's 76-byte claim here died                                                   |

Two of those rows disagree, by one byte and by the whole width of the `enum`, and §2.9 is the
measurement. The handhelds' layout is 75 bytes; the SNES's is 76; the host's is 80.

The engine's API returns `int` in ten places (census 1.5). It returns only 0/1, so nothing truncates
today. **The design consequence is to pin the widths in the source, where a compiler enforces them** —
the same class of defect already shipped twice (the seed, census 1.4: a `uint32_t` seed narrowed to
`uint16_t` in three hops and printed through a signed formatter). That is what `scoundrel_abi.h` does
now, one header for all three cartridges; §2.9 is the measurement that made it necessary, and the
spelling each compiler is forced to fail on. The limit §2.8 states is hard, and §2.9 found a way to
assert the offsets on all three anyway.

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
2. **The offsets are measured on the cartridge, not asserted with `offsetof`** — the ports fill the
   probe by taking each field's address off a null pointer at boot, and the emulator gate compares that
   report with the published list. (The page-layout asserts do work: `gg_layout.h:338`
   `_Static_assert(SAT_RAM + SAT_RAM_BYTES <= PROBE_RAM, …)`.)
3. **The SNES port has no static asserts at all** (measured: 0 `_Static_assert` in `snes/src`): its
   gate reads its symbols through luna. So a shared ABI header gains the SNES port a check it does not
   have, and the handhelds a home for the checks they already wrote.

§2.9, written a day later with the header in the tree, narrows two of those three. Consequence 1 is
true and is how the header is guarded. Consequence 2 is true of `offsetof` and **not** of the offsets:
a chain of `sizeof`s asserts that the published list adds up to the state's size, on all three
compilers, and that is what landed. Consequence 3 is true, and the SNES build now compiles 22 asserts — 7 widths every cartridge
shares and 15 of its own layout — on widths that turned out to be **different** from the
handhelds', which is the finding worth the space. Each handheld build compiles 27.

## 2.9 The widths, measured off all three compilers — and the assert spelling that fails each

Two comments in this tree, one in each handheld's layout header, said the 65816 sizes an `enum` as one
byte too, so the state is 75 bytes on all three cartridges. **Measured false.** `snes/tools/abi_probe.sh`
compiles a const array of `sizeof`s with the port's own flags and reads the answer out of 816-tcc's
assembly — `abi_probe: .db $4c,$2,$10,$2,$1,$4,$2,$2,$4,$4,$d,$4,$2c,$3` in `.rodata` — because 816-tcc's
front end is terse and its assert equivalent says only "invalid array size":

| `sizeof`        | 816-tcc (SNES)             | SDCC sm83 (Game Boy) | SDCC z80 (Game Gear) | host `cc` |
| --------------- | -------------------------- | -------------------- | -------------------- | --------- |
| `game_status_t` | **2**                      | 1                    | 1                    | 4         |
| `game_state_t`  | **76**                     | 75                   | 75                   | 80        |
| `player_t`      | 16                         | 16                   | 16                   | 16        |
| `int`           | 2                          | 2                    | 2                    | 4         |
| `long`          | **2**                      | 4                    | 4                    | 8         |
| `long long`     | 4                          | —                    | —                    | —         |
| `void *`        | **4** (far)                | 2                    | 2                    | 8         |
| `uint32_t`      | 4, as `unsigned long long` | 4                    | 4                    | 4         |

The SNES column is the probe's output; the two SDCC columns are asserted on those compilers and
printed by the cartridges' probe pages (75 / 1 / 2, in the GG README); the host column is why the
asserts are guarded at all. The `enum`'s one byte is the whole divergence, and it moves every field
from `score` up: `score` +67 on the handhelds, **+68** on the SNES, `engaged_count` +74 and **+75**.

That is not a hazard in the abstract. The SNES port's five luna manifests read the state **by offset**
— `"ui_game+65" = 40  # deck_length` — 37 asserted keys of 12 distinct offsets, typed in TOML where no
C compiler will ever see them; the handhelds' layout headers typed fourteen numbers by hand. Six of the
twelve are the same number on both cartridges and five are not.

### Which spelling fails which compiler

Every construct below was compiled in one file on SDCC 4.5 z80 with its condition **false**; the other
two columns are the same experiment on 816-tcc and on the host's gcc. A layout check that compiles into
a warning is a layout check that ships, and three of these compile into nothing at all.

| construct                                           | SDCC 4.5 (sm83, z80)                          | 816-tcc                     | host gcc                           |
| --------------------------------------------------- | --------------------------------------------- | --------------------------- | ---------------------------------- |
| `typedef char n[(cond) ? 1 : -1]`                   | **silent**                                    | `error: invalid array size` | `error: size of array is negative` |
| `_Static_assert(cond, "msg")`                       | warning 215, quotes msg                       | not in this front end       | error                              |
| file-scope `static char n[-1]`, `extern char n[-1]` | **silent**                                    | —                           | —                                  |
| `enum { n = 1 / 0 }`                                | warning 122                                   | —                           | —                                  |
| negative-width bitfield                             | **silent**                                    | —                           | —                                  |
| `switch (0) { case 0: case (cond): ; }`             | `error 56: Duplicate label 'case'`            | —                           | —                                  |
| `extern char n[2]; extern char n[3];`               | **`error 91: … mismatches with declaration`** | —                           | `error: conflicting types for 'n'` |
| `typedef int n; typedef long n;`                    | `error 51: … duplicate`                       | —                           | —                                  |

The portable, obvious static assert — the typedef array — is **silent on SDCC**, the compiler that
builds two of the three cartridges. The duplicate-case trick is a real SDCC error, and it is a function
body: SDCC emits an unused `static` function, and the Game Gear ROM **moved at byte 290**. A layout
check that shifts the bytes it is guarding is not a check. So what landed declares, at file scope, and
never defines:

```c
extern char sc_check_player_size[(cond) ? 1 : 2];
extern char sc_check_player_size[1];
```

Identical declarations while the condition holds; two array sizes for one name when it fails, which is
a constraint violation on every C compiler, and it says which one: `error 91: extern definition for
'sc_check_player_size' mismatches with declaration.` SDCC also gets the `_Static_assert`, whose message
quotes the assert's name and is the clearest line in the log. Measured teeth, one condition flipped
false, in all three builds: the SNES says `scoundrel_abi.h:157: error: invalid array size` and stops;
both handhelds say `warning 215: static assertion failed: "player_size"` and then `error 91` and stop;
the host, asked as a cartridge with `-DSC_TARGET_CART`, says `error: conflicting types for
'sc_check_player_size'; have 'char[1]'`.

### The offsets are asserted after all

§2.8 is right that SDCC will not fold `offsetof`, and that an address-of is not a constant expression
in an assert. It is not the only question about a field's position. "Do these numbers add up" needs
only sizes, and sizes fold. So the header **chains** the fourteen published offsets — each is the one
before it plus a `sizeof` or an array length from `game.h` — and closes the chain at the state's size.
`sizeof(game_state_t) == 75` **and** the chain together prove the fields pack without padding and that
the list is the layout, on sm83, on z80, and on 816-tcc against its own list, where the `status → score`
step _is_ `sizeof(game_status_t)`, which is exactly why it lands on 68. What no compiler-time assert
can reach is the **absolute** position, and that stays the probe pages' job, on the silicon.

Three gates read the published numbers:

| Gate                                 | What it compares, and what is measured                                                                                                                                                                                                                                                                                                                                                     |
| ------------------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `snes/tools/abi_probe.sh`            | the SNES column of the table above, out of 816-tcc's `.ps`. The measurement behind this section; the tool prints the decoded table, not a hex line                                                                                                                                                                                                                                         |
| `gamegear/tools/gg_probe.mjs`        | the cartridge's published `off[14]`, `state_size`, `status_size` and `sizeof(void *)` against the header's numbers, and exits 1 on a mismatch. Clean: 14 of 14, and 75 / 1 / 2. Breaking `SC_OFF_engaged` in the header turns it red: `defect: engaged: header 72, cartridge 71`                                                                                                           |
| `snes/tools/manifest_offsets.py`     | every `ui_game+N` in the five manifests, named from the header's SNES list with extents derived from the list itself, so `engaged[2]` and `score.high` are names and not mysteries: 37 keys of 12 reads, all named. `ui_game+76` fails as outside the state, a comment that leads with a field the byte is not fails, and `ui_game+67` prints as `status.high (the handhelds' score here)` |
| `snes/test/Makefile` `manifest-test` | runs that gate inside the port's own container, as part of `make test` — the image has python3 and no node (§2.5)                                                                                                                                                                                                                                                                          |

**Why the asserts are cartridge-only**: the host suites compile the same sources, a host `int` is 32
bits, so the host's `enum` is 4 and its state 80. An assert on that layout would fire in every suite and
teach the wrong lesson (§2.8). The guard is the cartridge's own compiler: `__SDCC` on the handhelds, and
`SC_TARGET_CART`, which `snes/Makefile` passes, on the SNES. Measured, not inferred: compiling
`common/src/game/game.c` on the host with `-DSC_TARGET_CART` fires the SNES block — `error: conflicting
types for 'sc_check_snes_status_size'` — which is also the cheapest way to see those asserts from a
shell.
