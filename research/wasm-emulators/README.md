# The emulator carts a browser would need

**Question:** the web frontend speaks to the engine in TypeScript. The three console
ports speak to their own silicon. Could the page run a port inside an emulator instead,
what would that emulator cost to ship, and what does the page have to do to drive it?

**Answer, as of this writing:** yes, for all three ports. A cart is one `.wasm` file with
no dependencies at all — 1.9 MB for the Game Boy and 4.6 MB for the Game Gear, 254 KB and
574 KB compressed, and 42.7 MB for the SNES, 1.16 MB compressed — and a page can drive it
in about forty lines. The SNES cart is the one that is not cheap: 23 times the Game Boy's
bytes on disk (4.5 times it compressed) and 8.6 ms of measured CPU per frame against the
Game Boy's 1.1 ms, on a 60 fps budget of 16.7 ms, so it is a slower download and a
hotter page. What the browser cannot do yet is make any sound, on any of the three. The
SNES port's cart is pinned and served as of 2026-12-10; its ROM comes from the port's own
container (`snes/tools/snes.sh sdk` builds the SDK's tools for this CPU, the section
below), and the deploy workflow builds the ROM there and the gate measures the cart. For
starting a new game in this shape, `../../guidance/README.md` is the sequence — phases, gates,
traps — and it cites every number here as Scoundrel's, measured on these carts on this
toolchain, never as a baseline to copy.

Every number below about a cart's bytes came from `scripts/emulator-carts.mjs`, which is
the re-runnable measurement and the gate: `node scripts/emulator-carts.mjs --check`. The
bytes themselves are produced by `scripts/build-emulators.mjs`, so they live in no commit;
the manifest next to them (`web/emulators/manifest.json`) is what the page reads to learn
which carts exist. A section that measures something other than a cart's bytes names the
command that measured it — `scripts/pad_probe.mjs` for what a button bit does to a frame and
to the cartridge's own state, `scripts/wasm_sections.mjs` for what a cart's bytes are made of,
`tests/web-scale.test.ts` for the scale a room takes — and that is the rule this document is
written under: a number with no command is not a measurement.

---

## What a cart is

A cart is the output of romdev's **static recompilation**: `disasm({target:'recompile',
emit:'wasmcart', platform, path, outputPath})` turns a whole ROM into a wasmcart whose
hardware is the port's real emulator core, compiled to Web Assembly (gambatte for Game
Boy, Genesis Plus GX for Game Gear, snes9x for the SNES) and driven by a WAT-compiled
68000/Z80 interpreter. Both handheld mental models already say this is the intended path
(`gb/MENTAL_MODEL.md:366`, `gamegear/MENTAL_MODEL.md:204`). The SNES's says it too, in the
copy romdev bundles: `node_modules/romdevtools/src/platforms/snes/MENTAL_MODEL.md:319-322`,
"SNES ROMs can be recompiled whole into a wasmcart … The cart's hardware is a port of
snes9x, the reference core … verified against with `frame({op:'verifyRecompile', cart,
reference})`". This document used to cite a repo file, `snes/MENTAL_MODEL.md:205`, for the
same claim; that file does not exist (see the container section), and the SNES cart is
built here as of 2026-12-10.

What the page has to satisfy is wasmcart's ABI v4, measured off all three carts:

|             | Game Boy | Game Gear | SNES |
| ----------- | -------- | --------- | ---- |
| exports     | 24       | 33        | 30   |
| **imports** | 0        | 0         | 0    |

Zero imports is the important row: the cart needs no JavaScript helper, so a page can
`fetch` it, `WebAssembly.instantiate` it with an empty import object, and be a complete
host. All three carts declare `flags: 0` and `gpu_api: 0` — a plain 2D RGBA framebuffer,
no WebGL/WebGPU pass, no pointer/wheel/keys channels. The SNES cart is the same shape as
the other two, which is the whole reason the page needed no new channel for it.

The four things a host must do every frame, measured rather than assumed:

- **the clock**: `wc_get_info()` gives `time_ptr`; the host writes 20 bytes there
  (`time_ms` f64, `delta_ms` f64, `frame` u32) before each `wc_render()`. A cart seeded
  from the frame counter (all three of ours are) reads it.
- **the pads**: 20 bytes per player at `input_ptr`, in the `WC_BTN_*` bitmask — not the
  port's own `GB_PAD_*` bits. The Game Boy port spells START as `0x08` in
  `gb_shim.h`; the ABI spells it `1 << 6`. Getting this wrong is silent.
- **the call**: `wc_render()`.
- **the pixels**: `width × height × 4` bytes at `fb_ptr`, top-down RGBA. Game Boy is
  160×144; Game Gear is 256×192 _including its border_ — measured: the drawn content
  starts at x=8 (`contentBox.minX`), so the 8-pixel black left border is the cart's,
  and cropping is a page choice, not the port's. The SNES is 256×224 with
  `contentBox.minX: 0` and `maxX: 255` — full-bleed, nothing to crop.

All three entries are in `web/emulators/manifest.json`, which is generated from the carts
by the same script that checks them.

## What it costs to ship

|                 | bytes      | compressed (`gzip -9`) | first frame with picture | ms/frame on this machine |
| --------------- | ---------- | ---------------------- | ------------------------ | ------------------------ |
| `gb.wasm`       | 1 866 015  | 254 486                | 1                        | 1.119                    |
| `gamegear.wasm` | 4 614 274  | 574 150                | 20                       | 1.766                    |
| `snes.wasm`     | 42 698 264 | 1 158 901              | 9                        | 8.593                    |

All three rows re-measured 2026-12-10 on the bytes `node scripts/emulator-carts.mjs
--check` pins (the Game Boy's row was 1 867 995 / 253 679 here, from an older cart — the
`gb.wasm` on disk is 1 866 015 B, and the 1 980 B shrink is recorded, unexplained, in the
CI section's served-bytes paragraph). The "compressed" column is `gzip -9 -c <file> |
wc -c` measured here, not a transfer observed off Pages: this sandbox has no egress, so
what GitHub Pages actually sends is the follow-up the CI section names. The frame column
and the ms/frame column are the gate's own fields (`firstOutputFrame`, `msPerFrame`) from
the same run.

For comparison the whole web frontend is a few tens of kilobytes, so a cart is the
dominant download by two orders of magnitude. All three are served `Content-Type:
application/wasm` (see `scripts/serve-web.mjs`) and are cacheable forever by content
hash if the page asks. The Game Gear cart's first picture arrives at frame 20 — the core
boots the logo screen first — while the Game Boy cart draws at frame 1 and the SNES at
frame 9.

The container romdev actually returns is a `.wasc` (a ZIP of the wasm): 271 351 B and
593 583 B respectively. `build-emulators.mjs` unpacks it itself rather than asking for
the wasm inline — the ZIP's header puts the compressed and uncompressed sizes as u32 at
+18 and +22, the entry name length as u16 at +26 and the name from +30, and those offsets
read back as exactly the byte counts the recompile reports on both carts. Serving the
`.wasc` and inflating in JS would be ~1 MB smaller over the wire for Game Gear than the
raw wasm with gzip; not worth it for these sizes, recorded in case it is one day. The
SNES cart's `.wasc` size is **not** in that pair — the build unpacks it and keeps only
the wasm, and the temp `.wasc` was not measured, so nothing here says how big it is;
gzip -9 of the raw wasm (1 158 901 B) is the only compressed SNES number on this page.

The size gap, as measured: `42 698 264 / 1 866 015` is 23× the Game Boy's file raw and
4.5× compressed. Per byte the SNES cart is the most compressible of the three — gzip
shrinks it 36.8×, against 7.3× for the Game Boy and 8.0× for the Game Gear — so most of
those 42.7 MB are repetitive bytes.

## What the 42.7 MB is: the core's code, not the cartridge

The question a 256 KB `.sfc` served as a 42.7 MB file asks is "what is in there". Measured
2026-12-10 with `node scripts/wasm_sections.mjs`, which walks the wasm section table and
then the size of every function body and every data segment, and then the `memory` section
and the file's own `romdev.recompile` descriptor, so the address space and the licence are
measured from the same bytes (each walk checks it landed on its section's end and says so):

|                 | file       | code section         | bodies | bodies over 100 KB                               | data section       | data segments over 8 192 B                                                |
| --------------- | ---------- | -------------------- | ------ | ------------------------------------------------ | ------------------ | ------------------------------------------------------------------------- |
| `gb.wasm`       | 1 866 015  | 1 540 563 (82.559%)  | 306    | none (largest body 68 243 B)                     | 316 599 (16.967%)  | 262 144 B at `0xa9800`, 32 768 B at `0x40000`                             |
| `gamegear.wasm` | 4 614 274  | 4 227 402 (91.616%)  | 175    | 1 (131 827 B)                                    | 378 787 (8.209%)   | 327 680 B at `0x110000`, 49 152 B at `0xf0000`                            |
| `snes.wasm`     | 42 698 264 | 40 285 384 (94.349%) | 485    | 256, together 40 199 465 B = 94.148% of the file | 2 395 205 (5.610%) | 2 097 152 B at `0x240000`, 262 144 B at `0x100000`, 32 768 B at `0x9c000` |

The "code section" and "data section" columns are the sections' own bytes; the data one is
payload plus segment headers, measured as `snes` 2 395 104 + 101, `gamegear` 378 707 + 80,
`gb` 316 488 + 111. Every walk in the script prints whether it landed on its section's end
(all three carts: it does), which is what makes the body and segment sums a measurement
rather than a parse that stopped early. No compressed figure is read off these tables, so
neither has a gzip column: every gzip number on this page is `gzip -9 -c` on the file, from
the command the sentence names. The script prints node's `zlib.gzipSync(level 9)` — a
different deflate implementation — and where its number is quoted it is labelled node's.

So the served SNES cart is **0.61% cartridge**: the `.sfc`'s 262 144 B is one data segment at
linear `0x100000` — the LoROM window the cart's own `romdev.recompile` section describes
(`referenceCore: snes9x`, `mapping: lorom`, `romSha1: 7087bf53…`, with wram/vram/cgram/oam/aram
as linear regions). The other 94.349% is wasm code, and the code section's own `name` section
says how that code is split — same run, same script:

| cart            | the recompiler's `shardN` bodies | their bytes          | a body: mean, min .. max    | named runtime (fns / bytes) |
| --------------- | -------------------------------- | -------------------- | --------------------------- | --------------------------- |
| `gb.wasm`       | 32 of 306                        | 1 486 246 (79.648%)  | 46 445, 19 371 .. 68 243    | 251 / 51 899                |
| `gamegear.wasm` | 80 of 175                        | 4 081 656 (88.457%)  | 51 021, 39 829 .. 62 012    | 92 / 144 259                |
| `snes.wasm`     | 256 of 485                       | 40 199 465 (94.148%) | 157 029, 116 946 .. 168 412 | 200 / 84 050                |

The `shardN` functions are the translated core, and the SNES's 256 of them are **94.148% of
the file** — 8× the Game Boy's shard count, at 3.4× the size per shard. So the 42.7 MB is not
one enormous function: 209 of the 256 are **exactly 160 657 B**, together 33 577 313 B, the
bulk of the file in one repeated shape. That repetition is why gzip gets 36.8× out of it —
1 158 901 B for the SNES under `gzip -9 -c`, against 42 698 264 B raw. (No transfer is
claimed: that is a local compression of these bytes, and what Pages sends is the follow-up the
CI section names. The script itself prints node's `zlib.gzipSync(level 9)`, a different deflate
implementation: 1 156 032 B for the SNES, 671 198 B for the Game Gear, 261 631 B for the Game
Boy, against 1 158 901, 574 150 and 254 486 B from `gzip -9 -c`. The gap runs both ways —
2 869 B smaller on the SNES, 7 145 B bigger on the Game Boy — and is not explained here, which
is why every compressed figure on this page names the command that produced it, and the script's
own number is labelled node's.)

The named functions are the hand-written runtime around the shards, and they are small: the
SNES's 200 of them are 84 050 B, 0.2% of the file, its three biggest being `interp` 32 044 B,
`smp_step` 21 409 B and `step` 5 970 B. The Game Gear's one body over 100 KB is its
`z80_interp` at 131 827 B, and the Game Boy's largest body is 68 243 B, so the handheld has no
body over 100 KB at all: the whole of the 23× between the SNES and Game Boy carts is
per-core, not per-container.

Where the SNES's code comes from, measured the same day: the recompiler's translated source
under `node_modules/romdevtools/src/analysis/recompile/wat/` is, per platform, `snes` 30 files
/ 5 614 504 B, `genesis` 11 / 1 259 588, `gb` 11 / 583 476, `gba` 10 / 497 226, `sms` 12 /
386 628, `nes` 8 / 212 851. The SNES's four biggest are precompiled **chip** units:
`ares-chips.json` 3 023 846 B (units `necdsp`, `armdsp`), `snes9x-chips.json` 1 173 054 B
(units `dsp`, `seta`, `st018`, `obc1`, `srtc`, `msu1`, …), `snes9x-superfx.json` 705 979 B and
`snes9x-apu.json` 152 333 B. The SNES is 9.6× the Game Boy's translated source, and the extra
is silicon the handheld carts have no equivalent of: DSP chips, Super FX, the SPC700.
`scoundrel.sfc` uses none of them — it is a plain LoROM with no chip — and the builder links
units this cart has no use for. Which units the served cart actually carries is **not
measured**: the names in the file are `shard0`…`shard255`, not unit names, no per-unit size
was taken, and the build unpacks the `.wasc` and discards it, so its SNES size is unmeasured
too. Neither is what the 2 097 152 B data segment at linear `0x240000` **is** — 8× the
cartridge image it sits next to; the block below bounds where it sits, not what it is.

What that leaves on the table, stated as the open question it is: a SNES cart that ships
only the units a LoROM needs would be smaller by some unmeasured amount. Nothing in this
repo can make that change — the units are romdev's — and no measurement here says how much
it would save, so it is a question to take upstream, not a number to quote.

The file states its own provenance and licence, and a served page has to read that part.
`romdev.recompile` is 10 863 B on the SNES (5 184 B on the Game Gear, 3 906 B on the Game Boy),
and it names the upstream and its commit, the source the code was translated from
(`romdevtools 0.156.3 (npm), src/analysis/recompile/wat/snes/`) and the licence, as an SPDX
expression with the terms in the file's own words (measured 2026-12-10, same script):

| cart            | spdx                                             | the first term, as the file writes it                                                                                    |
| --------------- | ------------------------------------------------ | ------------------------------------------------------------------------------------------------------------------------ |
| `gb.wasm`       | `GPL-2.0-only AND MIT`                           | "GPL-2.0: sharing the cart requires offering its complete corresponding source under the GPL"                            |
| `gamegear.wasm` | `LicenseRef-GenesisPlusGX AND LGPL-2.1-or-later` | "Genesis Plus GX licence: non-commercial, the cart may not be sold or used in a commercial product or activity"          |
| `snes.wasm`     | `LicenseRef-snes9x AND LGPL-2.1-or-later`        | "snes9x licence: non-commercial, the cart may not be sold or used commercially, and the licence must go with every copy" |

Each expression is the sum of two upstream entries the same section names, each with a URL and
a commit: the SNES cart is `snes9x (bus, CPU timing, DMA, PPU, SPC700, chips)`
(`github.com/libretro/snes9x`, `185488cd83…`, `LicenseRef-snes9x`) plus `snes_spc S-DSP`
(the `SPC_DSP.cpp` in snes9x, same repo and commit, `LGPL-2.1-or-later`); the Game Gear's is
Genesis Plus GX at `162c3439a6…` (`LicenseRef-GenesisPlusGX`) plus the `blip_buf` shipped in it
(LGPL); the Game Boy's is gambatte at `3262c2aa4a…` (`GPL-2.0-only`) plus the MIT `blipper`
resampler from the same repository.

Two of the three carts carry a **non-commercial** core, and the Game Boy's carries a
source-offering obligation. This page serves all three for nothing, sells nothing, and ships no
emulator in git — the shape the non-commercial term describes — and nothing here is a legal
opinion: the full texts live in romdevtools' `LICENSES/`, which was **not** read. The
consequence the file's own words force is a rule for whoever serves this: a version of the page
that charges for anything, in any form, has to drop the SNES and Game Gear carts.

The same section is the map of the linear memory, and it says the address space is not the file:
the `memory` section declares one memory of **125 pages = 8 192 000 B** for the SNES (20 pages =
1 310 720 B for the Game Boy, 31 = 2 031 616 B for the Game Gear), with no maximum — a
reservation the runtime makes, no bytes in the file — and `romdev.recompile` names 42 linear
ranges, 6 after merging, reaching `0x610000`. Its largest window with nothing named in it is
`0x9b7f1..0x600000` = 5 654 543 B, and three data segments sit wholly inside it: the 2 097 152 B
one at `0x240000`, the `.sfc` image's 262 144 B at `0x100000` and 32 768 B at `0x9c000`. Sitting
in an unnamed window is not a defect: the note maps the console's RAM regions and probe fields,
not the cartridge image, and the handhelds behave the same way (the Game Gear's 327 680 B at
`0x110000` and 49 152 B at `0xf0000` are both inside its largest unnamed window,
`0xe94f2..0x1f0000`). So the bound this pass produced on the 2 097 152 B segment is where it
sits, not what it is.

## The cart bytes are reproducible, and pinned

`build-emulators.mjs` runs the recompile in a fresh process with a fresh server, and
the bytes come back identical — twice for the Game Boy (`2eb27581…` both times), and
matching the cart this session produced by hand for the Game Gear (`473295b3…`, 20.6 s
for the whole cart). The SNES cart is the third case: the build that produced
`ff7bb5a0…` (42 698 264 B) is the one `node scripts/emulator-carts.mjs --only=snes`
measured on 2026-12-10, and `--check` reproduces that hash from the bytes on disk; the
recompile has not been run twice on the SNES target, so "the next build prints the same
SNES bytes" is a claim `--check` will make, not one this paragraph has measured. So
`cartSha256` is a real pin, not a tripwire: CI must produce those bytes. The frame hash
is pinned beside it as the behavioural one. Reading a drift is then mechanical:

| drift                           | meaning                                                                |
| ------------------------------- | ---------------------------------------------------------------------- |
| `romSha256`                     | a port was rebuilt: the ROM of record moved                            |
| `cartSha256`, not `frameSha256` | the toolchain or the recompile's options changed                       |
| `frameSha256`                   | behaviour changed — the game the browser would run is a different game |

The three cart hashes below are therefore all the ones CI will reproduce
(`node scripts/emulator-carts.mjs --check` is what says so).

| port       | ROM of record (sha256, bytes) | cart (sha256, bytes)       | pinned frame (sha256) |
| ---------- | ----------------------------- | -------------------------- | --------------------- |
| `gb`       | `bd0f4c7b1a10…` 32 768        | `734bfb5923d3…` 1 866 015  | `f04f2d8ec3ab…`       |
| `gamegear` | `1af2676e08ea…` 32 768        | `473295b3465d…` 4 614 274  | `7c3bae6d424d…`       |
| `snes`     | `ae5cb00a4f0d…` 262 144       | `ff7bb5a026e9…` 42 698 264 | `c5b9c7704821…`       |

Read from the manifest on 2026-12-10 by the same `--check` run. The SNES ROM hash is the
one `research/common-library/04-migration.md:10` records, and `SNES_SDK=v2
./snes/tools/snes.sh rom` printed it on this machine at `0713d15` (see the container
section), so the cart's pin sits on a ROM that has been built here, not on a CI-only hash
the way the two handheld pins do.

## Proof the emulated port is the port

Verified against the reference core with `frame({op:'verifyRecompile', auto:true})`:

- **Game Boy**: `VERIFIED`, 600 frames, **every frame identical**
  (`perFrameStats.exactPct: 100`), and the cart's own debug state — `roomLength 9`,
  `status 0`, `seed = frame*2654435761 + 12345` — matches the reference core's
  (`stateIdentical: true`). The alignment the tool had to find: the reference core
  settles at frame 5, the cart at frame 1 (`alignment.offsetFrames: 4`) — the port
  waits five frames for the player on the core, and the recompiled cart is one frame
  offset inside the first frame of the first mode. The tool's own note is that this is
  a _timing_ offset of the game, not an emulation difference.
- **Game Gear**: 540 frames, `framePct: 100.00` — every frame pixel-identical. The
  Game Gear core exposes no debug fields (`state: null`, `stateIdentical: null`), so
  the picture is the whole evidence there; the ROM hash in the manifest closes the
  loop back to `GAMEGEAR_TASKS.md`'s pinned `1af2676e…`.
- **SNES**, measured 2026-12-10 with `frame({op:'verifyRecompile', platform:'snes',
cart:'web/emulators/snes.wasm', reference:'snes/scoundrel.sfc', auto:true})` — the
  served cart (`ff7bb5a0…`) against the reference core on the record ROM
  (`ae5cb00a…`): `VERIFIED`, `verified: true`, `reasons: []`, and **`stateIdentical:
true`** — the cart's own debug state matches snes9x's. The alignment is
  `offset: 4`, `computedOffset: 4` from `refSettleFrames 5 − cartSettleFrames 1 −
cartWarmupFrames 0`, the same 4-frame shape the Game Boy's verification needed. The
  auto schedule sampled six frames from ref 540 to ref 3600 (cart 544…3604) and every
  one reports `exactPct: 100`, `exactPx 57 344` of `totalPx 57 344`, `mismatchedPx: 0`;
  every memory region compared at those frames reports `differ: 0` — `wram` 131 072 B,
  `vram` 65 536 B, `cgram` 512 B, `oam` 544 B, `aram` 65 536 B. The tool also ran its must-fail controls at ref 3600 — the
  cart's VRAM zeroed, and the reference driven with the wrong input — and wrote both
  frames; this paragraph did not read their verdict fields, so they are evidence the
  schedule included them, not a number claimed here. The evidence PNGs of that
  run are in `/tmp/romdev-verify/snes/`; the earlier run's are kept in
  `/tmp/opencode/verify-snes/`. What this did **not** measure: audio. The run's probe
  reports SPC700 samples generated (`nspc 2 066 279`, `nsamples 290 476` at ref 540 —
  the tool does not say which side of the comparison that probe is read from), while the
  served cart's own audio ring measures `peakSample: 0`, so a silent cart is not an
  unemulated APU. That is the same gap the sound section records for the other two
  ports, and it is not measured further here.

The manifest carries those hashes as pins, and `--check` is the acceptance test: it
fails when a cart no longer matches them, when it needs an import, when it asks for a
GPU, or when it draws nothing in 600 frames.

## One page, three different pads

A mask is 12 bits and the same 12 bits go into every cart, so the tempting design is one
key table. Measured, it is wrong: **the two face bits are the opposite way round on the
two handheld cores**, one bit the Game Boy answers is one the Game Gear does not have, and
on the SNES the bit the header calls X is a bit the cartridge does not answer at all,
while the bit it calls Y is the button the screen names X.

`scripts/pad_probe.mjs` is the measurement. It drives the carts through the page's own
host (`openCart` in `src/ui/emulator/host.ts`, so `npm run build` first), never through a
core romdev loads, because the question is what a player of this page does. Each run presses
START at the title, plays to frame 120, and holds one bit for three frames at frame 90;
the control is the identical run with no bit held. Both runs re-instantiate the cart, so
they are at the same frame of the same room — the only comparison that can work, since
the screen animates itself (the cursor blinks, the cards deal over several frames). What is
read is the count of pixels whose red byte differs from the control, grouped by screen row.
Twelve bits per cart (`WC_BTN_A` through `WC_BTN_RIGHT`, including the `x`/`y`/`l`/`r` the
handhelds had not been driven with) and one control per cart, so 36 runs. The handheld rows
are the 2026-12-09 record and reproduce byte for byte on 2026-12-10; every `snes` row and
the four bits the handhelds had never been given are from 2026-12-10, against
`web/emulators/gb.wasm` `734bfb59…` (1 866 015 B), `web/emulators/gamegear.wasm`
`473295b3…` (4 614 274 B) and `web/emulators/snes.wasm` `ff7bb5a0…` (42 698 264 B):

| bit          | Game Boy                                                                                                                                                                                                         | Game Gear                                                                                                                                                                                                                   | SNES                                                                                                                                                                                                                                                                                                                                                                                                                             |
| ------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `1 << 0`     | its B: **avoids**. 829 bytes at rows 16..22, 48..54, 56..71, 96..102, 104..110; the card prints `THE ROOM WINS FAST`, and **0 bytes** below the framebuffer go 20 → 17                                           | its B1: **engages**. 1 496 bytes at rows 24..30, 64..103, 112..118, 120..126, 128..134; `ENGAGED: 5H 7S HITS YOU FOR 3`, health 20/20 → 17/20, **5 bytes** going 20 → 17 (`0xc088`, `0xc16a`, `0xd1ce`, `0xd1eb`, `0xdb00`) | its **B: avoids**. 13 479 bytes at rows 34, 36..91, 93, 111..118, 135..141, 183..190, 199..206 — the card band, the cursor box, text row 23 and the message row. Read out of the cart's own RAM: `ui_message` prints **`YOU SLIPPED PAST THE ROOM`** and `player.health` (linear `0x2000`) stays 20                                                                                                                              |
| `1 << 1`     | its A: **engages**. 1 272 bytes at rows 0..6, 40..79, 88..94, 96..102, 104..110 **and 5 bytes** go 20 → 17 below the framebuffer (`0xc074`, `0xc156`, `0x19175`, `0x1921f`, `0x19800`) — health paid to the room | its B2: **avoids**. 1 061 bytes at rows 40..46, 72..78, 80..95, 120..126, 128..134, and **0 bytes** go 20 → 17                                                                                                              | its **A: engages**. 11 979 bytes at rows 8..13, 34, 36..91, 93, 111..125, 135..141, 199..206 — rows 8..13 are its `HEALTH`/`DECK` line. Read out of the cart's own RAM: `ui_message` prints **`THE 3S HITS YOU FOR 3`**, `player.health` goes **20 → 17** and the room's length **4 → 3**                                                                                                                                        |
| `1 << 2`     | **0 bytes**                                                                                                                                                                                                      | **0 bytes**                                                                                                                                                                                                                 | **0 bytes** — `wasmcart.h` names this `WC_BTN_X`, and the page binds no key to it: the bit `wasmcart.h` names `WC_BTN_X`, and the page binds no key to it: `handle_input` (`snes/src/ui/snes/ui.c:508-542`) reads `KEY_START`, `KEY_LEFT` plus `KEY_UP`, `KEY_RIGHT` plus `KEY_DOWN`, `KEY_A`, `KEY_X` and `KEY_B` and nothing else, so `KEY_Y`, `KEY_L`, `KEY_R` and `KEY_SELECT` have no reader in the port and measure 0 here |
| `1 << 3`     | **0 bytes**                                                                                                                                                                                                      | **0 bytes**                                                                                                                                                                                                                 | the screen's **X**: fights with the equipped weapon. 13 684 bytes at rows 34, 36..91, 93, 199..206 — the card band and the message row. `wasmcart.h` calls the bit `WC_BTN_Y`; the help row is `ui.c:362` `X FIGHT WITH WEAPON: %d DAMAGE` (that run did not print it: it needs the cursor on a usable monster)                                                                                                                  |
| `1 << 4`/`5` | **0 bytes** each                                                                                                                                                                                                 | **0 bytes** each                                                                                                                                                                                                            | **0 bytes** each — the SNES's L and R answer nothing                                                                                                                                                                                                                                                                                                                                                                             |
| `1 << 6`     | START: deals a game at the title; held mid-room it moves 0 bytes                                                                                                                                                 | same                                                                                                                                                                                                                        | START, and it is **live mid-room**: 13 333 bytes at rows 34, 36..91, 93, 111..118, 135..141, because `handle_input` calls `new_game()` on it at any time, so a new hand is dealt into the same screenshot window                                                                                                                                                                                                                 |
| `1 << 7`     | its SELECT: 230 bytes at rows 80..86, printing `FIGHT WITH WEAPON`                                                                                                                                               | **0 bytes** — no row of the frame moves                                                                                                                                                                                     | **0 bytes** — SELECT moves nothing, so the page promises it to no one                                                                                                                                                                                                                                                                                                                                                            |
| `1 << 8`     | the cursor box: 224 bytes at rows 40..47 and 72..79                                                                                                                                                              | its weapon switch: 228 bytes at rows 104..110                                                                                                                                                                               | cursor −1: 12 503 bytes at rows 34, 36..91, 93, 96..111, 121..125, 136..138 — byte-identical to `1 << 10`                                                                                                                                                                                                                                                                                                                        |
| `1 << 9`     | the cursor box: 224 bytes, as `1 << 8`                                                                                                                                                                           | **0 bytes**                                                                                                                                                                                                                 | cursor +1: 12 699 bytes at rows 34, 36..91, 93, 96..111, 121..125, 135..141 — byte-identical to `1 << 11`                                                                                                                                                                                                                                                                                                                        |
| `1 << 10/11` | the cursor box: 224 bytes                                                                                                                                                                                        | the cursor box: 224 bytes at rows 65..72 and 97..104                                                                                                                                                                        | cursor −1 / +1, the same two counts as `1 << 8` / `1 << 9`                                                                                                                                                                                                                                                                                                                                                                       |

The face bits are read as what the cartridge **does**, not as what a row list looks like,
and the difference is the bug this section used to carry. Measured as above, the SNES's
`1 << 1` moves 11 979 bytes and `1 << 0` moves 13 479, and the first version of these rows
read the bigger count as the bigger action — engage — and printed a key hint with the pair
the other way round. It is backwards, and a player found it before the probe did: on the
page `x` engaged the card beside a line saying `x is B and avoids`. The rows cannot tell an
engage from an avoid, because both answers print on the same text row (rows 199..206 in
both lists) and the rest of each list is the card band the room redraws either way.

So the probe reads the cartridge, not the picture. The SNES run's own linear memory is
read through the page's host (`Cart.memory()` in `src/ui/emulator/host.ts`, read by the
probe and never by the page), at the addresses `snes/scoundrel.luna.sym` names:
`7e:2054` is `ui_message`, `7e:2000` is `ui_game` — so byte 0 is `player.health`, byte 16 is
the room's first card, byte 20 its length — and `7e:204c` is `ui_cursor`. The guard that
makes those numbers mean something is read first: the run is on the room screen
(`ui_screen` 1), health 20, the weapon row begins `WEAPON: `, and the control's message row
is empty, so any message in a pressed run is that key's doing. Measured, `1 << 0` prints
`YOU SLIPPED PAST THE ROOM` with health 20 and `1 << 1` prints `THE 3S HITS YOU FOR 3` with
health 17 — the engage is `1 << 1`, the Game Boy's polarity, not the Game Gear's.

The handhelds have no runtime text in RAM to read: what the probe finds where their strings
live (`0x42d94` on the Game Boy, `0xf39d1` on the Game Gear) is the compiled literals,
identical in every run. Their face bits are therefore read as the engine's own number — a
scan of the bytes below the framebuffer for `20 → 17`, which is health being paid to the
room. The Game Boy pays 5 bytes on `1 << 1` and none on `1 << 0`; the Game Gear pays 5 bytes
on `1 << 0` and none on `1 << 1`. That scan is reported and not asserted on the SNES,
because on the SNES it is weak: an avoid run turns up one byte at `0x78600` and an engage
run three, `0x2000` among them. A byte that goes 20 → 17 is a signal, not a proof; the
cartridge's own sentence is the proof.

The Game Boy's four arrows are byte-for-byte the same because its `handle_input` reads
UP with LEFT and DOWN with RIGHT; the Game Gear reads only LEFT and RIGHT, so only
those two move its cursor, UP is its weapon switch (`gamegear/src/ui/gg/play.c` reads
`PAD_UP`) and DOWN is dead. The SNES reads both pairs, in the same shape as the Game Boy
(`KEY_LEFT`/`KEY_UP` share the −1 branch, `KEY_RIGHT`/`KEY_DOWN` the +1 branch), which is
why `1 << 8` and `1 << 10` are byte-identical and `1 << 9` and `1 << 11` are byte-identical
— and why the two pairs are **not** identical to each other (12 503 against 12 699):
−1 and +1 leave the cursor on different cards. The SNES's every-live-bit 12–13 k counts
are not a 13 k pixel effect of one keypress: a state change redraws the whole card band
(rows 34, 36..91, 93 of 224), so the band is in every row list. The Game Gear's rows sit
about 24 px lower than the Game Boy's because its layout does. Nothing in a header predicts any of this —
`wasmcart.h` names bit 0 `WC_BTN_A`, `gb/gb_shim.h` names A `0x01`, and
`gamegear/src/ui/gg/gg_shim.h` names B1 `0x10` — each core re-maps the mask into its own
device's button order, and those orders differ. So `src/ui/emulator/pads.ts` holds one
table per port, and the key hint the page shows is per-port too: `z` engages on one
cartridge and avoids on the other, a line promising SELECT to a Game Gear player promises
a button that hardware has not got, and on the SNES the weapon key is `c` because the bit
the header calls X moves 0 bytes while the bit it calls Y is the one the screen calls X.
`1 << 2`, `1 << 4`, `1 << 5` and `1 << 7` are bound on no port, which is the point: the
hint promises no button the cartridge does not answer. The wording comes from the
cartridges' own help rows (`gb/src/ui/gb/screen.c:575` `A ENGAGE  B AVOID`, `SEL WEAPON`;
`gamegear/src/ui/gg/screen.c:631` `B1 ENGAGE  B2 AVOID`, `UP WEAPON`;
`snes/src/ui/snes/ui.c:366` `A ENGAGE   B AVOID   START NEW`, `:362` `X FIGHT WITH
WEAPON: %d DAMAGE`), the only names for those actions both the screen and the page use.

The START frame is measured per port the same way for all three: step a title-screen run
one frame at a time and take the first frame whose picture differs. That sweep gives 8 for
the Game Boy (the record's number, so the method reproduces the record), 24 for the Game
Gear and **7** for the SNES, measured 2026-12-10. The seed is the LCG's state at the frame
START lands on, so the count is part of the measurement, not tuning. What the gate can see
of it, measured the same day by reversing it: `START_AT.snes` set five frames late (7 → 12) fails with 8 drifting rows, because every run is then dealt a different hand at a
different frame; set one frame late (7 → 8) it passes, because the control holds START too
and a deal one frame on is the same hand at the same distance from frame 120. So `--check`
pins this count to a few frames and no further — a table of differences between two runs
cancels a shift both runs share, and the exact frame belongs to the sweep, not to the gate.

The Game Boy's SELECT has no key beside the letter row that a real keyboard has free,
so it is bound to **right Shift** and the hint says "right Shift" rather than "Shift":
`KeyboardEvent.key` spells both Shifts `Shift`, so `padKey` takes the side from
`code`/`location` and answers a left Shift as a name no port binds. A Shift the browser
will not say the side of (a phone's on-screen keyboard has one) is accepted, since
refusing it would make the weapon toggle unreachable on the devices with no other way
to reach it.

Two things make a SNES run readable at all, both measured 2026-12-10 on the served cart:
two control runs with no bit held are **byte-identical over 120 frames**, so the cart is
deterministic under the page's host and a pressed-vs-control diff is signal; and `1 << 8`
first differs from the control at frame 91, one frame after the hold begins, with 37 509
RGBA bytes moved by frame 120 — the effect is the press, not the clock.

What this did **not** measure: any sound (see the section below), and the browser's own key
events, which are unit-tested against `padKey` rather than driven in a browser. The SNES
messages were read out of the cart's RAM, not off a screen: there is no OCR here, and the row
lists were mapped to panel rows by reading `snes/src/ui/snes/ui.c`. The weapon's damage row
(`X FIGHT WITH WEAPON: %d DAMAGE`) was never printed in any run, because no run put the cursor
on a usable monster — `1 << 3` printed `THAT WEAPON IS TOO WORN OUT` in the control room, and
that is the sentence the `c` promise is checked against. The handheld face bits are not read
as text at all, for the reason above; no handheld run prints a sentence the probe can see. The
Game Boy's and Game Gear's pixel rows are the 2026-12-09 record (reproduced byte for byte on
2026-12-10) and their health-drop scans are from 2026-12-10 — a scan is reported, not asserted.
Every key in `src/ui/emulator/pads.ts` is a four-tuple now — key, bit, **the promise the page
makes**, and the console's own word for that button: `['z', 1 << 1, 'engages', 'A']`.
`keysHint` builds the sentence the player reads out of those promises, so the line and the
bits are the same data and the line cannot be right while the bits under it are wrong. The
three lines, measured 2026-12-10 by printing `keysHint(port)` out of `dist/` after
`npm run build` (the page calls the same function; there is no hint string in the source):

- `x engages (A), z avoids (B), right Shift toggles the weapon line (SELECT), left and up move
the cursor left, right and down move the cursor right, Enter starts a new game at the title
(START).`
- `z engages (B1), x avoids (B2), up switches the weapon (UP), left moves the cursor left,
right moves the cursor right, Enter starts a new game at the title (START).`
- `z engages (A), x avoids (B), c fights with the weapon (X), left and up move the cursor left,
right and down move the cursor right, Enter starts a new game mid-room too (START).`

The words in parentheses are the cartridges' help rows, not the page's invention, and the
SNES's Enter says "mid-room too" because the measurement says so: its room went
`81430483 → 88418240` on a mid-room START, where the handhelds moved 0 bytes there, so their
hint says "at the title" and the gate has no rule for that promise — the probe drives the carts
mid-room, and a promise it cannot see the cart keep is reported as unchecked.

`node --max-old-space-size=12288 scripts/pad_probe.mjs --check` is the gate: it fails when a
bit moves a different part of the screen than the record in that file says, when a served cart
has no record at all, when the cart on disk is not the bytes `web/emulators/manifest.json`
pins, and — the new half — when the cartridge prints something other than what a bound key
promises. It reads the promises out of `dist/`, so a key with no promise, a promise nothing is
measured against, and a promise the cart refuses all fail the run by key name. Passing,
measured 2026-12-10:

```
CHECK OK: 36 bit runs against the control on 3 pinned carts match the record, and every bound
key's promise was held by the cartridge; 16 of the bits move no byte of the frame at all,
which is why those keys are not bound on that port.
```

Its teeth, measured the same day on this tree by reversing the fix: the SNES's `z`/`x`
promises swapped in `pads.ts` — bits untouched, so the keymap and the page's behaviour are
identical — exits 1 with 2 problems naming the key and what the cartridge said:

```
snes z (1<<1) promises "avoids", and the cartridge says message "THE 3S HITS YOU FOR 3", cursor 0, health 17, room 43048383 (the control: message "", cursor 0, health 20, room 81430483)
snes x (1<<0) promises "engages", and the cartridge says message "YOU SLIPPED PAST THE ROOM", cursor 0, health 20, room 44c88482 (the control: message "", cursor 0, health 20, room 81430483)
```

The old gate could not see that failure at all: it compared pixels, and both bits' pixel
counts stayed exactly the record's. One pixel of a lie about the SNES's weapon bit
(13 684 → 13 683) exits 1 naming `snes y: measured 13 684 bytes rows […], the record says
13683 rows […]`, and `START_AT.snes` 7 → 12 exits 1 with 8 problems.
`node scripts/pad_probe.mjs` without `--check` is the same run with no verdict, and the gate
needs `npm run build` first, because the promises it checks are the ones the page ships. The
frame counts (`START_AT`, `HOLD_AT`, `TOTAL`) are part of the measurement, not tuning: the
seed is the LCG's state at the frame START lands on, so a different count is a different room
and different numbers.

## The frame a browser draws is sized for the screen

A page that shows a 160x144 frame 512 CSS px wide is showing it at 3.2x, and
`image-rendering: pixelated` cannot split a pixel: some cart pixels come out 3 CSS
px wide and some 4. `git show 886bb40:web/styles.css` is the artifact for that —
`.emulator-frame` set a width and no height, and a canvas element has an intrinsic
size from its bitmap, so a width with no height keeps the frame's ratio and the
width was the only ceiling: `min(100%, 32rem)` is 512 px for both served frames,
3.2x for the Game Boy's 160x144 and 2x for the Game Gear's 256x192, and inside
`main` (46rem less 12px of padding on each side, 712 px of content) nothing
wider was reachable however large the display was. "Too small on a desktop" and
"not a whole number of pixels" are the same rule, so the fix is the same rule:
the scale is a number the page decides, and it is always whole.

- `src/ui/web/scale.ts` is the arithmetic and the storage. The default is `fit`:
  the largest whole multiple the room takes. A size the player asks for is kept
  under `scoundrel.scale.v1`, versioned like the save's and the leaderboard's,
  and read back as `fit` unless it is a whole number between 1 and `MAX_SCALE`.
- `roomLeft` in `src/ui/web/index.ts` measures the room from the live page: `main`'s
  padding and the gap between its children, the log's own height — a port writes
  its lines there, so a frame that filled the screen would push them off it —
  and the sticky menu bar, which is how the player reaches the button that puts
  a cartridge away. Width is the viewport, and nothing is subtracted from it,
  because `body.emulator .emulator-frame` lets a frame out of the 46rem column
  up to `100vw` and the column is centred, so a wider frame overflows it
  symmetrically and stays on the page. The frame's own box is never read: it is
  what these numbers decide, so reading it would let the page shrink the room
  towards nothing, frame by frame.
- `applyFrameSize` writes `--frame-w`/`--frame-h`, each a whole multiple of the
  pixels the cart reported (`cart.width`, `cart.height` — not the manifest's
  `screen` numbers), and the stylesheet only reads them:
  `min(100vw, var(--frame-w, 32rem))`. The `32rem` is the fallback for a page
  whose script did not run, and it is the number the old rule made the ceiling.
- While a cartridge runs, `-` walks the frame down one multiple, `=` walks it up,
  `0` hands the size back to the screen; those three are bound for no cartridge
  on either port, which the test checks against `bitFor` and `boundKeys`, because
  a key that were both would send a button bit to the cart every time the player
  resized the frame. A held key repeats, and only the first repeat is answered —
  the pads take a repeat as one press of a button by design, so that guard
  exists only here. `MAX_SCALE = 6` is a ceiling the page imposes on itself, not
  a measurement: it stops a 160x144 frame running past 960x864 on a large display.
- The page says what it drew: `Frame: 5x (800x720 px): the largest this screen
takes.` and, when the player asked for more than the room takes,
  `Frame: 5x (800x720 px): the most this screen takes, you asked for 6x.` That
  sentence is part of the room itself — its height is one of the numbers
  `roomLeft` measures — so the page puts a line in the log first, measures the
  room with it there, and fills the line in from the same measurement that sizes
  the frame: one call answers both, so the numbers a player reads cannot describe
  a page other than the one they are looking at. Resizing the window re-measures
  and rewrites that same line, rather than adding one per `resize` event, and
  writing it at the title screen is what tells a first-time player that the frame
  is as large as this screen takes and which keys change it.

The arithmetic can be asked directly about a room. The compiled module, given the frames
the on-disk manifest describes — 160x144 for gb, 256x192 for gamegear, 256x224 for snes —
and three named rooms:

```console
$ node --input-type=module -e '
  const { sizeLine } = await import("./dist/ui/web/scale.js");
  const { readFile } = await import("node:fs/promises");
  const m = JSON.parse(await readFile("web/emulators/manifest.json", "utf8"));
  const rooms = {
    "366x520": { width: 366, height: 520 },
    "1416x800": { width: 1416, height: 800 },
    "776x476": { width: 776, height: 476 },
  };
  for (const e of m.served) {
    const frame = { width: e.screen.width, height: e.screen.height };
    for (const [name, room] of Object.entries(rooms)) {
      console.log(e.port, name, sizeLine(frame, room, "fit"));
    }
  }'
gb 366x520 2x (320x288 px): the largest this screen takes
gb 1416x800 5x (800x720 px): the largest this screen takes
gb 776x476 3x (480x432 px): the largest this screen takes
gamegear 366x520 1x (256x192 px): the largest this screen takes
gamegear 1416x800 4x (1024x768 px): the largest this screen takes
gamegear 776x476 2x (512x384 px): the largest this screen takes
snes 366x520 1x (256x224 px): the largest this screen takes
snes 1416x800 3x (768x672 px): the largest this screen takes
snes 776x476 2x (512x448 px): the largest this screen takes
```

(the last three lines added on 2026-12-10, the same command, with the SNES entry in the
manifest: the 256x224 frame takes 1x on a phone — a second copy of 256 does not fit
across 366 — and 3x, not 4x, on a 1440-wide desktop, because 224 into 800 is 3.57 and
the height binds before the width does.)

and `tests/web-scale.test.ts` asserts those same answers, reads its frame sizes out of
that manifest rather than writing them here — the test fails if the manifest ever names
another frame — and sweeps a grid of rooms from 120x100 to 2400x1400, stepping 47 and
53, checking every answer is whole, at least 1x, never above the ceiling, and when it
is above 1x actually fits the room it was chosen for. Measured 2026-12-10:

| room                                           | Game Boy 160x144 | Game Gear 256x192                                                             | SNES 256x224                                                         |
| ---------------------------------------------- | ---------------- | ----------------------------------------------------------------------------- | -------------------------------------------------------------------- |
| 366x520 (a 390-wide phone's content width)     | 2x, 320x288      | 1x, 256x192 — no second copy of 256 fits across 366                           | 1x, 256x224 — the same 256, and 224 into 520 is 2.32, so width binds |
| 776x476                                        | 3x, 480x432      | 2x, 512x384                                                                   | 2x, 512x448 — height binds (476/224 = 2.12)                          |
| 1416x800 (a 1440-wide desktop's content width) | 5x, 800x720      | 4x, 1024x768 — height is what binds both                                      | 3x, 768x672 — height again (800/224 = 3.57)                          |
| 120x90                                         | 1x               | 1x — a frame too big for the room is drawn too big, rather than at a fraction | 1x, 256x224, for the same reason                                     |
| 3000x2000                                      | 6x, the ceiling  | 6x, the ceiling                                                               | 6x, the ceiling, 1536x1344                                           |

The three widths are viewports less `main`'s gutters — 366 is 390 (a phone) less 12px
of padding on each side, 1416 is 1440, 776 is 800 — derived from the
`padding: 12px 12px 16px` rule in `web/styles.css`; the test asserts that rule is still
spelled that way, so the derivation stops being true rather than going quiet if the
page's gutters move. The heights are not derived from anything: 520, 800 and 476 are
numbers the test and this command were given, standing in for what a viewport would
leave after the log and the menu bar, which only a running page can measure.

What this did **not** measure: no display and no live page. This repo has no browser
or DOM harness — its devDependencies name no jsdom, no puppeteer, no playwright —
so `roomLeft` has never run against a real `getComputedStyle`, and the sentence "the
served page would draw 5x at 1440x900" rests on this module plus a reading of
`web/styles.css` and the paragraph above, not on a render. Whether the pixels arrive
square at a `devicePixelRatio` above 1 is unmeasured too — a DPR of 1.5 turns one cart
pixel into one and a half device pixels, which `image-rendering` cannot help, and
nothing here reads that ratio. And nothing here measured sound, which the next
section says the browser does not have at all.

The gate is `tests/web-scale.test.ts`, which runs inside `npm run check`: 237
Vitest tests in 15 files, 21 of them this file, measured 2026-12-10. The SNES frame
entered that file as data, not as new tests: it reads its three served frames out of
the manifest, so the pinned 256x224 entry added 1x/2x/3x to the existing answers
(the file's test count is 21 before and after, measured on both sides of the change).
Each part of
the change was reversed and the gate run again, which is how it is known to have
teeth: `width: min(100%, 32rem)` restored → 1 test fails; the `body.emulator`
width rule deleted → 1; `readScale` answering `1` where no size is stored → 2;
the ceiling dropped from `largestFitting` → 2; `'=': 'larger'` removed from
`sizeKeys` → 2; the frame's size written as a literal 160x144 instead of read
from `cart.width`/`cart.height` → 1; the line the page reports the size in
replaced by a bare sizing call, so the numbers come from another measurement →

1. No cartridge byte moves in this change, so no cart hash moves with it.

## What the browser cannot do yet: sound

Measured on all three carts with a scripted playthrough that _does_ reach the ports'
`sfx_play()` (START, then card moves): the audio ring is filled every frame — 136 177,
182 515 and 132 524 stereo frames across 248 frames of the script, at
`audioSampleRate` 32 768, 44 100 and 32 040 — and every sample in it is zero
(`peakSample: 0`, measured again 2026-12-10 with the SNES cart added). The page can read
a cursor that moves and a buffer that is silent; the honest reading is silent, and the
manifest says so for all three with `hasAudio: false`.

The three ports get there by different routes, and only one of them is the recompile:

- **SNES**: the silence is not in the cart. The port has no sound code at all —
  `grep -rn "sfx\|SFX\|sound_play\|spc700\|SPC700\|dsp" snes/src snes/Makefile
snes/hdr.asm` prints **nothing**, and `snes/src` is two files (`ui/snes/main.c`,
  `ui/snes/ui.c`), so there is no `sfx_play()` for a cart to lose. The SNES cart is
  therefore silent for a reason the other two are not, and the fix is a port-side one
  (an SPC700 driver), not a recompile-side one. The `verifyRecompile` probe's
  `nspc`/`nsamples` counts above say the core is generating samples; nothing in the
  ROM asks it to.

- **Game Gear**: the ROM's own sound works. Driven through the reference core,
  `audioDebug({op:'inspect', chip:'psg'})` traces real tones — 152, 111, 218.5 Hz
  with attenuations, 12 transitions across a scripted sequence of moves. So the
  silence is inside the recompiled cart's audio path, not in the port. Worth a
  follow-up; see the PSG/sound-test contract in romdev's recompile guide.
- **Game Boy**: measured, and the first guess was wrong. `sound_init()`'s writes do
  land: after a driven run, `audioDebug({op:'inspect', chip:'gb'})` reads back
  `masterVolume {left: 7, right: 7}` and `panning: 0xff`, which are exactly the `NR50=0x77`
  and `NR51=0xFF` that `gb/gb_runtime.c:286` writes, so `$FF1E`/`$FF1F`/`$FF26` are the
  right registers and this port is not talking to the wrong silicon. What does not happen
  is the note: a 120-frame record with `right`/`left` pressed (which the UI answers with
  `sfx_play(SFX_MOVE)` → `sound_play_tone(2, 2041, 2)`) and the same 120 frames with no
  input at all come back byte-identical — `peak: 15`, `rms: 1` in both, which is the APU's
  idle buzz, and `audioDebug` shows every channel at `volume: 0` with `lengthEnable: false`
  before and after. No per-byte write lands on `$FF10`-`$FF19` in 600 driven frames either.
  So `sfx_play()` is either not reached in the ROM or its writes go somewhere the core does
  not read; the mock suite counts the calls (`mock_sfx_count()`) and so cannot see it. Unresolved
  on purpose: see the follow-up, which names the measurement that would settle it.

Per the decision this work follows, **the UI says nothing about audio**: the menu
offers the emulated port, and it happens to be silent. This section is where that
gap is recorded, and the follow-up is a port-side task (Game Boy, and SNES, which has
no sound code to lose), and a recompile-side one (Game Gear), not a web-side one.

## The SNES ROM comes from a container, and CI has one

`snes/` has no ROM of record on disk: `snes/.gitignore` ignores `*.sfc`, and the port's
C compiles only under **816-tcc**, the 65816 compiler that ships inside PVSnesLib. romdev
has no 65816 C compiler at all — `platform({op:'toolchains'})` lists `asar` for SNES, an
assembler, and that is the whole of it. So the question is only: where do the ROM bytes
come from? The answer is the deploy workflow, which now does what `snes/README.md`'s
"Building" section tells a person to do:

```sh
curl -sSL -o pvsneslib.zip .../pvsneslib_480_64b_linux_release.zip
echo '2ff760177c05fb1cf9f7eb33f5d430ff…  pvsneslib.zip' | sha256sum -c -   # the recorded hash
unzip -q pvsneslib.zip -d "$HOME/pvsneslib"
./snes/tools/snes.sh toolchain   # the port's own Containerfile (Arch + make + gcc)
./snes/tools/snes.sh rom         # scoundrel.sfc, in that image
```

GitHub's runner is a modern x86-64, and the SDK's shipped binaries claim a CPU above this
machine's. Measured here, in a container, so this is not a missing image
(`localhost/scoundrel-toolchain` is built locally):

```console
$ podman run --rm -v ~/pvsneslib/pvsneslib:/opt/pvsneslib:Z archlinux \
    /opt/pvsneslib/devkitsnes/bin/816-tcc --version
/opt/pvsneslib/devkitsnes/bin/816-tcc: CPU ISA level is lower than required
$ readelf -nW devkitsnes/bin/wlalink | grep x86
x86 ISA needed: x86-64-baseline, x86-64-v2, x86-64-v3
```

The host CPU is an i7-3615QM — `sse4_2` and `avx`, no `avx2`, i.e. the x86-64-v2 baseline —
and that binary is built for a higher ISA level, so no container on this machine runs it.
`readelf -nW` names the claim: `x86 ISA needed: x86-64-baseline, x86-64-v2, x86-64-v3` on all
four `devkitsnes/bin` binaries, and `devkitsnes/tools/816-opt` gets further before dying of
SIGILL (exit 132) in the middle of the link.

**A machine below v3 can still build the port, from the SDK's own sources.** Measured
2026-12-10: `./snes/tools/snes.sh sdk` clones the pinned tags (tcc `ed114611`, wla-dx
`91c52b1f`, 4.8.0) and compiles the SDK in the same container at `CC="gcc -march=x86-64-v2"`,
which is a floor: the result runs on v2, v3 and v4. It is not a second compiler chain — the ROM
still comes from `816-tcc`, wla and wlalink, only built here — and it **reproduces the record**:
`SNES_SDK=v2 ./snes/tools/snes.sh rom` builds 262 144 B at sha256 `ae5cb00a4f0d8f54c5156aab8d3fe6378ffc2eb9a88216840d8117e2de004dba`,
the CI record's hash at the same commit `0713d15` and the same length, so the cart bytes do not
depend on the SDK's ISA level. The library says why: the built SDK's `crt0_snes.obj`, `libm.obj`
and `libtcc.obj` are byte-identical to the release zip's in all four ROM modes, and only
`libc.obj` differs (`cfc73037…` against the zip's `28df55b4…`), in content the link does not keep.
The first v2 cart, `2608d904…`, was a build defect — `make -j8` on the SDK's 65816 stage races on
`comp_defs.asm`, the SDK's `;`-chained top-level recipe reports success, and the four modes end up
sharing one `crt0_snes.obj`, so three of them run another mode's driver. Retired.

Replayed through `luna mcp` against the five manifests on the record-exact cart, with the schedule
offset measured as **one** loop step (a four-point sweep: 13 of 13 `death` value pins and its
pinned `fbhash` at offset 1, 5 of 13 at offset 2), all five pass — the pinned `fbhash` of `boot`
and of `death`, every value, sprite, message and PPU pin, `unsafe_writes = 0` over 26 816–30 912
DMA→VRAM bytes per schedule, and the `avoid` vblank bound at 2 048 bytes from the first drawn
frame. `snes/README.md` "The five manifests, replayed over MCP" has the numbers. The
build itself is 70 s, exit 0, and `SNES_TASKS.md` Phase 10 is the record of it, including
the two shapes of that build that report success and produce a broken SDK, and the checks
that fail on both.

`build-emulators.mjs` has the SNES target and **skips it with a line saying so** wherever
the ROM is missing — a target whose ROM is absent is not an error, because this is the
normal case for a machine that has not run the container. The manifest's SNES entry was
authored by hand (`port`, `label`, `rom`, and the `romSha256`/`romBytes` recorded in
`research/common-library/04-migration.md:10` — `ae5cb00a…`, 262 144 B) with no measured
fields, which is a stub: the gate reports it, the page does not offer it. `--manifest`
filled the measured fields on the run that built the cart on 2026-12-10, and that is what
the menu now reads: `abiVersion 4`, 30 exports, 0 imports, `missing: []`,
`screen {width: 256, height: 224}`, `audioSampleRate 32 040`, `peakSample 0`,
`trapped: 0`, `firstOutputFrame 9`, `nonBlack 57 344`, 28 colours, `msPerFrame 8.593`,
and `frameSha256` equal to the `shippedFrameSha256` the page host draws.

The gate therefore distinguishes four states, and only two of them are failures. Checked
locally by staging a stub (a 38-byte `snes/scoundrel.sfc`, a cart copied to
`web/emulators/snes.wasm`, `--only=snes` at each step):

| state                                              | `--check` says                                      | exit |
| -------------------------------------------------- | --------------------------------------------------- | ---- |
| pinned cart, matches                               | `CHECK OK: 3 cart(s) match their pin, …`            | 0    |
| declared port, ROM not on disk                     | `NOT BUILT ON THIS MACHINE: snes: no ROM of record` | 0    |
| authored stub, ROM here, its hash matches, no pin  | `AWAITING ITS FIRST PIN: snes: …`                   | 0    |
| stub's authored `romSha256` does not match the ROM | `PIN DRIFT: snes.romSha256 (pinned "ae5cb00a…", …)` | 1    |
| cart on disk, no manifest entry at all             | `CARTS NOT HOSTABLE: … the page cannot offer it`    | 1    |

The first row is today's live answer (measured 2026-12-10, `npm run emulators:check`);
the stub rows were measured by staging a stub, and the stub path stays open for a port
CI builds and nobody has pinned. A stub is a promise about a ROM, never a promise to the
page: `web-page.test.ts` asserts that `served` is exactly the declared ports with a
`cartSha256`, and that a stub is not in it.

Whether this port's cart is hostable is answered, not predicted: the line above
(`CHECK OK: 3 cart(s) match their pin, and the page host draws the pinned frame`) is the
page's own host instantiating the served bytes, and the `verifyRecompile` bullet above is
the same cart against snes9x. One figure that used to sit in this section is a doc defect,
and is retired here: this section quoted "`snes/MENTAL_MODEL.md:205`" for 814 464 B of wasm
and 140 356 B of `.wasc`. That file does not exist in this tree — `ls snes/MENTAL_MODEL.md`
says "No such file or directory", and `git log --all -- '*MENTAL_MODEL.md'` names only the
Game Boy's and the Game Gear's — so the two numbers named no artifact, and the cart
measured on 2026-12-10 is 42 698 264 B, 52× the quoted figure. They are deleted rather than
corrected, because there is nothing to correct them to: no build of this ROM has produced
them. The same sentence's claim that the port's hand-written 65816 lives at
`snes/src/engine/*.s` is also stale — `snes/src` is two `.c` files, and the hand-written
assembly is `snes/hdr.asm`, `snes/cards_data.asm` and `snes/dungeon_data.asm`. What that
recompile does with those bytes — compiled to wasm, or run through the cart's interpreter,
which is what romdev documents for code that is not in the ROM image — is **not measured
here**; the verified pixels are what is claimed.

## How this runs in CI

`.github/workflows/deploy-pages.yaml` builds the SNES ROM in the port's container
(above), then runs `node scripts/build-emulators.mjs` before assembling `_site`, so Pages
gets `web/emulators/*.wasm` built from the same ROM of record the ports test, using the
`romdevtools` the root `package.json` devDependencies pin — no `npx` and no network toolchain
in the runner beyond the npm install it already does. `npm run emulators:check` (which is
`node scripts/emulator-carts.mjs --check`) is the gate that says what CI produced matches what
this document measured, and `node scripts/pad_probe.mjs --check` runs after it in the same
workflow: the cart pins above are bytes, the pad table is behaviour, and each has its own
check. Neither is part of `npm run check`, which is the TypeScript suite: both need built
carts, which that suite does not build. Nothing in the repo carries an emulator: the carts
are generated, gitignored, and the manifest is the only committed artifact.

The gate distinguishes the states the table above lists, because a machine that has not
built every port is normal: the pass line is `CHECK OK: 3 cart(s) …` (3 since the SNES
cart was pinned on 2026-12-10; 2 before it), and a cart with no manifest entry at all
(`CARTS NOT HOSTABLE: … the manifest has no entry for it`) prints its measured fields as
one line to paste into `manifest.json` — a first pin comes from a measurement, never from
a guess.

The last link of the chain is the site itself, and it is checkable without a browser:

```console
$ npm run web          # serves web/ + dist/ on :4173
$ node --input-type=module -e '
  import { createHash } from "node:crypto";
  const { openCart } = await import("./dist/ui/emulator/host.js");
  const { bitFor } = await import("./dist/ui/emulator/pads.js");
  const m = await (await fetch("http://localhost:4173/emulators/manifest.json")).json();
  for (const e of m.served) {
    const buf = await (await fetch(`http://localhost:4173/${e.url}`)).arrayBuffer();
    const ok = createHash("sha256").update(new Uint8Array(buf)).digest("hex") === e.sha256;
    const cart = await openCart(buf);
    cart.init();
    for (let f = 0; f < 300; f++) {          // START, then move the cursor
      cart.press(f < 3 ? bitFor(e.port, "enter") : f > 40 && f % 3 ? bitFor(e.port, "arrowright") : 0);
      cart.writeTime(f, f * 16.67, 16.67);
      cart.render();
    }
    const px = cart.pixels();
    let lit = 0;
    for (let i = 0; i < px.length; i += 4) if (px[i] | px[i + 1] | px[i + 2]) lit++;
    console.log(e.port, e.url, buf.byteLength + "B", "sha256match=" + ok,
      `${cart.width}x${cart.height}`, "litPixels=" + lit);
  }'
gb emulators/gb.wasm 1866015B sha256match=true 160x144 litPixels=19711
gamegear emulators/gamegear.wasm 4614274B sha256match=true 256x192 litPixels=41119
snes emulators/snes.wasm 42698264B sha256match=true 256x224 litPixels=57344
```

That is the URL the page fetches, the bytes the page gets, the host the page ships, and the
frame count `--check` measures — the same numbers, so nothing about this feature is taken on
trust. The snippet takes the port id from the manifest itself (`bitFor(e.port, …)`), the
same per-port lookup the page now does. Re-run 2026-12-10 on the tree with the SNES entry,
against the dev server already on :4173: all three `sha256match=true`, and both handheld
`litPixels` counts (19 711 and 41 119) reproduce their 2026-12-09 values exactly. The SNES's
57 344 is every pixel of 256x224, which is the same fact the gate's `contentBox` reports
(0,0..255,223): the SNES panel has no black margin at all. Byte counts are those of the
carts now on disk — the Game Boy's is 1 980 B smaller than this block first pasted
(1 867 995 B, an earlier build); why it shrank is not measured here. One thing the
served layout does need: the server has to name the bytes WebAssembly.
Measured on the development server:

```console
$ curl -sI http://localhost:4173/emulators/gb.wasm | grep -i content-type
content-type: application/wasm
```

The dev server's own response carries no `content-encoding` (the same `curl -sI` on
`gb.wasm`, and on `snes.wasm`, 2026-12-10), so the 1 158 901 B gzip figure in the cost table
is a local calculation and not what :4173 sends. GitHub Pages is a different server, so
`web/_headers` carries the same content type for `/emulators/*.wasm`; the deployed header,
and whether Pages gzips the 42.7 MB, are follow-ups to confirm, since this sandbox has no
egress to check Pages with.

One thing that costs a build if you get it wrong: the recompile's `platform` argument
is the port's own id (`gb`, `gg`, as the port mental models write it), not the core
family the verification tools use (`loadMedia` wants `genesis` for the Game Gear).
`build-emulators.mjs` carries that comment on its target table.

## Follow-ups

- [ ] Game Boy sound: `sound_init()` reaches the core, `sfx_play()` does not. Find out
      why the note writes (`sound_play_tone(2, …)` → `NR10`-`NR14`) never land: no per-byte
      write hits `$FF10`-`$FF19` in 600 driven frames, and a 120-frame record with `right`/`left`
      pressed is byte-identical to one with no input. `audioDebug({op:'record'})` on the
      reference core is the instrument; the mock suite cannot see this.
- [ ] Game Gear sound in a cart: the ROM drives the PSG and the cart emits silence —
      find whether the recompiled Z80 path calls the sound test at all.
- [ ] SNES sound: the port has **no sound code** (`grep -rn "sfx\|SFX\|sound_play\|spc700\|SPC700\|dsp" snes/src snes/Makefile snes/hdr.asm` → nothing, 2026-12-10), so
      its silent cart is not a recompile gap — it needs an SPC700 driver in the port, and
      then `peakSample` in the manifest is the measurement that moves.
- [ ] SNES cart reproducibility: `node scripts/emulator-carts.mjs --check` reproduces
      `ff7bb5a0…` from the bytes on disk, and CI's `emulators:build` will recompile it, but
      the SNES recompile has not been run twice by hand the way the Game Boy's was. The
      first deploy is the second sample; a `cartSha256` drift there is a toolchain claim,
      not a game claim.
- [ ] SNES `.wasc` size: the build unpacks the container and keeps the wasm, so the
      compressed container for SNES was never measured (the handheld pair's 271 351 B and
      593 583 B are). If shipping 42.7 MB ever matters, that number, and a section breakdown
      of the wasm, are the first measurements to take.
- [ ] The retired SNES citation: this section used to quote `snes/MENTAL_MODEL.md:205` for
      814 464 B / 140 356 B, a file that is not in the tree. `git log -S` puts the sentence
      in `9224c38` (2026-12-09, "research: what a browser host has to know about a cart,
      measured on two carts") — where the number came from is unmeasured, and it is 52×
      smaller than the cart measured on 2026-12-10.
- [ ] The SNES pad rows are row lists, not read text: `1 << 3`'s weapon line
      (`X FIGHT WITH WEAPON: %d DAMAGE`) never printed in the runs that measured it, because
      the cursor was not on a usable monster. A probe run that lands the cursor on a monster
      before the hold turns the row list into a text claim.
- [ ] The deployed cart headers: `web/_headers` asks Pages for `application/wasm` on
      `/emulators/*.wasm`, which is what `scripts/serve-web.mjs` is measured to send. Once
      a deploy ships a cart, `curl -sI <page url>/emulators/gb.wasm` settles it, and the
      same request says whether Pages gzips a 42.7 MB cart.
- [ ] If the download ever matters more than the honesty: serve the `.wasc` and inflate
      it in JS, or ship one port's cart behind the menu entry that chooses it.
- [ ] The room a real page leaves: `roomLeft` has never run against a browser. Its
      numbers — what the log's lines and the sticky menu bar take from a viewport,
      what `getComputedStyle` says `main`'s gutters and gaps are — are read from
      `web/styles.css`, not measured, and the scales `tests/web-scale.test.ts`
      records are answers for hand-named rooms. A DOM harness (jsdom, or one
      Playwright page against `scripts/serve-web.mjs`) that asserts the frame's
      `clientWidth` at 390x844 and 1440x900 is the instrument; until it exists, no
      number in that section may be quoted as what a display showed.
- [ ] Device pixel ratio: the frame is scaled in CSS px, so at a DPR above 1 one
      cart pixel lands on a fraction of a device pixel and `image-rendering` cannot
      help. Find out whether that is visible on a phone (the frames are small at 1x
      there) before adding anything that reads `devicePixelRatio`.
- [ ] The 8-pixel Game Gear border and the 152×120 safe area: decide once whether the
      page crops to the playable window or draws the frame as the hardware would.
