# Open questions

Settling these is the difference between a plan and a build. Nothing here is a blocker for the toolchain spike (research/port-plan.md, task 1), and most can be answered by writing the first 200 lines of C or tiles.

## Design decisions we owe an answer to

1. **Resolution and screen budget.** 256x224 with four cards, a status bar, a weapon slot, a message line and a title? 512-wide modes are sharper for text but were avoided for slowdown and layer limits. Pick the resolution before drawing a single tile.
2. **How a card looks.** Rank and suit at what tile size: 8x8 icon cards, 24x24, or 32x32? Four 32x32 cards plus a status bar at 256x224 is tight, and it drives the whole asset budget. Legibility on a CRT at 32x32 is the risk.
3. **How monsters attached to a weapon are shown.** A fan of mini monster icons, a counter plus the last monster, or the weapon card tinted/damaged? The rules need "the weapon got worse" to be visible without reading a transcript.
4. **Transcript versus feedback.** Today we print "You take 4 damage." and "4 of clubs is now attached to your weapon." On the SNES that becomes a message line, an animated number over the health bar, a screen shake, a sound, or nothing. Each one is a different amount of art and code.
5. **Ranks above ten.** Jack, queen, king, ace as face tiles, as letters (J/Q/K/A font tiles), or as pips (11-14 as pips)? Same question for the number of pips we draw for suits.
6. **Monster damage from weapons that cannot be used.** Our rule is "full damage, weapon unusable". Visually: grey out the weapon, refuse the button, or show the damage and let the player learn? A card game is only as legible as its feedback.
7. **Menu and mode coverage.** We do not have a title screen, options, a score screen, sound on/off, or a how-to-play room. Console games are expected to have them.
8. **Do we ship music?** One loop through the SPC700 is a decision with an asset pipeline attached to it, and it is the easiest scope cut.

## Facts to verify when we start (not before)

- PVSnesLib's current release, its C compiler version and its examples, on our Linux box — its README warns it moves fast and asks for C fluency.
- Whether the golden-fixture harness (replaying TypeScript test vectors against the C) is easier as host-side unit tests plus a compiled C test binary, or as a ROM-driven by a debuggable test script inside an emulator (Mesen scripting). Both, ideally, one of them early.
- Minimum viable ROM size and mapper for a project this small (LoROM versus HiROM, SlowROM versus FastROM): the community default is HiROM/FastROM for comfort, not necessity. Confirm with the toolchain's templates.
- Palette and VRAM layout for a game with a handful of tile families and one font: the SnesVRAMPlanner tool on the SNESdev tool list exists precisely for this question.
- Whether we want the SPC700 at all: a silent ROM is a smaller project, and the SPC700 build is a second toolchain (SPC700 assembly) even when the main CPU is C.
- Flash cart or FPGA for real-hardware testing (SD2SNES/FXPAK Pro firmware, EverDrive-SNES, Analogue Super NT), and which of them we actually own.
- Whether the C port is licensed cleanly: PVSnesLib is MIT and its examples are usable, but any _art_ we take from elsewhere needs its own licence review, especially if we ever sell the cartridge.

## The one question worth answering before code

Is the goal a playable emulator ROM we can play tonight, or a cartridge-and-box release-quality game? The first is a toolchain spike plus the logic port plus one screen, and it is a long weekend. The second is the 3-5 weeks in `research/port-plan.md` and mostly pixel art, screen flow and hardware debugging. Same rules, same code, very different project.

## Sources

- PVSnesLib README (its own prerequisites, release process, examples): https://github.com/alekmaul/pvsneslib
- SNESdev tool list, including `SnesVRAMPlanner`, `tiledpalettequant`, `M1TE2`/`M8TE`, `SPEZ`: https://snes.nesdev.org/wiki/Tools
- SFC Development Wiki (practice-oriented hardware guidance): https://wiki.superfamicom.org/
- sd2snes/FXPAK Pro: https://sd2snes.de/
