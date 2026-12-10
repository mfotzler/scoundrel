# 32. Game Gear / Master System port

Answers: **what a z80 SDCC port looks like, what the VDP really does, and what the emulator core will
not tell you.** Source of truth for your port: romdev's `platform({op:'doc', platform:'sms',
name:'mental_model'})` and `name:'troubleshooting'`, plus [smspower.org](links.md). Every Scoundrel
number is dated 2026-12-10 and labelled with its file:line; none is a baseline.

## 1. Toolchain

- Compiler: **SDCC's z80** (Scoundrel builds it through romdev's WASM toolchain). Dialect **C89**:
  declarations at the top of a block, no `for (int i…)`, no designated initializers. The shared engine is
  not C89, so its warnings are carried, not fixed, and **the lint's line numbers are off by one**
  (`gamegear/README.md:605-607`).
- Widths, measured by this port: `int` 2, `long` 4, **pointers 2**, `game_status_t` **1**, state **75
  bytes** — and the probe page prints all three ports' widths, "which is how the first draft's 76-byte
  claim here died" (`gamegear/CONSTRAINTS.md:13,184-189`).
- crt0 (`gg_crt0.s`): vectors, the **IM1 IRQ at `$0038`**, SP `$DFF0`, `_DATA` zeroed, `_INITIALIZER`
  copied, `_CODE` from `$0100` (`GAMEGEAR_TASKS.md:177`). `_DATA` starts at `$C000` + **386** bytes and is
  cleared to `$C182` — "asked of `sdld` in assembly, published by the probe", so a page above the data is
  a measurement, not a guess (`GAMEGEAR_TASKS.md:178`).
- Wrapper subcommands (`gg.sh`): `test`, `gate`, `art`, `mutation`, `rom`, `shot`, `format`, `diag`,
  `probe`, `cram`, `clean` (`gg.sh:59-137`).
- `gg.sh mutation` is host-only, because the gate compiles the host suites; the suites run with `cc` when
  there is one, and **in the SNES port's container image when there is not**
  (`gamegear/README.md:527-528`).

## 2. The VDP, with the numbers that bind

| Surface        | The rule                                                                                                                                                                                                                                                |
| -------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| tiles          | 8×8, **4bpp planar**, **32 bytes** per tile: byte `4N+p` is plane _p_ of row _N_, and the MSB is the leftmost pixel                                                                                                                                     |
| palette (CRAM) | Game Gear: 64 bytes, 12-bit RGB, 32 entries. Scoundrel's cart: **64 palette bytes / 17 colours**                                                                                                                                                        |
| sprites        | 64 slots; **Y+1 is what is drawn** — and what the inspector reports: the staged table and the SAT hold _Y_                                                                                                                                              |
| hiding a slot  | hide with Y **`$E0`, never `$D0`**: the renderer stops scanning at the first `$D0`, so a hidden slot in front of a live one hides the live one too (`gamegear/README.md:109-110`)                                                                       |
| window         | the Game Gear **has no window that discards a VDP write**, so a long update is not lost — it is **torn**: the beam overtakes the writes and draws a screen new at the top and old at the bottom, for one frame (`gamegear/README.md:69-71`)             |
| input ports    | `$DC` joystick 1, `$DD` joystick 2 / I/O, **`$BF` status**, `$E0` I/O. **START is not on the joystick port**, so a port that reads only `$DC` has no START — that is what a title screen that answers nothing looks like (`gamegear/README.md:463-465`) |
| PSG            | **write-only.** A write to `$7F` sets the tone channel; it does not read the H-counter. The stereo mix is `$06` (`gamegear/README.md:612-614`)                                                                                                          |
| header         | `TMR SEGA` at `$7FF0`, **checksum at `$7FFA/$7FFB` little-endian**, region and size at `$7FFF` (`gamegear/README.md:226,249-250`)                                                                                                                       |

## 3. SDCC z80 traps, verbatim from this port

- **`__at` on a page does nothing.** Measured: the object lands at `$0000` with no diagnostic, and
  `&symbol` folds to a literal zero in a module that only declares a symbol. Pages are literal addresses,
  and the state crosses modules as a **cast constant, never `&game`** (`gamegear/README.md:594-596`).
- **The build tool compiles every source as one translation unit**, so a file-scope `static` that shares a
  name with a struct member fails to resolve (`'_sat_dirty' not a structure/union member`) in code that is
  correct C. **Names are unique across the port's sources** (`gamegear/README.md:597-599`).
- **A `static const` array in a header is one copy per translation unit.** Three copies of the tile set
  pushed the program past the 16 KB slot it is addressed in: the image filled all 32 KB, the boot ran off
  the end of the code into the tile data, and the emulator's only answer was the crt0's IRQ vector. The
  fix: **define** the tile set in `assets/art.c` and only **declare** it in `assets/art.h`
  (`gamegear/README.md:210-214,600-601`).
- **`uint8` loop bounds wrap** and SDCC z80 does not warn; the lint's critical `WILL HANG: uint8 loop
counter` is the rule. Watch for the donor scaffold's own copy of that warning, which is a _comment_
  quoting the footgun — the line it names is not code (`gamegear/README.md:602-604`).
- **`__asm` lines are preprocessed**: apostrophes and comment shapes inside them are eaten by cpp
  (`gamegear/README.md:608`).
- **A layout assert is never a statement in a function body**: SDCC emits an unused `static` function, and
  **the Game Gear ROM moved at byte 290** (`research/common-library/02-constraints.md:223`). See
  [`20-shared-engine.md`](20-shared-engine.md) §3.
- stdio is kilobytes of a 32 KB cart, which is why the layout header publishes `widest = 20`: a 21-column
  line on a 20-column window **has no room to be wrong** (`gamegear/README.md:609-611`).

## 4. Tile format: how a wrong assumption survived five agreeing gates

The lesson of this port, in the order it happened (`GAMEGEAR_TASKS.md:425-452`,
`gamegear/README.md:189-196`):

- The encoder, the decoder and the gate **all assumed the same layout** (nibble order), so all five layouts
  scored through one assumption, and the "full score" was **guaranteed for any bytes**. Two documents in
  the tree described the format, and **one of them was a lie about the bytes**
  (`GAMEGEAR_TASKS.md:432-433`).
- The fix: score **all five layouts against a real picture, through the CRAM the emulator holds**
  (`tools/gg_tile_format.mjs`). Result: **PLANAR 360/360 cells of the window with 24 non-blank tiles;
  every other layout 151/360 with 0 non-blank tiles** (`GAMEGEAR_TASKS.md:171`).
- The rule to copy: **the third party in a picture check has to be something other than the bytes the
  device is reading** (`gamegear/README.md:205-208`). A decode that is a string match on the picture "was
  true of a screen no human could read" (`GAMEGEAR_TASKS.md:451-452`).
- `frame({op:'verify'})` is **true of a screen with holes in it**; the picture, read as pictures, is not
  (`gamegear/README.md:505`).
- A diagnostic cart is the cheapest third party: a 16-tile bar, one tile per palette index — a smooth
  16-colour ramp on a core that reads the planes correctly, stripes on one that does not
  (`gamegear/README.md:551`). That bar's own decoder caught two pens falling off the screen because cells
  went to `col` instead of `col + VIS_COL0` (`gamegear/README.md:553-560`).

## 5. What the core will not tell you

- **The `$BF` vblank flag's bit 7 is never raised on a Game Gear image in genesis_plus_gx.** Polling it
  **wedges** the frame loop while the core keeps drawing, and `verify` stays content
  (`gamegear/README.md:566-568`). This is the most important sentence in this file, because every one of
  these failures is **silent**: the game keeps running and shows a wrong screen
  (`gamegear/README.md:564`).
- Reading the VDP returns `0x00` on a Game Gear image — **in the mode where the picture is perfect**. A
  "VRAM LOST" from this cart means **the host has no VDP read**, not that the cart lost anything
  (`gamegear/README.md:544-546`).
- The inspector surface is `gg_vram`, `gg_cram`, `system_ram` (based at `$C000`, so `$D300` is `0x1300`)
  and **no `gg_sram`**; `sprites({op:'inspect'})` and `frame({op:'screenshot'})` need a path;
  `build({output:'romWithDebug'})` **crashes** on this platform, so the gate reads **pages**, not a symbol
  table (`gamegear/README.md:616-620`).
- **A streamed frame is not a VDP frame.** Reading the planes mid-stream shows rows on their way; the gate
  settles 60 frames first (`gamegear/README.md:575-577`).
- **The core chooses the system from the file name and checks no header checksum for a Game Gear image**,
  so `verify` has nothing to say about a header that lies about its console. The readers that do notice are
  a BIOS, a header reader, a flash cart, and the next person to trust the comment
  (`gamegear/README.md:237-239`). Forced-mode measurements (2026-12-10, `gamegear/README.md:300-304`):
  pinned to `master system` the cart renders **one colour `#000000`**; pinned to `mega drive / genesis` it
  is 97 % black with 1 452 pixels differing. None of those is "the graphics are garbled", so **the honest
  requirement is the file name** — say it in the build command, the record and the README.

## 6. Art pipeline

```sh
./gamegear/tools/gg.sh art      # regenerate the tile set, then check it
```

Scoundrel's numbers, as a shape: **256 tiles, 144 with ink, 8 192 bytes, 64 palette bytes**, 4bpp planar;
`tools/make_art.py:encode` writes bitplanes a row; `tools/check_art.py:decode` **inverts PLANAR** and
compares decoded pixels to the canvas the generator drew, and compares the glyphs to the Game Boy
generator's output shape for shape (`gamegear/README.md:25,189-196`). The gate also proves the **bank the
sprite attribute table reads** contains every sprite tile, and that every inked pixel is readable against
the palette entries it draws with (`gamegear/README.md:503`).

Teeth, recorded: run against the old nibble-encoded bytes, the fixed art gate **fails 31 checks** — the
bytes-equal-the-generator check, "all 96 glyphs decode to the shape `gb/tools/make_art.py` draws", the suit
silhouettes, the 16×16 faces, the frame pieces, the wall, the slot, the ring (`gamegear/README.md:426`,
`GAMEGEAR_TASKS.md:438-440`).

## 7. Gates (this port's row)

| Gate                       | Command                                     | Measured (Scoundrel, 2026-12-10)                                                                                                                               |
| -------------------------- | ------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| rules                      | `make -C gamegear/test test`                | `test/test_rules.c` **153 580** checks                                                                                                                         |
| UI                         | same                                        | `test/test_ui.c` **3 221** checks                                                                                                                              |
| shared scenarios           | same                                        | `test/fixtures.c` **878** (checksum-pinned)                                                                                                                    |
| engine-sync ban            | `test/Makefile sync-test`                   | **9 files, 817 lines**, digest `848312bf…`                                                                                                                     |
| ABI: header + probe decode | `tools/gg_probe.mjs`                        | **14 offsets**, 75 / 1 / 2, **14 of 14 measured**; **27 of the header's 42 asserts compiled by this port's compiler**                                          |
| mutant list                | `./gamegear/tools/gg.sh mutation`           | **159 mutants, 159 killed**; tree proven untouched afterwards                                                                                                  |
| header                     | `node gamegear/tools/gg_header.mjs --check` | `TMR SEGA`, the `88` marker in `$7FFA/$7FFB`, `$7FFF 0x7c`; **it fails the link's own output on the marker**, so the step is part of the build, not decoration |
| tile format                | `tools/gg_tile_format.mjs`                  | all five layouts scored; **one** reproduces every cell                                                                                                         |
| the cartridge record       | `./gamegear/tools/gg.sh rom`                | **21 checks** (the count moves when a check is added: 19 claimed, 18 measured, 21 now)                                                                         |
| flash                      | romdev `frame({op:'flash'})`                | `checkOk: true`, mean frame **0.250 ms**                                                                                                                       |
| the TypeScript side        | `npm run check`                             | typecheck, lint, Prettier, **187 Vitest tests**                                                                                                                |

One entry deserves to be read twice — the flash check's own motion floor. That run's **motion is 0.00030**
and the tool's default `minMotion` is **0.0005**, so with the default bound **the run fails the check's own
"the frames hardly change" guard**; the bound was set to 0.0002 for this check, and the control fails as it
must (8 flashes a second, flicker 0.216 at 8.0 Hz) (`GAMEGEAR_TASKS.md:453-459`). A still screen measures
a motion floor: **that number is the check's guard, not the game's**, and it belongs beside the
measurement, never inside the assertion.

Input protocol, measured: pressing `west` and calling it "left" moves nothing; presses are edges and **the
emulator takes 7 to 10 frames to deliver one**, so a scripted press **holds 12 frames and releases 14**,
and a 6-frame tap is a schedule the flash check rejects as a picture that never changes
(`gamegear/README.md:466-468`).

## 8. The seed formatter, as a worked example of a fix done right

The chain, narrowed field by field: `play.c`'s `seed_shown` was `uint16_t`, `screen_show`'s seed parameter
`uint16_t`, `shown_seed` `uint16_t`, and the print cast it to `int16_t` for the signed formatter. The cart
printed **`SEED -31003`** for a run dealt from a seed whose low 16 bits are `0x869D`. The fixed panel
prints **`SEED 2197328771`** beside **`SCORE -161`** — signed, because a score is. The old check was
`line_has(9u, "SEED")`: **the label**, which `-31003` satisfies (`gamegear/README.md:311-321`).

The fix's teeth: **5 new UI checks** pin the digits (`SEED 60000`, `SEED 4294967295`, `SEED 12345`, no `-`
on the seed row, `-` on the score row), UI **3 216 → 3 221**; the same defect was recorded as existing on
the Game Boy port, **not fixed here** because the branch was the Game Gear port, and closed later on its
own branch (`GAMEGEAR_TASKS.md:465-470`, `590-609`).

Two rules to take from it: **a check that matches a label is not a check**, and **a width that can show the
value is part of the fix** — the probe's `state_seed` field stayed the low 16 bits and the header says so,
while the panel prints all 32 (`gamegear/README.md:322-323`).

## 9. The header step and the record

`node gamegear/tools/gg_header.mjs <rom>` writes the checksum and pads. The record's hash pair is **linked
`e160f911ab1d5148…` → after the header `1af2676e08ea9b13…`, 32 768 B**, and the gate's own header step
reproduces that hash byte for byte (`gamegear/README.md:9`, `GAMEGEAR_TASKS.md:167,676-681`). The sum
windows are printed beside their values (`$0000..$7FF0` `0x2508`, whole image `0x2763`, slots `0x90e9`, …),
and `--check` fails the unpatched link on the marker (the link leaves `0xb4 0x24`, so the field reads
`0x24b4`) (`gamegear/README.md:245-247`).

**The length is checked in code**, in two places: `if (before.bytes !== 32768) problems.push(...)` before
the fill, and the same guard before writing (`gg_header.mjs:134-135,171-176`). Record the length and the
header checksum beside the hash. The origin story Scoundrel carries is **undated**, so treat it as a
warning rather than a measurement: the Game Gear cart was **a 48 KB ROM with a 512-byte claim in the
manifest for most of its life** (`AGENTS.md`, "Cartridges") — a claim with no measurement attached is a
rumour.

Behaviour-neutrality of the header step was proved by a side-by-side: 132 frames, four pages byte-identical,
and the two screenshots hashed to the same file (`gamegear/README.md:252-255`).

## 10. Known-bad and deliberately absent (Scoundrel, `gamegear/README.md:624-627`)

PSG sound (no channel driver, so the emulator's audio channel measures silent), music, cart-RAM best score
through the Sega mapper (no SRAM bit, no battery), the SMS 256×192 layout and a Master System build, the
border registers `$C0`–`$C7`, Gear-to-Gear 2P, and palette fades. Stating the omission is the point: "this
port has no channel driver, so it writes nothing there and the emulator's audio channel is silent" —
**stated plainly rather than implied**.

## 11. Drift to watch for in your own docs (found in Scoundrel, 2026-12-10)

- One gate has three counts in one file: **18 / 19 / "twenty"** emulator checks, with 20 `name:` entries in
  the record. Count the entries, and make the prose say the count is derived.
- The sync gate is **8 files** in a dated phase entry and **9 files, 817 lines** post-migration. The dated
  number is the measurement of its day: label it, do not "fix" it.
- The 48 KB / 512-byte story has **no dated measurement anywhere** in the task log — two prose
  restatements and nothing else.
- A stale manifest "compiles the **pre-migration** engine, which is byte-identical, so a build from it
  would have reproduced `1af2676e…` and proved nothing — **a gate that cannot pass a bug cannot catch
  one**" (`GAMEGEAR_TASKS.md:688-690`). A stale build manifest is a gate that silently tests the past.
