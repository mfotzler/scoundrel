# 5. What stays per port, and the measurement that says so

A research note that only lists opportunities is a pitch. These are the parts the census says cannot
move, each with the number behind it.

| Stays in the port                     | The measurement                                                                                                                                                                                                                                                                                                                                                                                          |
| ------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **The renderer**                      | `gb_shim.h` declares 10 operations, `gg_shim.h` 17, **3 names in common** (`display_init`, `display_on`, `sfx_play`); the PVSnesLib mock declares 45, **0 shared** with either. Function similarity of the seven hardware functions: 4.0 – 51.1 %.                                                                                                                                                       |
| **The frame boundary**                | Game Gear: the V-counter at `$7E`, because **bit 7 of `$BF` is never raised on a Game Gear image in genesis_plus_gx** (the port that polled `$BF` parked for hundreds of frames while the core kept drawing). Game Boy: a `LY`/`STAT` comparison. SNES: its vblank/NMI with the DMA. One concept, three mechanisms, all of them hardware.                                                                |
| **The art, its encoder and its gate** | Three formats: Game Boy 2bpp chunky, Game Gear **4bpp planar (row N is bytes 4N..4N+3, MSB left)**, SNES 4bpp 16×16 with a 16 KB font bank. The screenshot decoders are 33 % similar because the pixels come apart differently; `make_art.py` gb↔gg 19.9 %, snes↔gb 5.7 %. The planar bug's lesson is that the encoder and the gate that inverts it are per-platform, and only the **canvas** is shared. |
| **The palette path**                  | Game Gear: CRAM 64 bytes through port `$BF`, word `0x0RGB`, **low byte first**, 4-level ramp. Game Boy: 2bpp shades. SNES: BG and sprite palettes in CGRAM. Measured as 64 port writes with no toolchain behind them — the reason the port has a dedicated 64-byte CRAM check.                                                                                                                           |
| **CRT0, linker config, page layout**  | `codeLoc 0x100`, each port's crt0, and pages the code spells — Game Gear `SAT $D000`, `PROBE $D100`, `MAP $D300`, state `$DB00`, stack `$DDF0+` — because a cross-translation-unit data global is not resolved on this link (§2.2). A library cannot own these.                                                                                                                                          |
| **The ROM header**                    | `gamegear/tools/gg_header.mjs` is 226 lines about an 8-bit layout: `TMR SEGA` at `$7FF0`, `$7FFA/$7FFB = 58 58` (the `88` marker), `$7FFF 0x7c`, and Genesis Plus GX choosing the console from the **file extension**. The Game Boy and SNES have their own. Header bytes are the cartridge's identity.                                                                                                  |
| **The mocks and the UI suites**       | `snes/test/mock/snes.h` + `mock.c` (45 SDK functions, 388 lines), `gamegear/test/mock/gg_runtime.c` (200), the Game Boy's mock. `test_ui.c`: SNES 1 173 lines / 65 112 checks, **3.7 % similar** to the handhelds'.                                                                                                                                                                                      |
| **The emulator gate**                 | 21 checks on the Game Gear, the Game Boy's manifest, five luna manifests on the SNES. Their numbers are cart-specific and core-specific — `flush_outside` 0, `vblank_waits` = `frames`, 0.250 ms per frame, 360/360 cells. A shared library merges no measurement, because the three carts run on three cores.                                                                                           |
| **The build manifest**                | Two manifests 41.8 % similar, deliberately: platform, crt0, `codeLoc`, the post-build header step, the checks. romdev's WASM toolchain for the handhelds, the PVSnesLib container for the SNES.                                                                                                                                                                                                          |
| **The diagnostic cartridge**          | `gamegear/diag/diag.c` asks one console's hardware questions (`$BF`, `$7E`, a 16-pen bar, the VDP data-port read that answers `0x00` in this core). It is a port's instrument.                                                                                                                                                                                                                           |

## Three honest nos

1. **No three-way UI library.** The SNES UI shares 4 % of its lines with the handhelds' and 0 of its
   hardware ABI. The kernel is a two-port win (632 lines), and pretending otherwise buys a
   3-console abstraction with one implementation per console.
2. **No shared renderer "just the tilemap part".** The two tilemap renderers' shared-name functions
   below 70 % similarity are `screen_flush` (34.7 %), `screen_init` (51.1 %), `put` (42.1 %),
   `draw_cursor` (29.3 %) — the flush's VDP writes, the register set, the sprite slots. That is the
   platform; the kernel stops above it.
3. **No shared "hardware header".** A single `scoundrel_hw.h` for three consoles would carry three
   disjoint sets of names (10 / 17 / 45, with 3 in common) and no implementation shared by more than
   two. The seams are per-pair, which is what the two handhelds already do by import.

## The line, in one sentence

**Rules, fixtures, test suites, the mutation list and the two handhelds' screen model are one
library; pixels, cycles, addresses and cartridges are three.**
