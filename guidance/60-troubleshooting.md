# 60. Troubleshooting

Answers: **symptom → cause, in the order the failures cost time.** Every entry is a Scoundrel finding
with its file:line, or an upstream rule with its source in [`links.md`](links.md). The recurring shape:
**the machine keeps running and shows a wrong screen** (`gamegear/README.md:564`).

## 1. The pad and the input

| Symptom                                            | Cause, and the fix                                                                                                                                                                                                     |
| -------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| one console in three plays wrong, the others fine  | the face bits are **per core**: measure them ([`51-pad.md`](51-pad.md)). Scoundrel shipped a wrong SNES table read off pixel rows; a player found it (`SNES_TASKS.md:461-467`)                                         |
| a press does nothing                               | the press is held **one frame**; the pad latches inside the VBlank handler, so **≥ 2 frames** (`snes/README.md:212-217`); on the emulator a press takes **7-10 frames** to be delivered (`gamegear/README.md:466-468`) |
| a title screen that answers nothing (Game Gear)    | START is **not** on the joystick port: a port that reads only `$DC` has no START (`gamegear/README.md:463-465`)                                                                                                        |
| a held button repeats, or a menu skips ahead       | read-and-latch: `pad_keysold = pad_keys` after reading, so a held button fires once (`snes/README.md:480-481`)                                                                                                         |
| a card is treated as a real card, `rank` is 65     | a `$FF` sentinel packs as a value (Scoundrel's `CARD_NONE` is `$FF` → a club, `is_monster()` true, `snes/README.md:204-207`)                                                                                           |
| a printed rank says `14S` where the face says `AS` | a rank's raw number is not a card's name; print the face (`gamegear/README.md:590-593`)                                                                                                                                |
| a panel prints `SEED -31003` for a positive seed   | a `uint16_t` in the chain plus a cast to the signed formatter (`gamegear/README.md:311-321`); and **a width that can show the value is part of the fix**                                                               |

## 2. Silent, size-changing compiler traps

| Trap                                                      | Where it bites                                                                                                                                                           |
| --------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `&end - &start` as a transfer size                        | 816-tcc does it **byte-wise** and keeps the low byte: a 16 384 B tile pool became a 24 KB copy of ROM over VRAM (`snes/README.md:175-181`)                               |
| a sprite index not multiplied by 4                        | OAM entries are 4 bytes: you write half an entry into the neighbour and the cards scatter (`snes/README.md:170-172`)                                                     |
| `uint8` loop bound                                        | wraps, no warning from SDCC z80; the lint's critical `WILL HANG: uint8 loop counter` is the rule (`gamegear/README.md:602-604`)                                          |
| a `static const` array in a header                        | **one copy per translation unit**; three copies of the tile set ran the boot off the end of the code into the art (`gamegear/README.md:210-214,600-601`)                 |
| `__at` on a page (SDCC)                                   | **does nothing**: the object lands at `$0000` with no diagnostic, and `&symbol` folds to literal zero in a module that only declares it (`gamegear/README.md:594-596`)   |
| an assertion **statement** in a function body             | SDCC 4.2.0: `error 56: Duplicate label 'case'`, and the form that compiled **moved the ROM at byte 290** (`research/common-library/02-constraints.md:217,223`)           |
| a file-scope `static` sharing a name with a struct member | a build that compiles every source as **one translation unit** fails to resolve it in correct C (`gamegear/README.md:597-599`)                                           |
| `for (u16 i = 0; ...)`                                    | 816-tcc: `';' expected` — declare at the top of the block (romdev's SNES troubleshooting doc, "the tcc-65816 fails with `';' expected`")                                 |
| a `float`, a `double`, division the rules do not need     | four targets, four rounding rules; the engine is integers only ([`20-shared-engine.md`](20-shared-engine.md) §1)                                                         |
| a header-only edit not reaching the ROM                   | the build watches `.c` only: the emulator caught the stale ROM (`oam.sprites.0.y: 0x28 violates eq 0x20`, `snes/README.md:413-417`)                                      |
| a generated `.pic` not reaching the ROM                   | the data `.asm` only _names_ the file, so make cannot see the dependency: declare `cards_data.obj: assets/cards.pic` (`snes/Makefile:100-103`)                           |
| a toolchain that dies on an older CPU                     | the SDK's binaries carry an x86-64 ISA claim: exit 2 from one tool, **exit 132 (core dumped)** from the next; `readelf -nW` is the pre-flight (`snes/README.md:356-371`) |
| a parallel SDK build that reports success                 | a race on one shared `libbase.a` / one generated `.asm`: **exit 0** with all four ROM modes sharing one crt0 (`snes/README.md:396-400`)                                  |
| a `CC=` on the command line                               | lands on the variable where 816-tcc belongs: 0 `816-tcc` lines, an empty library dir, **exit 0** (`snes/README.md:401-404`)                                              |

## 3. The VRAM / tilemap / palette traps (SNES)

- The text console's defaults sit **inside the sprite tile block**; set the text gfx/map pointers
  **before** the console init, matching the BG pointers (`snes/README.md:185-188`).
- The addresses you pass are **words**; the chip's addresses are doubled. Your VRAM asserts use the
  doubled numbers (`snes/README.md:191-193`).
- Sprite tiles live in a **grid 16 wide** (a 16×16 tile is slots _p_, _p_+1, _p_+16, _p_+17); BG tiles use
  the plain grid (_N_ × 32). Mixing them is silent (`snes/README.md:139-142,294-295`).
- A BG map cell's tile number is **8 bits**: 256 numbers, and a font can own all of them
  (`snes/README.md:249`).
- A tile-pool overflow **wraps tile numbers** and renders as aliasing garbage; fail the gate at 16 384 B
  (`snes/README.md:160-162`).

## 4. Emulator-protocol traps

| Symptom                                                                       | Cause / action                                                                                                                                                    |
| ----------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| "the cartridge wedged", everything reads 0                                    | the `memory` read returned a **path**, not bytes: pass `inline: true` (`AGENTS.md`, "Emulator protocol")                                                          |
| the core stops answering mid-measurement                                      | you put a probe in a timing loop, or mixed `cpu({op:'read'})` into the loop — it froze the Game Boy core, 2026-12-09 (`AGENTS.md`)                                |
| the frame loop hangs while `verify` stays content (Game Gear)                 | the `$BF` vblank flag's **bit 7 is never raised** on a Game Gear image in this core: stop polling it (`gamegear/README.md:566-568`)                               |
| a flash check reports `motion 0` / INCOMPLETE on a cart that visibly animates | reading the emulator's `framebuffer` region measures black on that core; **trust the screenshot** and the page's own pixels                                       |
| "VRAM LOST" from a Game Gear cart                                             | the core answers `0x00` for the read in the mode where the picture is perfect: **the host has no VDP read** (`gamegear/README.md:544-546`)                        |
| a sprite's Y is one more than the table says                                  | the VDP draws at **Y+1** and the inspector reports Y+1; the staged table and the SAT hold Y (`gamegear/README.md:580-581`)                                        |
| a hidden sprite hides the live one behind it                                  | hide with **Y `$E0`, never `$D0`**: the scan stops at the first `$D0` (`gamegear/README.md:109-110`)                                                              |
| a mid-stream tilemap read shows rows on their way                             | a streamed frame is not a VDP frame: settle 60 frames first (`gamegear/README.md:575-577`)                                                                        |
| a "screen with holes" passes `verify`                                         | `verify` is true of a screen with holes in it; read the picture (`gamegear/README.md:505`)                                                                        |
| a manifest's frame numbers are all off by one                                 | manifests count from power-on, your loop counts from the load: calibrate `k` by meeting the pins — **13 of 13 at k=1, 5 of 13 at k=2** (`snes/README.md:512-517`) |
| a whole-run DMA trace kills the session                                       | drain the trace **every frame** and cap it (20 000 events): a full trace overflows 16 MiB of stdout (`snes/README.md:543-545`)                                    |
| every sprite reads `visible: false`                                           | the decoder's flag is false for every entry on this cart: count "entry with a non-zero tile" (`snes/README.md:545-546`)                                           |
| a playtest window refuses to open                                             | SDL picks the `offscreen` driver on a headless machine, with that reason; it is a documented environment limit, not a bug                                         |
| a debug-info build crashes the toolchain                                      | `build({output:'romWithDebug'})` crashes on Game Gear: the gate reads **pages**, not a symbol table (`gamegear/README.md:616-620`)                                |
| the recompile errors `read out of bounds: offset=0 len=65536 size=8192`       | you sent the **core family** (`genesis`) where the **port id** (`gg`) belongs (`scripts/build-emulators.mjs`)                                                     |
| a Node gate dies on the big cart                                              | give it a heap: `node --max-old-space-size=12288`                                                                                                                 |

## 5. Gates that lie

- **A gate that agrees with itself**: encoder, decoder and checker on one assumption scored 360/360 on
  bytes that drew garbage; the "full score" was guaranteed for any bytes (`GAMEGEAR_TASKS.md:425-431`).
- **Two documents, one a lie about the bytes**: the hardware header stated the disproved tile format while
  the art header stated the real one (`GAMEGEAR_TASKS.md:432-433`). Prefer the artifact.
- **A stale manifest** compiles the pre-migration engine, which is byte-identical, so the build reproduces
  the recorded hash and proves nothing: **a gate that cannot pass a bug cannot catch one**
  (`GAMEGEAR_TASKS.md:688-690`).
- **A true gate that misses the cause**: the Phase 13 file-name checklist was true and was not the
  explanation (`GAMEGEAR_TASKS.md:417`).
- **A check that matches a label** (`line_has(9, "SEED")`) is satisfied by `SEED -31003`: assert the digits
  (`gamegear/README.md:319-321`).
- **A floor assertion** is a guard, not a measurement: the flash check's own `minMotion` default (0.0005)
  exceeds this run's measured motion (0.00030), so the run fails the check's own guard and the bound had to
  be set to 0.0002, with the control failing as it must (`GAMEGEAR_TASKS.md:453-459`).
- **A red gate you did not cause**: a rolling container image moves its formatter — 4 055 diagnostics over
  17 files, exit 2, at HEAD, byte-identical on a toolchain branch (`snes/README.md:833-842`). Record it as
  a known-bad with its number; do not reformat the tree, because the reformat moves every ROM.
- **A copied baseline**: copying a mutant baseline across a toolchain change turned 159 passes into 65
  passes and a spurious failure (`snes/tools/mutants.tsv`, 2026-12-08). Re-measure.

## 6. Environment gotchas in this repo's shape

- Prettier reads **the root** ignore file only: `npm run check` was formatting the vendored emulator's
  README and generated `*.sym.map.json` until the root `.prettierignore` named them
  (`GAMEGEAR_TASKS.md:281-284`).
- A dev server already holding the port makes `npm run web` fail `EADDRINUSE`; say so in the README.
- A file-sync tool can restore a deleted engine copy mid-session: the sync guard compares **content**
  (`GAMEGEAR_TASKS.md:513-516`).
- The SNES container has **no node**: any gate that runs inside it is Python (`Error 127` said so).
- romdev's `platform({op:'doc'})` returns a JSON string with a trailing `session: …` note, so `JSON.parse`
  fails on it: cut at the last `'\n}\nsession:'` and parse the prefix.
