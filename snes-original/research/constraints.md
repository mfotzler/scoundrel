# SNES hardware versus what Scoundrel needs

## The console

|               | Spec                                                                                                                                                                          | Scoundrel needs                                                                                                                                                                                                                                                                                               |
| ------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| CPU           | Custom 5A22 (Ricoh), 16-bit 65c816 core, variable-speed bus, theoretical peak around 3.58 MHz, with hardware multiplication and division registers                            | A few hundred integer operations per player action. Nothing per frame except input and rendering. No co-processor: no SuperFX, no DSP1, no SA-1, no CX4.                                                                                                                                                      |
| Work RAM      | 128 KB                                                                                                                                                                        | Live state: 44-card deck, 4-card room, 3-card engagement list, weapon plus attached monsters, health, one flag, RNG state. A few hundred bytes. VRAM and DMA staging will dominate, and that is a rendering concern.                                                                                          |
| Cartridge ROM | 2-32 Mbit standard, custom address decoders to 48 Mbit (Star Ocean, Tales of Phantasia); LoROM/HiROM mappers, SlowROM/FastROM                                                 | Our data is 44 cards as ranks and suits plus fonts and menu text: comfortably under a megabyte, so the mapper choice is a build decision, not a design constraint.                                                                                                                                            |
| Video         | 64 KB VRAM, 512+32 B OAM, 512 B CGRAM, 256 palette entries (BGR555), up to 256 colours on screen, 128 sprites (32 per scanline), modes 0-7 with 256x224 the common resolution | We need tiles, not sprites. A card is a 32x32 or 24x24 tile block (4 or 9 8x8 tiles), 44 unique cards plus a font plus menu chrome is a handful of 8x8 tile families. Sprites are only needed if the cards animate or are dragged. Mode 0/1 tile modes are the natural fit for the menus and the room layout. |
| Sound         | Sony SPC700 (about 1.024 MHz) with its own 64 KB shared sound RAM, 8-channel ADPCM                                                                                            | Optional. A card game can ship silent, or with one music loop and three or four samples (card flip, potion, damage, win). Music is a separate SPC700 build and asset pipeline; it is the item most likely to consume spare time.                                                                              |
| Input         | Controller ports polled at the vertical blank, 8 directions plus A/B/X/Y/L/R, mouse and superscope supported                                                                  | One player, four buttons is plenty: confirm, cancel, avoid, quit/menu. Turn-based, so no responsiveness problems and no need for precise timing.                                                                                                                                                              |

Sources: SNES specs (Wikibooks) https://en.wikibooks.org/wiki/Super_NES_Programming/SNES_Specs, SNESdev wiki https://snes.nesdev.org/wiki/SNESdev_Wiki, Wikipedia's hardware section.

## Where our current implementation meets the hardware

**Floating point is the one porting trap in our code.** Our seeded shuffle is `createRandom`: a 32-bit LCG (`state * 1664525 + 1013904281`) divided by 4294967296 to give a float in [0,1). The SNES has multiply and divide _registers_ — an 8-bit hardware multiplier and an unsigned divider — not floating point. `Math.floor(random() * (index + 1))` is a float multiply, not a bit operation, and doing it 44 times per new game is cheap on a PC and silly on a 65c816.

Fix, and it is a free win for determinism: replace the LCG-and-divide with a 16-bit xorshift or an LFSR, taking the low bits directly as an integer index. No floats, no 32-bit software multiply, no division, and the seed stays reproducible for golden tests.

**Everything else in `src/game` is already 65816-shaped.** Card ranks are 2-14 (a nibble), suits are four values (two bits), so a card packs into one byte and the 44-card deck into 44 bytes. Health is a byte capped at 20. Damage, weapon strength, monster attachment tests and the score (`hit points minus the sum of monster ranks left in the deck`, worst case 14 cards x 14 = small integers) all fit in 8 or 16 bits. There are no allocations after setup, no strings in the logic, no recursion, no exceptions on the happy path, and `InvalidAction` becomes a returned error code plus a message index for the UI to look up.

**The statelessness of our API is a gift and a problem.** Our logic functions take immutable state and return new state — no mutation, no object identity. On the SNES you do not get to return a 44-card array by value 60 times a second; you either copy fixed-size structs (cheap here, a few hundred bytes per turn) or you mutate in place in assembly. Both are fine for a turn-based game. The lesson for the port is to keep the boundary narrow: one struct in, one struct out, exactly like `Game` today.

## What the UI port is actually about

Our UI does three things that do not exist on a SNES: it prints unbounded lines of text, it reads a line of text, and it prints a running record of everything it printed.

| Terminal today                                    | SNES equivalent                                                                                                       |
| ------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------- |
| `Room: 1. 2 of hearts (potion) 2. 4 of clubs ...` | A room of 3-4 card tiles plus a cursor tile, drawn on a tile layer. Text labels become font tiles.                    |
| `Health: 17/20`                                   | Status bar: heart icon plus digits, or a 20-pip health bar.                                                           |
| `Weapon: 4 of diamonds (fought: 6 of clubs)`      | Weapon card in a fixed slot, with attached monsters as a fan of small monster icons or a counter.                     |
| `Fight 4 of clubs with your weapon? (y/n)`        | A yes/no dialog (or a two-option button prompt) with the weapon card shown next to the monster.                       |
| Numbers 1-4 to engage a card, `avoid`, `quit`     | D-pad to move the cursor, A to engage, X for avoid, Y for the menu, B to back out.                                    |
| The whole history stays on screen                 | The screen is redrawn each frame; the transcript becomes a message box or a short-lived toast.                        |
| Piping input, EOF ends the game                   | A closed terminal has no meaning. A gamepad never closes. Quitting is a menu item, and there is no such thing as EOF. |

The design consequences are real and they are the project: how a room is laid out at 256x224, how 44 cards plus fonts plus menus fit in palettes (16 colours per tile palette, 256 entries total), how attached monsters are shown without cluttering the screen, and how the transcript ("You take 4 damage.", "4 of clubs is now attached to your weapon.") is delivered — as a message line, an animated number, a screen shake, or a sound.

None of this is hard technically. All of it is new work that does not exist in the current codebase.

## Things that do not need to be worried about

- Turn-taking cost. One player action is a dozen comparisons and an array swap. On a 1.79 MHz CPU that is imperceptible, so the 60 Hz frame loop only has to render and read the pad.
- Card art volume. 44 cards, four suits, ranks 2-14 minus the eight removed red cards. That is a 13-rank font plus 4 suit pips plus maybe 44 card frames, not a sprite library.
- Saving. Nothing in the rules requires persistence. If we want a high score, 2-8 KB of SRAM/Flash is a cartridge choice, not a design problem.
- Music and sound. Both are optional add-ons with their own pipeline (SPC700 assembly, `snesmod`, trackers). Skipping them for a first vertical slice is legitimate.

## Sources

- SNES specs: https://en.wikibooks.org/wiki/Super_NES_Programming/SNES_Specs
- SNESdev wiki (hardware, modes, tools): https://snes.nesdev.org/wiki/SNESdev_Wiki
- Super Famicom Development Wiki (tile and palette practice): https://wiki.superfamicom.org/
- Our own code for the numbers above: `src/game/cards.ts`, `src/game/deck.ts` (the `createRandom` LCG), `src/game/game.ts`.
