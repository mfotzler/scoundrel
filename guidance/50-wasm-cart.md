# 50. The wasm cart

Answers: **how a real cartridge becomes a browser artifact, what the file actually contains, what it
costs, what it is licensed as, and how CI proves it.**

The approach this doc assumes: you do **not** port the game to TypeScript. You build the **cartridge**,
hand the ROM of record to a **static recompiler** that turns an emulator core into one self-contained
`.wasm`, and write a small page host ([`52-page-host.md`](52-page-host.md)) that instantiates it, draws
its framebuffer, clocks it, and pushes bits into its input word
([`51-pad.md`](51-pad.md)). The page then plays the same bytes the cartridge plays.

## 0. Buy the core's facts before you design anything

Every expensive surprise in this shape is a property of the **emulator core**, not of the game, and none
of it is visible from the game's source. Measure it on day one, from one ROM, and design the page around
facts.

Worked example — Scoundrel, measured 2026-12-10 on `romdevtools` 0.156.3 against the carts pinned in
`web/emulators/manifest.json`, by `node scripts/emulator-carts.mjs` (fields) and
`node scripts/wasm_sections.mjs` (the file walked section by section). **These are not a baseline: a core
update moves the size, the pad bits, the audio state and the first frame.**

| fact                                               | Game Boy                        | Game Gear                                                        | SNES                                             |
| -------------------------------------------------- | ------------------------------- | ---------------------------------------------------------------- | ------------------------------------------------ |
| cart bytes                                         | 1 866 015                       | 4 614 274                                                        | 42 698 264                                       |
| `gzip -9 -c`                                       | 254 486                         | 574 150                                                          | 1 158 901                                        |
| wasm code section, share of the file               | 82.559 %                        | 91.616 %                                                         | 94.349 %                                         |
| — of it, the translated core (`shardN` functions)  | 32 fns, 79.648 %                | 80 fns, 88.457 %                                                 | 256 fns, 94.148 %                                |
| the cartridge image, share of the file             | 32 768 B, 1.756 %               | 32 768 B, 0.710 %                                                | 262 144 B, 0.614 %                               |
| wasm memory reserved (no bytes in the file)        | 20 pages, 1.31 MB               | 31 pages, 2.03 MB                                                | 125 pages, 8.19 MB                               |
| first frame with a picture                         | 1                               | 20                                                               | 9                                                |
| screen                                             | 160 × 144                       | 256 × 192                                                        | 256 × 224                                        |
| audio sample rate                                  | 32 768                          | 44 100                                                           | 32 040                                           |
| `peakSample` over the measured frames              | 0                               | 0                                                                | 0                                                |
| ms per frame, in the page's own host, this machine | 1.119                           | 1.766                                                            | 8.593                                            |
| ABI v4 exports (`imports: 0`, `memoryExport: 1`)   | 24                              | 33                                                               | 30                                               |
| core, and the licence the file states for it       | gambatte `GPL-2.0-only AND MIT` | Genesis Plus GX `LicenseRef-GenesisPlusGX AND LGPL-2.1-or-later` | snes9x `LicenseRef-snes9x AND LGPL-2.1-or-later` |

Six of those lines are decisions:

1. **The wasm is an emulator, not your game.** The Game Boy's cartridge image is 1.756 % of its cart, the
   SNES's is 0.614 %; the rest is translated core. A 256 KB game served as 42.7 MB is a core, and the
   lever is the core, not your art.
2. **Size it gzip'd, not raw.** The biggest file is the most compressible — 36.8 × for the SNES against
   7.3 × for the Game Boy — because the core arrives as repeated shapes (209 SNES function bodies of
   exactly 160 657 B, measured). 1.16 MB is the transfer number; 42.7 MB is the instantiation number.
3. **The licence is inside the file, and it decides the business model before line one.** The cart's
   `romdev.recompile` section states the SPDX expression and the core's own words: snes9x and Genesis
   Plus GX are **non-commercial** ("the cart may not be sold or used commercially"), gambatte is
   `GPL-2.0-only AND MIT` with a source-offering term. A page that charges has to drop the
   non-commercial cores. Read this in phase 0, not at launch. (Recorded from the section's own text;
   the toolchain's `LICENSES/` was not read.)
4. **The input bit table is a property of the core, it differs per core, and guessing it produces a game
   that plays wrong on one console in three** ([`51-pad.md`](51-pad.md)).
5. **`firstOutputFrame` is the core's boot, not your title.** The Game Gear's core shows a logo for 20
   frames, so a "press START at frame 7" rule is per core, measured per core.
6. **`peakSample: 0` means you have no sound to promise** — on all three carts, on games that do have
   sound on hardware. `hasAudio` in a manifest is a measurement, never an aspiration.

The cost conversation, measured, on a 16.7 ms budget: one 1.16 MB transfer and a 42.7 MB instantiation
on a phone, at 8.6 ms of measured CPU per frame on this machine (Scoundrel's SNES cart, 2026-12-10).

## 1. The build

One tool call, and its parameters are the trap (Scoundrel's working version:
`scripts/build-emulators.mjs`):

```text
disasm({target: 'recompile', emit: 'wasmcart', platform: 'gb' | 'gg' | 'snes',
        romPath: <the ROM of record>, outputPath: <a .wasc to unpack>})
```

- The recompile takes the **port's** platform id (`gg`), while the verification tools take the **core
  family** (`genesis`). Sending `genesis` to the recompile is a
  `read out of bounds: offset=0 len=65536 size=8192` that never names the platform it meant.
- It returns a **`.wasc`** — a ZIP of the wasm. Unpack it and serve the wasm. Scoundrel's Game Boy and
  Game Gear containers measured 271 351 B and 593 583 B, so reading the ZIP's own header fields (sizes as
  u32 at +18 and +22) is a useful sanity check.
- If the recompile is only exposed through a tool surface, start the bundled server and speak the
  protocol from your build script (Scoundrel: `scripts/mcp-over-http.mjs`) — no CLI, nothing installed,
  bound to localhost with a session token.
- **The bytes are deterministic** (measured: the same hash from two builds, Game Boy). So a hash is a real
  pin, and CI has to reproduce it.
- Pin the toolchain version in `package.json` (no `npx` at run time): the bytes are a pin, and a moving
  core moves the pin.
- A big cart needs a big heap in the Node gates: Scoundrel's SNES cart runs under
  `node --max-old-space-size=12288`, and that is the spelling of the pad gate's npm script.

## 2. Read what the cart says about itself

`scripts/wasm_sections.mjs` walks the file and prints it, **self-checking** (every walk says whether it
landed on its section's end):

- `romdev.recompile` is a JSON note: `referenceCore`, `mapping`, `romSha1`, the memory **regions as
  linear addresses** (that is the map your host uses), the probe fields (`trapped`, `pc`, `nvram`,
  `ninterp`, …), the framebuffer offset, the audio sample rate, `conventions.settleFrames`, the upstream
  repo **and commit** for every unit inside, the SPDX expression and the licence in the core's own words.
  Scoundrel measured 3 906 B / 5 184 B / 10 863 B, naming 16 / 27 / 42 linear ranges (12 / 9 / 6 after
  merging).
- the `memory` **section** is the real reservation: 20 / 31 / **125** pages = 1 310 720 / 2 031 616 /
  8 192 000 B, no max, three bytes in the file. `wc_info.memory` reports **0 pages** — it is not where
  the wasm memory lives. A reservation costs no download, and it is a different fact from the file size:
  keep them apart.
- the data segments say where the cartridge image sits: the SNES's 262 144 B at linear `0x100000`, the
  Game Boy's 32 768 B at `0x40000`, the Game Gear's 32 768 B inside a 327 680 B segment at `0x110000`.
  **A segment the descriptor names nothing for is normal** — the note maps the console's RAM regions and
  probe fields, not the ROM image — including the SNES's 2 097 152 B segment at `0x240000`, inside the
  largest window the note leaves unnamed (`0x9b7f1..0x600000`). Nobody has measured what that segment is.
- the two gzip implementations disagree on these files, **in both directions** (the SNES cart is
  1 156 032 B under node's `zlib.gzipSync(level: 9)` against 1 158 901 B under `gzip -9 -c`; the Game
  Gear's 671 198 B against 574 150 B; measured 2026-12-10, unexplained). **Label every gzip number with
  its command, and never merge the columns.**

## 3. Serving

- Serve with **`Content-Encoding: gzip`** (or brotli) and a long-lived immutable cache key on the hashed
  filename; the transfer number is the gzip'd one.
- Keep the **manifest** in git and the **carts out** of it. The manifest is the pin: source ROM hash, cart
  hash, size, screen, sample rate, `firstOutputFrame`, `hasAudio`, the licence, and a `served` list.
- **A cart built for the first time in CI is authored, not measured.** Say so in the manifest's `note`, and
  keep the port out of `served` until the measured fields arrive — if the page's menu is driven by
  `served`, an unmeasured port cannot be offered by accident.
- `hasAudio` is `peakSample: 0` measured and written down, never inferred from the hardware.
- Ship the wasm, quote the gzip'd size, measure instantiation on real devices, and **show the player the
  numbers** ([`52-page-host.md`](52-page-host.md) §4).

## 4. The gates

| Question                                  | Gate                                                                                                    |
| ----------------------------------------- | ------------------------------------------------------------------------------------------------------- |
| are the served bytes the pinned ones?     | the cart gate: bytes vs manifest, **and the page's own host drawing the reference core's pinned frame** |
| does the cart behave like the real ROM?   | `frame({op:'verifyRecompile', auto:true})` — pixels, regions, audio, must-fail controls                 |
| where does it first differ from the core? | `frame({op:'findDiverge'})`, `level:'instruction'` for the first divergent instruction                  |
| is the picture alive (no flashing)?       | `frame({op:'flash'})`, over a long range, in one call                                                   |
| what does the file contain?               | the section walk (§2)                                                                                   |
| is the pad right?                         | the pad gate ([`51-pad.md`](51-pad.md))                                                                 |

The pixel gate does double duty: a pad that does nothing shows up as a frame that never changes.

## 5. The size lever, and what is not measured

The boundary is the core, not the container. The recompiler's translated source pool says why (Scoundrel,
measured 2026-12-10 in `node_modules/romdevtools/src/analysis/recompile/wat/`): SNES 30 files /
5 614 504 B against Game Boy 11 / 583 476 B and Master System 12 / 386 628 B, and the SNES's four biggest
are **chip units** (`ares-chips.json` 3 023 846 B, `snes9x-chips.json` 1 173 054 B,
`snes9x-superfx.json` 705 979 B, `snes9x-apu.json` 152 333 B) that a plain LoROM cartridge never uses.

Open, and worth asking upstream before you optimise:

- **which units the core links, and their size** — the names in the file are `shardN`, not unit names, so
  nobody has measured what a chip-free LoROM cart would cost. That is the biggest lever on 42.7 MB.
- **serving the `.wasc` and inflating in the browser**: ~1 MB smaller over the wire for the Game Gear, per
  the ZIP header's own fields; the SNES `.wasc` size was never measured.
- **sound**: every cart measured `peakSample: 0`, so nobody has established whether the driver ever writes
  the buffer for these builds.
- **a browser session, and the wire**: every gate drives the page's host in Node; every gzip figure is
  local.
