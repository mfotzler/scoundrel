# Guidance for a multiplatform game in C, shipped as browser wasm carts

Copy this directory into a new repository and it is that repository's guidance. It has no code,
nothing to build, and no path that assumes the repo it came from.

It came from **Scoundrel** (a card game with a shared C rules engine and three ports: SNES, Game Boy,
Game Gear; the same three ports shipped as wasm in a page). Everything factual here is labelled with
where it was measured, and the label is part of the fact.

## How to read it

In order, once, before phase 0:

| File                                                     | Answers, in one line                                                                   |
| -------------------------------------------------------- | -------------------------------------------------------------------------------------- |
| [`00-ground-rules.md`](00-ground-rules.md)               | the discipline: numbers, gates with teeth, git, what a claim has to carry              |
| [`10-repo-scaffold.md`](10-repo-scaffold.md)             | the tree, `AGENTS.md`, tool containers, the "nothing installed on the host" rule       |
| [`20-shared-engine.md`](20-shared-engine.md)             | one C engine compiled by three compilers, and the ABI header that publishes its layout |
| [`30-snes.md`](30-snes.md)                               | SNES: 65816 C, VRAM/OAM/palette rules, art, frame budget, luna                         |
| [`31-game-boy.md`](31-game-boy.md)                       | Game Boy: sm83 SDCC, C89, OAM DMA, sprites, serial, the SDCC layout traps              |
| [`32-game-gear.md`](32-game-gear.md)                     | Game Gear / SMS: z80 SDCC, the VDP's real rules, tile format, the header step          |
| [`40-cartridge-of-record.md`](40-cartridge-of-record.md) | building the ROM, header steps, hashing, the record file, honest A/Bs                  |
| [`46-gates-and-mutants.md`](46-gates-and-mutants.md)     | the gate stack, what each layer proves, mutants, and how to prove a gate has teeth     |
| [`50-wasm-cart.md`](50-wasm-cart.md)                     | the served cart: recompile, size forensics, licence, serving, CI                       |
| [`51-pad.md`](51-pad.md)                                 | the pad: libretro bits, per-core truth, measuring your own game, the pad gate          |
| [`52-page-host.md`](52-page-host.md)                     | the page that runs it: canvas, frames, audio clock, DOM, input, lifecycle              |
| [`60-troubleshooting.md`](60-troubleshooting.md)         | symptom → cause, the silent failures, emulator-protocol traps                          |
| [`links.md`](links.md)                                   | the official documentation, one row per question it answers                            |
| [`templates/`](templates/)                               | `AGENTS.md`, a port record, a gate checklist, a port README — fill-in files, not prose |

Under a specific task: `20` + `3x` + `40` + `46` before writing any port code; `50`/`51`/`52` before
serving anything; `60` the moment something is weird.

## How to copy it

```sh
cp -R /path/to/source-repo/guidance ./guidance
```

Decide the placeholders **once**, write them in `AGENTS.md` (see
[`templates/AGENTS.md`](templates/AGENTS.md)), and keep them stable:

| Placeholder                 | Meaning                                                         |
| --------------------------- | --------------------------------------------------------------- |
| `game`                      | the game, lower case — `game/src/engine`, `game.gb`             |
| `Game`                      | the game, title case — the page title, `GameRules`              |
| `GAME`                      | the game, upper case — C macro prefixes, `GAME_STATE_SIZE`      |
| `gb/`, `snes/`, `gamegear/` | the port directories; keep these names unless you have a reason |
| `gb.sh`, `snes.sh`, `gg.sh` | the port tool wrappers                                          |
| `<sha256>`, `<N> B`         | a hash and a byte count you have measured, not a template       |

Command blocks use `gamegear/` and `snes/` literally as examples. Replace the directory names and
run them; do not treat a command in this bundle as runnable in the repo you copied it from.

## The rule that makes the rest of this worth reading

**Every number in a repo like this is a measurement, not a fact about the hardware.** Hardware facts
have sources ([`links.md`](links.md)); measurements have a date, a command, and an artifact
([`00-ground-rules.md`](00-ground-rules.md)). The two get confused within a week, and a confused
number is how a whole port ends up built on a claim that was never true.

Every Scoundrel figure in this bundle is labelled as one, with the date (2026-12-10) and the
`file:line` it was read from. Treat those labels as **worked examples of the shape a claim takes** —
never as a baseline for your game. The instruction in
[`00-ground-rules.md`](00-ground-rules.md) is that you do not copy a number forward, including from
this bundle. A claim whose number has no label is a defect in this bundle: fix the bundle, do not
repeat the number.

## The sequence, end to end

Nine steps, each with a gate, in the order that worked. The files to read at each step, in brackets.

1. Write the rules in **pure C**, publish the layout by a `sizeof` chain, and build it on all three
   compilers — the ABI probes are the gate. [`20`](20-shared-engine.md)
2. Fork a **working example** per console and get a running cartridge **before writing any art**:
   bring-up is a long chain of fragile init with no partial credit.
   [`30`](30-snes.md) [`31`](31-game-boy.md) [`32`](32-game-gear.md)
3. Write the per-console UI on a **narrow presentation API**, driven by the shared fixture file, so one
   scenario list feeds every implementation. [`20`](20-shared-engine.md)
4. Build the **ROMs of record**, run the header steps, and write the record files with their hashes —
   the record is the claim, and `git diff` on a build output is vacuous. [`40`](40-cartridge-of-record.md)
5. Build **one** wasm cart and read its descriptor: size, gzip, licence, bits, first frame, audio. That
   is the shippability decision, made **before the page exists**. [`50`](50-wasm-cart.md)
6. Write the page host against the ABI export set, and gate its pixels against the reference core's
   pinned frame. [`52`](52-page-host.md)
7. **Measure the pad per core**, bind keys, write the promises, generate the hint from the table, and
   gate the promises against the cart's own answers. [`51`](51-pad.md)
8. Put the gates in CI **behind the ROM build**, pin the toolchain, and keep an unmeasured port out of
   `served`. [`46`](46-gates-and-mutants.md) [`10`](10-repo-scaffold.md)
9. Record every number with its command, its date and its not-measured list, and never copy a number
   forward. [`00`](00-ground-rules.md)

## Provenance: the Scoundrel files behind this bundle

These paths are **in the repo this bundle came from**, not in the bundle. They are the implementations
the prose was read out of, and the working versions of the four templates.

| Path (in Scoundrel)                 | What it is                                                             |
| ----------------------------------- | ---------------------------------------------------------------------- |
| `common/src/game/scoundrel_abi.h`   | the layout published by a `sizeof` chain, and the assert style         |
| `common/tools/engine_sync.py`       | the ban on a second copy of the engine, as a digest check              |
| `gb/tools/gb_rom.mjs`               | a record file: the manifest, the header step, the checks, the numbers  |
| `gamegear/tools/gg_rom.mjs`         | the same for a z80 cart, with the checksum-and-pad header step         |
| `gamegear/tools/gg_probe.mjs`       | the probe decoder: bytes → the numbers the probe publishes             |
| `snes/tools/abi_probe.sh`           | the 65816 side of the same contract                                    |
| `snes/tools/Containerfile`          | a port's toolchain image, so no host install is ever needed            |
| `scripts/mcp-over-http.mjs`         | driving the bundled emulator server from a build script                |
| `scripts/build-emulators.mjs`       | the recompile call, its platform ids, the `.wasc` unpack, the manifest |
| `scripts/emulator-carts.mjs`        | the pin gate: bytes vs manifest, and the page's host drawing the frame |
| `scripts/pad_probe.mjs`             | the pad gate: control runs, bit runs, promises, the record             |
| `scripts/wasm_sections.mjs`         | the size forensic, the memory map, the licence read out of the file    |
| `src/ui/emulator/host.ts`           | the page's host: the ABI v4 handshake, the frame, the clock, the audio |
| `src/ui/emulator/pads.ts`           | the per-port key tables, the promises, the generated hint              |
| `tests/emulator-pads.test.ts`       | the host-side half: the hint is recomputed from the table, not prose   |
| `tests/web-scale.test.ts`           | the CSS scale, measured against the three known screens                |
| `research/wasm-emulators/README.md` | the record every cart number in this bundle points into                |

One row is deliberately missing: the source repo's **Game Boy port has no probe decoder**, so its
probe's published offsets are recorded in prose and gated nowhere — the port says so itself, and names
the Game Gear's decoder as the model (`gb/README.md:230`, 2026-12-10). A provenance table that lists
only what exists, and says what does not, is the kind of table a reader can trust.

## Open questions the source repo left, dated 2026-12-10

Scoundrel's, unanswered. Each is a question your project can answer with a measurement, and the list
lives with the numbers it is about: the cart-side ones (which units a core links, serving the `.wasc`
and inflating in the browser, sound, the 2 097 152 B data segment in the SNES cart, the wire) are in
[`50-wasm-cart.md`](50-wasm-cart.md) §5; the pad-side ones (no DOM-level pad test, no browser session)
in [`51-pad.md`](51-pad.md); the aspect one (the pad row and the scale are per-port CSS, measured
against three known screens, a fourth aspect unmeasured) in [`52-page-host.md`](52-page-host.md).
Quoted as open, not as facts: an open question that moves into a doc as a number has stopped being a
question.
