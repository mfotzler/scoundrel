# Port plan

Assumption: one developer who knows C, does not know the SNES, and wants a playable cartridge-quality homebrew ROM of Scoundrel. Toolchain: PVSnesLib. Target: HiROM/FastROM, 256x224, mode 0/1 tiles, no co-processor, no save game, one music loop plus four sound effects or none.

## What we reuse, and what we throw away

| Today                              | Carries over                 | Notes                                                                                                                                                                                             |
| ---------------------------------- | ---------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `README.md` (the rules)            | Yes, directly                | It is the specification the C code is written against. It already survived three phases of implementation without drifting.                                                                       |
| `src/game` unit tests              | Yes, as an oracle            | Test _vectors_, not test _code_: seed, deck order, engagement inputs, expected state. Drive the C from the host with the same vectors.                                                            |
| `src/game` source                  | As a design document         | Immutable state, one function per rule, integers, no side effects. The C keeps the same structure. The TypeScript does not compile over.                                                          |
| `src/ui/cli` module                | Its separation, not its code | "UI talks to the game module only, no rules" is exactly the rule the C/SNES UI must keep. The line printing, `readline` and the `(y/n)` prompts do not survive.                                   |
| Stryker mutation gate              | No                           | No 65816 mutation tool. Substitute: host-side unit tests plus golden vectors, and treat 100% line coverage on the C logic as the bar.                                                             |
| Vitest/ESLint/Prettier/npm scripts | Partly                       | Keep them for the host-side test harness of the C port (a `Makefile` plus `ctest`/host runner wrapped in `npm run` scripts is fine). Stryker and Vitest stay on the TypeScript side of the house. |

## Work breakdown

| #   | Task                  | What it is                                                                                                                                                                                                                                        | Rough effort                                                           |
| --- | --------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------- |
| 1   | Toolchain spike       | Install a PVSnesLib release, build the hello-world example, draw a tile and read the pad in an emulator. Prove the build loop (source → ROM → emulator) before writing a line of Scoundrel.                                                       | 1-3 days (mostly unfamiliar hardware docs)                             |
| 2   | Port the rules to C   | `cards`, `deck`, `dungeon`, `player`, `game` as structs and free functions. Same names, same signatures, one struct in and one out. Swap the float LCG for a 16-bit xorshift/LFSR shuffle.                                                        | 2-4 days, and this is the only task with all its answers already known |
| 3   | Golden test harness   | Export seed, shuffled deck order, engagement sequences and expected health/score/status from the TypeScript suite into a fixture file. Host-run C test target that replays them. Run in CI next to the existing `npm run check`.                  | 1-2 days                                                               |
| 4   | Asset pipeline        | Font (ranks plus suit pips), card frames, menu chrome. Author in a tile editor, convert with `tiledpalettequant`/`SuperFamiconv`, and budget palettes (16 colours per BG tile, 256 palette entries). 44 cards is a weekend of careful pixel work. | 3-5 days                                                               |
| 5   | Rendering layer       | Tile layer setup, VRAM map, palette loading, the room layout, status bar (health, weapon plus attached monsters), text via font tiles, message line for the transcript.                                                                           | 4-7 days, the longest single task                                      |
| 6   | Input and screen flow | Title screen, room screen, weapon-use dialog, avoid confirmation, game-over screen with the score. Controller states at vblank, cursor movement, no timing requirements.                                                                          | 2-4 days                                                               |
| 7   | Audio (optional)      | One music loop in `snesmod` plus card/potion/damage/win samples through the SPC700 driver. Separate build step, separate skill.                                                                                                                   | 2-5 days, or skip it                                                   |
| 8   | Hardware and polish   | Test on a flash cart (SD2SNES/FXPAK Pro or EverDrive-SNES) or FPGA, then palette/scanline sanity, ROM header, and a screenshot-diff test in an emulator so the renderer stays honest.                                                             | 1-2 days                                                               |

Total: three to five weeks of focused work for a silent, single-screen version, or eight to eleven if we want music, animation and cartridge-quality polish. The logic port is never the long pole; the SNES parts are.

## Order of working, and why

1. Get a ROM building and drawing _something_ (task 1) before anything else. SNES build failures are opaque, and a broken toolchain discovered later costs a week.
2. Port the rules on the host (task 2) with the golden harness (task 3), with no graphics at all. This is the phase where we already know the answers, and where the existing test suite is worth its weight.
3. Only then touch VRAM. Rendering tasks (5, 6) are where the project can stall, and stalling with the logic untested is the classic failure mode of console homebrew.
4. Audio last. It is the most likely thing to be cut and the least likely to be missed by a card-game player.

## Risks

- **Learning the hardware, not the port.** The rules are solved; tile modes, palettes, VRAM addressing, DMA timing and the vblank window are not what our team has done before. Budget for documentation reading (`FullSnes`, the official programming manual, the SFC Development Wiki) as part of tasks 1 and 5, not as free time.
- **Palette arithmetic.** 44 cards in four suits with readable pips at 2 bits per pixel, in 16-colour palettes, is a small design problem with an unforgiving display. Expect to iterate on card legibility on a real TV.
- **Text.** Everything we print today is text: rank names ("queen"), status lines, prompts. A SNES font is tiles. Design a compact numeric-plus-icon vocabulary early (10-14 as pips or digits, suits as icons) or the UI becomes a typography project.
- **Toolchain drift.** Homebrew toolchains are community-maintained. Pin a PVSnesLib release, keep the release zip in the repo or in CI, and record the version that produced each ROM, exactly as we pin npm packages today.
- **No mutation gate on the C side.** The temptation is to declare the C port "trusted" because the TypeScript is mutation-proof. It is not: it needs its own tests, and the golden vectors are what make that tractable.

## Definition of done for a first slice

Title screen, one room dealt from a shuffled 44-card deck, engage three cards by controller with the correct potion/weapon/monster effects shown on screen, avoid with the no-consecutive-avoids rule enforced, a new room dealt from the deck, and a game-over screen showing the score. All of it running in a hardware-accurate emulator, with the host-side golden tests green in `npm run check`.

## Sources

PVSnesLib README and docs (toolchain, examples, prerequisites), the SNESdev tool list, and this project's `src/game`/`tests` for the parts we already own:

- https://github.com/alekmaul/pvsneslib
- https://alekmaul.github.io/pvsneslib/
- https://snes.nesdev.org/wiki/Tools
- https://wiki.superfamicom.org/ (SFC Development Wiki)
- Nocash's SNES reference, `FullSnes`: https://problemkaputt.de/fullsnes.htm
