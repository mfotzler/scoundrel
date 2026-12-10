# Building a multiplatform game that ships as browser wasm carts

**Question.** Starting a new game from scratch, what is the shortest path to the shape this repo
ended up with — one rules engine, three real cartridges, and a web page that plays those
cartridges inside an emulator compiled to wasm?

**Answer.** Six phases, and the order is the content: buy the emulator core's facts before you
design anything, keep the rules in one pure-C copy, treat the pad as a measurement and not a
constant, and put a gate behind every claim. This file is the document the last six weeks of
Scoundrel work would have saved; the traps in it are the ones that cost a day each.

> **Every number here is Scoundrel's, measured 2026-12-10 on `romdevtools` 0.156.3 against the
> carts pinned in `web/emulators/manifest.json`, by the command named beside it.** A core update
> moves the size, the pad bits, the audio state and the first frame. Re-measure on your own cart,
> and **never copy a number forward as a baseline** — this repo has been burned by exactly that,
> and `snes/tools/mutants.tsv` carries the headstone.

## The shape, in one paragraph

You do not write the game twice. You write the **rules once, in pure C**, compile them with 65816,
sm83 and z80, and write a **thin UI per console** (tiles, sprites, pad, text). To put that on the
web you do **not** port the game to TypeScript: you build the **cartridge**, hand the ROM of record
to a **static recompiler** that turns an emulator core into one self-contained `.wasm`, and write a
**page host** (a few hundred lines) that instantiates it, draws its framebuffer, clocks it, and
pushes bits into its input word. The page then plays the same bytes the cartridge plays, and the
gate that proves it is a differential: the page's own host rendering the reference core's pinned
frame.

Four artifacts, and each has exactly one claim file and one gate:

| artifact                       | where it lives              | the claim, and the gate that proves it                              |
| ------------------------------ | --------------------------- | ------------------------------------------------------------------- |
| the shared rules engine        | `common/src/game`           | `common/src/game/scoundrel_abi.h`, proved by three ABI probes       |
| the ROM of record, per console | `<port>/scoundrel.<ext>`    | `<port>/tools/<port>_rom.mjs` — hash, length, header; no ROM in git |
| the wasm cart                  | `web/emulators/<port>.wasm` | `web/emulators/manifest.json`, checked by `npm run emulators:check` |
| the page's host, and its pad   | `src/ui/emulator/`          | the pixel gate in that check, plus `npm run emulators:pads`         |

## Phase 0 — buy the core's facts before you write any UI

Every expensive surprise in this project is a property of the **emulator core**, not of the game,
and none of it is visible from the game's source. Measure it on day one, from one ROM, and design
the page around facts. All of it comes out of the cart's own bytes: `node
scripts/emulator-carts.mjs` (the manifest's fields) and `node scripts/wasm_sections.mjs` (the file
walked section by section). Measured 2026-12-10:

| fact                                                  | Game Boy                        | Game Gear                                                        | SNES                                             |
| ----------------------------------------------------- | ------------------------------- | ---------------------------------------------------------------- | ------------------------------------------------ |
| cart bytes                                            | 1 866 015                       | 4 614 274                                                        | 42 698 264                                       |
| `gzip -9 -c`                                          | 254 486                         | 574 150                                                          | 1 158 901                                        |
| wasm code section, share of the file                  | 82.559 %                        | 91.616 %                                                         | 94.349 %                                         |
| — of it, the translated core, named `shardN`          | 32 fns, 79.648 %                | 80 fns, 88.457 %                                                 | 256 fns, 94.148 %                                |
| the cartridge image, share of the file                | 32 768 B, 1.756 %               | 32 768 B, 0.710 %                                                | 262 144 B, 0.614 %                               |
| wasm memory reserved (no bytes in the file)           | 20 pages, 1.31 MB               | 31 pages, 2.03 MB                                                | 125 pages, 8.19 MB                               |
| first frame with a picture                            | 1                               | 20                                                               | 9                                                |
| screen                                                | 160 × 144                       | 256 × 192                                                        | 256 × 224                                        |
| audio sample rate                                     | 32 768                          | 44 100                                                           | 32 040                                           |
| `peakSample` over the measured frames                 | 0                               | 0                                                                | 0                                                |
| ms per frame, in the page's own host, on this machine | 1.119                           | 1.766                                                            | 8.593                                            |
| ABI v4 exports (`imports: 0`, `memoryExport: 1`)      | 24                              | 33                                                               | 30                                               |
| core, and the licence the file states for it          | gambatte `GPL-2.0-only AND MIT` | Genesis Plus GX `LicenseRef-GenesisPlusGX AND LGPL-2.1-or-later` | snes9x `LicenseRef-snes9x AND LGPL-2.1-or-later` |

Six of those lines are decisions, not trivia:

1. **The wasm is an emulator, not your game.** The Game Boy's cartridge image is 1.756 % of its
   cart and the SNES's is 0.614 %; the rest is translated core. A 256 KB game served as 42.7 MB is
   a core, and the lever is the core, not your art.
2. **Size it gzip'd, not raw.** The biggest file is the most compressible — 36.8 × for the SNES
   against 7.3 × for the Game Boy — because the core arrives as repeated shapes (209 SNES function
   bodies of exactly 160 657 B, measured). 1.16 MB is the number that matters, and 42.7 MB is the
   number that matters for instantiation.
3. **The licence is inside the file, and it decides the business model before line one.** The
   cart's `romdev.recompile` section states the SPDX expression and the core's own terms: snes9x
   and Genesis Plus GX are **non-commercial** ("the cart may not be sold or used commercially", in
   the file's words), gambatte is `GPL-2.0-only AND MIT` with a source-offering term. A page that
   charges has to drop the non-commercial cores. Read this in phase 0, not at launch. (Recorded
   from the section's own text; `LICENSES/` was not read.)
4. **The input bit table is a property of the core, it differs per core, and guessing it produces
   a game that plays wrong on one console in three.** Phase 5.
5. **`firstOutputFrame` is the core's boot, not your title.** The Game Gear's core shows a logo for
   20 frames, so a "press START at frame 7" rule is per core, measured per core.
6. **`peakSample: 0` means you have no sound to promise**, on all three carts, on games that do
   have sound on hardware. `hasAudio` in a manifest is a measurement, never an aspiration.

Then the shippability sentence writes itself: for Scoundrel, one 1.16 MB transfer and a 42.7 MB
instantiation on a phone, at 8.6 ms of measured CPU per frame on this machine, on a 16.7 ms budget.

## Phase 1 — the shared rules engine

`common/src/game` is one copy of the rules compiled by three compilers. What makes that survivable
is measured, in `research/common-library/02-constraints.md`:

- **pure C**: no hardware includes, no allocation, integers only, no floating point, and no
  function bodies in the layout header (that is why `common/src/game/` has no bodies).
- the layout is **published and proved by a `sizeof` chain, never asserted with `offsetof`**: SDCC
  4.2.0 gives a 16-bit-valued enum one byte on sm83 and two on z80, so a literal offset is a claim
  and not a fact. A consumer that needs a literal says **which platform's list** it is from; a
  consumer that computes at runtime says the list is a comment.
- assertions are **declarations at file scope**, never statements in a function body: a
  `switch (0) { case 0: case (cond): }` form, compiled by SDCC 4.2.0, moved the Game Gear cartridge
  at byte 290. Asserts exist only in a cartridge build (`__SDCC`, plus a target macro for SNES), so
  the host build of the engine carries no layout claims at all — and that needs named guards, one
  per consumer.
- every consumer of the layout is a **probe**, and a layout change changes every probe in the same
  commit: `snes/tools/abi_probe.sh`, `node gamegear/tools/gg_probe.mjs`,
  `make -C snes/test manifest-test`, `snes/tools/manifest_offsets.py`, `gb/tools/gb_rom.mjs`,
  `gb/tools/seed_probe.c`, `gamegear/tools/gg_cram.mjs`. The three gates are not equivalent —
  measured 2026-12-10, 42 asserts in the header, 22 compiled by the SNES build, 27 by each
  handheld, 0 by the host.
- the rules are driven from **one shared fixture file** every implementation reads, TypeScript
  included (`snes/fixtures/cases.txt`). One rule, four implementations, one truth.

Keep the engine's **presentation reads** as narrow as the cartridge UI needs (card at cursor, room
name, health, weapon name). The browser's DOM draws text and the cartridge draws tiles, and both
read the same functions, so a rule change lands in all four at once.

## Phase 2 — the ROM of record

No cartridge is in git, so `git diff` on a `.gb` proves nothing: the file is a build output. The
claim is a **hash in a record file you run** — `gb/tools/gb_rom.mjs` and `gamegear/tools/gg_rom.mjs`
print the build manifest (sources, start address, the post-build header step, the checks) plus the
record: length, header checksum, sha256, date, command. Rules that came from being burned:

- run the **header step** before the bytes are comparable (`node gb/tools/patch_title.mjs`,
  `node gamegear/tools/gg_header.mjs <rom>`);
- **check the length in code**, not prose: the Game Gear cart was a 48 KB ROM carrying a 512-byte
  claim in its manifest for most of its life;
- a hash for a change must be the hash of a build **of that tree** — rebuild the baseline in a
  `git worktree` when the claim is "X moved by this commit".

A port whose C compiler is not in the bundled toolchain list builds in a container the repo ships
(`snes/tools/Containerfile`, driven by `snes/tools/snes.sh`): a container built from a file in the
repo is not a host install. Nothing may install a toolchain on the host — the wasm toolchains are
bundled and `build({output: 'rom'})` runs them, and `platform({op: 'toolchains'})` is the list of
what is.

## Phase 3 — the cart, and reading what it says about itself

The build is one tool call, and its parameters are the trap (`scripts/build-emulators.mjs` is the
working version):

```text
disasm({target: 'recompile', emit: 'wasmcart', platform: 'gb' | 'gg' | 'snes',
        romPath: <the ROM of record>, outputPath: <a .wasc to unpack>})
```

- the recompile takes the **port's** platform id (`gg`), while the verification tools take the
  **core family** (`genesis`). Sending `genesis` to the recompile is a
  `read out of bounds: offset=0 len=65536 size=8192` that never names the platform it meant.
- it returns a **`.wasc`** — a ZIP of the wasm. `build-emulators.mjs` unpacks it and serves the
  wasm; the Game Boy's and Game Gear's containers measured 271 351 B and 593 583 B, so the ZIP's
  own header fields (sizes as u32 at +18 and +22) are worth reading as a sanity check.
- romdev exposes the recompile only through its tool surface, so the build script starts the
  bundled MCP server and speaks MCP over HTTP (`scripts/mcp-over-http.mjs`): no CLI, nothing
  installed, bound to localhost with a session token.
- **the bytes are deterministic** — measured on the Game Boy cart, the same hash from two builds.
  So a hash is a real pin, and CI has to reproduce it.

Then read what the cart says about itself. `node scripts/wasm_sections.mjs` walks the file and
prints it, self-checking (every walk says whether it landed on its section's end):

- `romdev.recompile` is a JSON note: `referenceCore`, `mapping`, `romSha1`, the memory **regions as
  linear addresses** (that is the map your host uses), the probe fields (`trapped`, `pc`, `nvram`,
  `ninterp`, …), the framebuffer offset, the audio sample rate, `conventions.settleFrames`, the
  upstream repo **and commit** for every unit inside, the SPDX expression and the licence in the
  core's own words. Measured: 3 906 B / 5 184 B / 10 863 B, naming 16 / 27 / 42 linear ranges (12 /
  9 / 6 after merging).
- the `memory` **section** is the real reservation: 20 / 31 / **125** pages = 1 310 720 / 2 031 616
  / 8 192 000 B, no max, three bytes in the file. `wc_info.memory` reports **0 pages** — it is not
  where the wasm memory lives. A reservation costs no download, and it is a different fact from the
  file size: keep them apart.
- the data segments say where the cartridge image sits: the SNES's 262 144 B `.sfc` at linear
  `0x100000`, the Game Boy's 32 768 B at `0x40000`, the Game Gear's 32 768 B inside a 327 680 B
  segment at `0x110000`. A segment the descriptor names nothing for is **normal** — the note maps
  the console's RAM regions and probe fields, not the ROM image — including the SNES's 2 097 152 B
  segment at `0x240000`, which sits inside the largest window the note leaves unnamed
  (`0x9b7f1..0x600000`). Nobody has measured what that segment is.

## Phase 4 — the page's host

`src/ui/emulator/host.ts` is the file to copy. The measured requirements:

- `WebAssembly.compile(bytes)`, then a new `Instance` with an **empty import object** — the cart
  needs no host functions — and refuse a cart that reports imports. Take the memory off the
  **instance**, not off `wc_info.memory`.
- do the **ABI handshake** and fail loudly: check `version === 4`, check the required export names,
  and check that `flags`, `gpuApi`, `pointerPtr`, `keysPtr`, `wheelPtr` are all 0 — a cart asking
  for a channel this host does not implement is a hard error, not a silent half-port.
- the framebuffer is **`bgra8888` little-endian, one `u32` per pixel**, at `wc_info`'s `fbPtr`. An
  `ImageData` is RGBA bytes, so it is a two-byte swap per pixel per frame. Get width and height
  from **`wc_info`, not `wc_render`**: `wc_render` reports the native buffer, and a game that
  letterboxes draws less. `pixels()` has **length 0** — a wasm ABI limitation — so the linear memory
  is the only channel.
- clock it yourself: `requestAnimationFrame` plus an **accumulator** — run `step()` as many times as
  the wall clock says, call `wc_render()` once. A 50 fps console on a 60 Hz panel needs the
  accumulator, not one step per frame. The audio clock is `sampleRate / 60` frames per video frame,
  and `peakSample: 0` means there is nothing to schedule.
- instantiate **lazily**, when the player picks the port, and **show the player the timings**: the
  host records `fetchMs`, `instantiateMs`, `firstFrameMs`, `msPerFrame`. A 42.7 MB core on a phone
  is a fact to display, not one to hide in a docs page.
- **never put a probe inside a timing loop**, and do not mix `cpu({op: 'read'})` into a measurement
  loop: measured 2026-12-09, it froze the Game Boy core.
- gate the pixels: draw the reference core's pinned frame **in the page's own host** and compare
  bytes (`npm run emulators:check`). One gate, three carts, and it also catches a pad that does
  nothing, because that shows up as a frame that never changes.

## Phase 5 — the pad: measure the bits, and let the game testify

This phase produced the worst bug of the whole project, so it gets its own phase.

A wasm cart's input word is the **libretro bit field**, and each core re-maps that 32-bit mask into
its own device's order. Nothing in any header predicts the result: `wasmcart.h` names bit 0
`WC_BTN_A`, `gb/src/ui/gb/gb_shim.h` names A `0x01`, `gamegear/src/ui/gg/gg_shim.h` names B1
`0x10`, and pvsneslib's `KEY_A` is `0x0080` in a 16-bit word. What Scoundrel's carts answer
(measured 2026-12-10, one bit held for three frames at frame 90 against a no-button control, read
at frame 120):

| bit                | Game Boy                                          | Game Gear                                                    | SNES                                                                         |
| ------------------ | ------------------------------------------------- | ------------------------------------------------------------ | ---------------------------------------------------------------------------- |
| `1 << 0`           | **B, the avoid**: 829 pixels, health pays nothing | **B1, the engage**: 5 bytes go 20 → 17                       | **B, the avoid**: prints `YOU SLIPPED PAST THE ROOM`                         |
| `1 << 1`           | **A, the engage**: 5 bytes go 20 → 17             | **B2, the avoid**: 1 061 pixels, no health                   | **A, the engage**: `THE 3S HITS YOU FOR 3`, health 20 → 17, room 4 cards → 3 |
| `1 << 2`           | nothing                                           | nothing                                                      | **dead**: no text, no health, 0 pixels (the header's X)                      |
| `1 << 3`           | nothing                                           | nothing                                                      | **X, the weapon attack**: `THAT WEAPON IS TOO WORN OUT`                      |
| `1 << 4` `1 << 5`  | L and R, nothing on any cart                      | L and R, nothing                                             | L and R, nothing                                                             |
| `1 << 6`           | START, title only (0 bytes mid-room)              | START, title only                                            | START, **and mid-room it deals a new game**                                  |
| `1 << 7`           | SELECT: 230 pixels on the weapon row              | no such button                                               | nothing (the console has SELECT, the cartridge answers no action)            |
| `1 << 8` `1 << 10` | the cursor pair going left                        | `1 << 8` is the **weapon switch** (UP), `1 << 10` the cursor | `ui_cursor` 0 → 3 (one card left)                                            |
| `1 << 9` `1 << 11` | the cursor pair going right                       | neither moves the cursor                                     | `ui_cursor` 0 → 1                                                            |

Three findings only a measurement could produce: the two handhelds' face buttons are **opposite ways
round** (Game Boy engages on `1 << 1`, Game Gear on `1 << 0`); the SNES's face order is the **Game
Boy's**, not the Game Gear's, and its X is on the bit the header calls Y; and **16 of the 36 bit
runs (12 bits × 3 carts) move no byte of the frame at all** — "no pixels moved" is not "the core
ignores the bit", because on the SNES the answer is in text and the D-pad's motion is at the cursor,
not in a whole-frame hash.

The method, in the order that worked:

1. **Boot to a state you can interpret, and read the strongest signal available.** On the SNES that
   is **the game's own words**: the served cart keeps the 65816's WRAM at the address its linker
   gave it, so `ui_message` is linear `0x2054` and health is an integer at `ui_game` + 0. A pixel
   scan is **weaker evidence**, and it produced the wrong answer here.
2. **One bit per run, and a control run immediately after each**, on the same boot: the input word
   persists, so a run without a control proves nothing.
3. **Name each bit by what the game says.** The SNES's help row prints `X FIGHT WITH WEAPON: %d
DAMAGE`, so the bit that prints `THAT WEAPON IS TOO WORN OUT` is X. A bit that names no row and
   does nothing is dead, and gets no key.
4. **One key table per port.** A button that does not exist on one cartridge must not be reachable
   on it.
5. **Write a promise per key** (`z` _engages_) in the console's own words, and **generate the
   on-screen hint from the promises**, so the sentence a player reads and the bit a key sends are
   the same data.
6. **The gate re-reads the promises from the built artifact** and holds each against the cartridge:
   `scripts/pad_probe.mjs --check` loads `dist/ui/emulator/pads.js` and maps each promise to the
   text the cart has to print. Teeth, measured: swapping the SNES `z`/`x` promises (bits untouched)
   fails with 2 problems naming `snes z (1 << 1) promises "avoids" … health 17`, and the old
   pixel-diff gate could not see that swap at all.
7. **The frame you press on is measured.** START lands at port frame **8** on the Game Boy, **24**
   on the Game Gear, **7** on the SNES (found by sweeping the window), and the game's RNG burns a
   round at the next frame — so a "same seed" claim has to name the frame it read.
8. **On the handhelds the byte scan _is_ the method**: they keep no text in RAM (their strings are
   tiles), so the engage bits are the ones that move bytes below the framebuffer — measured 5 bytes
   each, 20 → 17. The gate reports those rows as unchecked-by-text rather than claiming a string
   match.

A report from a player is data. The table above is the **second** SNES table: the first was built
from pixel rows, shipped, and a player said "`x` is A and it engaged the card" — the opposite of
what the rows implied, and the text read out of RAM agreed with the player.

## Phase 6 — the gates, and teeth

| change                                               | the gate that proves it                                                                         |
| ---------------------------------------------------- | ----------------------------------------------------------------------------------------------- |
| cart bytes, manifest, host                           | `npm run emulators:check` — bytes against the pin, and the page's host drawing the pinned frame |
| a pad table, a key binding, the pad row              | `npm run emulators:pads` (36 bit runs on 3 pinned carts, promises re-read from `dist/`)         |
| the cart against the reference core                  | `frame({op: 'verifyRecompile', auto: true})` — pixels, regions, audio, and must-fail controls   |
| the shared C rules                                   | the port's own `test` and `mutation`, and the shared fixture run on all four implementations    |
| the TypeScript rules                                 | `npm run check`, then `npm run mutation`                                                        |
| the engine's published layout                        | the three ABI probes, in the same commit as the layout                                          |
| anything that changes what the screen does over time | `frame({op: 'flash'})`; `frame({op: 'verify'})` for "is it rendering"                           |
| art                                                  | the port's `art` gate, then `sprites`/`tiles` on the running cart                               |

Three rules that keep gates honest, all learned the hard way:

- **prove a new gate by reversing the fix** and running it. The pad gate reports 2 named problems
  against a swapped promise table; the Game Boy seed gate reports 2 of 629 checks failing against
  the formatter it replaced.
- **prove "nothing changed" by hash**, not by a passing suite: a suite passes on a ROM that does not
  contain the fix.
- **a gate that cannot fail is a comment with an exit code**: a new rule needs a mutant that names
  it (`snes/tools/mutants.tsv`), and an assertion whose bar is a floor is not a measurement.

## Phase 7 — CI

The deploy runs the chain, and the order matters: build the **ROM** (in the port's container, for
the SNES), then `node scripts/build-emulators.mjs` from **that** ROM, then
`npm run emulators:check`, then assemble the site with the carts in it. Pin the toolchain version
(`romdevtools` in `package.json` devDependencies, no `npx` at run time) — the bytes are a pin, and
a moving core moves the pin.

Two honesty rules that belong in CI, not in prose:

- a cart built for the first time in CI is **authored, not measured**. Say so in the manifest's
  `note` and keep the port out of the manifest's `served` list until the measured fields arrive —
  the page's menu is driven by `served`, so an unmeasured port cannot be offered by accident.
- `hasAudio` is `peakSample: 0` measured and written down, never inferred from the hardware.

## The traps, in the order they cost time

- **The face bits are per core** (phase 5). The worst bug, and a player found it.
- **The licence is inside the file**, and two of Scoundrel's three cores are non-commercial.
- `pixels()` is length 0; `wc_info.memory` is 0 pages; `wc_render` reports the native size, not the
  drawn size.
- **the recompile's platform id and the verifier's core id are different strings** (`gg` /
  `genesis`).
- a big cart needs a big heap in the Node gates: the SNES cart runs under
  `node --max-old-space-size=12288`, and that is the spelling of `npm run emulators:pads`.
- a running core can be wedged by your own instrumentation: no probes in timing loops, no
  `cpu({op: 'read'})` in a measurement loop (froze the Game Boy core, 2026-12-09).
- a `memory` read that comes back as a **path** instead of bytes parses as zeros, and zeros read as
  "the cartridge wedged". It does not: pass `inline: true`.
- reading romdev's `framebuffer` region on the SNES core measures black while
  `frame({op: 'screenshot'})` renders — a `frame({op: 'flash'})` run reported `motion 0` and came
  back INCOMPLETE on a cart that is visibly animating. Trust the screenshot and the page's own
  pixels; do not conclude "wedged" from one region read.
- **a number on a panel has to be printable at the width you gave it**, and an A/B needs a value
  that exercises both branches: Scoundrel's seeds at or above 32 768 print unsigned and below that
  signed, so one screenshot at a small seed proves nothing.
- **two carts at the same inputs may legitimately differ in a bounded box**: the Game Boy draws its
  cursor with four hardware sprites, and a forced 8-pixel cursor shift moves at most 256 pixels of a
  48 × 48 box's 2 304 (measured 2026-12-09). Say what may differ, by how much, and how much of the
  screen was compared.
- the two gzip implementations disagree on these files, in both directions (the SNES cart is
  1 156 032 B under node's `zlib.gzipSync(level: 9)` against 1 158 901 B under `gzip -9 -c`, the
  Game Gear's 671 198 B against 574 150 B, measured 2026-12-10, unexplained). Label every gzip
  number with its command, and never merge the columns.

## The cost conversation, in the words that survived

Measured 2026-12-10 on the pinned carts: the SNES cart is **94.148 % of its own file** in 256
translated core functions and **0.614 % cartridge image**; the Game Boy's is 82.559 % code with 32
such functions and no body over 68 243 B; the Game Gear's is 91.616 % with 80, and one body over
100 KB (`z80_interp`, 131 827 B). The boundary is the core, not the container, and the recompiler's
translated source pool says why — `node_modules/romdevtools/src/analysis/recompile/wat/`, measured
the same day: SNES 30 files / 5 614 504 B against Game Boy 11 / 583 476 B and Master System 12 /
386 628 B, and the SNES's four biggest are **chip units** (`ares-chips.json` 3 023 846 B,
`snes9x-chips.json` 1 173 054 B, `snes9x-superfx.json` 705 979 B, `snes9x-apu.json` 152 333 B) that
a plain LoROM cartridge never uses. Ship the wasm, quote the gzip'd size, measure instantiation on
real devices, and show the player the numbers.

## The record discipline (this is what makes the doc trustworthy)

- every number gets a **date, the command, and the artifact** it measured (a cart's sha256, a
  manifest's key count);
- say what you did **not** measure, in the sentence next to what you did;
- a claim that two carts agree says what may differ, by how much, with the bound measured, and how
  much of the screen was compared;
- a test whose assertion is a floor is not a measurement — record the number, and name the guard;
- a doc that records a measurement belongs in the commit that made it, and a commit that moves
  cartridge bytes is one fix, so `sha256sum` per commit is a per-fix claim;
- a "nothing changed" claim about a build output is proven by hash, and an "unchanged vs HEAD"
  claim about a path git ignores is vacuous.

## The files worth copying

| path                                | what it is                                                             |
| ----------------------------------- | ---------------------------------------------------------------------- |
| `common/src/game/scoundrel_abi.h`   | the layout published by a `sizeof` chain, and the assert style         |
| `gb/tools/gb_rom.mjs`               | a record file: the manifest, the header step, the checks, the numbers  |
| `gamegear/tools/gg_rom.mjs`         | the same for a z80 cart, with the checksum-and-pad header step         |
| `scripts/mcp-over-http.mjs`         | driving the bundled emulator server from a build script                |
| `scripts/build-emulators.mjs`       | the recompile call, its platform ids, the `.wasc` unpack, the manifest |
| `scripts/emulator-carts.mjs`        | the pin gate: bytes vs manifest, and the page's host drawing the frame |
| `scripts/pad_probe.mjs`             | the pad gate: control runs, bit runs, promises, the record             |
| `scripts/wasm_sections.mjs`         | the size forensic, the memory map, the licence read out of the file    |
| `src/ui/emulator/host.ts`           | the page's host: the ABI v4 handshake, the frame, the clock, the audio |
| `src/ui/emulator/pads.ts`           | the per-port key tables, the promises, the generated hint              |
| `tests/emulator-pads.test.ts`       | the host-side half: the hint is recomputed from the table, not prose   |
| `tests/web-scale.test.ts`           | the CSS scale, measured against the three known screens                |
| `snes/tools/Containerfile`          | a port's toolchain image, so no host install is ever needed            |
| `research/wasm-emulators/README.md` | the record every number above points into                              |

## Open questions this repo left for the next game

- **Which units the core links, and their size.** The names in the file are `shardN`, not unit
  names, and no per-unit size was taken, so nobody has measured what a chip-free LoROM cart would
  cost. That is the biggest lever on 42.7 MB, and it is an upstream question.
- **Serving the `.wasc` and inflating in the browser**: ~1 MB smaller over the wire for the Game
  Gear, per the ZIP header's own fields, and the SNES `.wasc` size was never measured.
- **Sound.** Every cart measured `peakSample: 0`, so the page promises none, and nobody has
  established whether the driver ever writes the buffer for these builds.
- **What the 2 097 152 B data segment at linear `0x240000` in the SNES cart is** — 8 × the
  cartridge image it sits beside.
- **A browser session, and the wire.** Every gate drives the page's host in Node; every gzip figure
  is local. There is no DOM-level pad test and no transfer measurement in this repo.
- **A new screen aspect.** The pad row and the scale are per-port CSS, and `tests/web-scale.test.ts`
  measures the three known screens; a fourth aspect is unmeasured.

## The sequence, end to end

1. write the rules in pure C, publish the layout by a `sizeof` chain, build it on all three
   compilers (the ABI probes are the gate);
2. fork a working example per console, and get a **running cartridge** before writing any art;
3. write the per-console UI on a narrow presentation API, driven by the shared fixture file;
4. build the ROMs of record, run the header steps, write the record files with their hashes;
5. build **one** wasm cart and read its descriptor: size, gzip, licence, bits, first frame, audio —
   that is the shippability decision, made before the page exists;
6. write the page host against the ABI export set, and gate its pixels against the reference core's
   pinned frame;
7. measure the pad per core, bind keys, write the promises, generate the hint, and gate the
   promises against the cart's own answers;
8. put the gates in CI behind the ROM build, pin the toolchain, and keep unmeasured ports out of
   `served`;
9. record every number with its command, date and not-measured list, and never copy a number
   forward.
