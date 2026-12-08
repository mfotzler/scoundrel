# Toolchains we could actually use

The SNES is a 65816 target with no official-toolchain licence route for us, so this is a survey of homebrew toolchains plus one historical footnote. Nothing below was built by me for this project — read it as a shortlist, not as verified builds.

## Recommended: PVSnesLib (C, MIT)

- What it is: "Programmer Valuable Snes Library", a homebrew development kit for SNES games in C or assembly, MIT licensed, started in 2012 on top of Ulrich Hecht's earlier `snes-sdk`.
- Toolchain: bundles a C compiler and linker (`816-tcc`) plus the library sources. Release archives for Windows, Linux and macOS, a Docker build, a VS Code template. `PVSNESLIB_HOME` is the only required setup.
- Library coverage: tile/background loading and multiple BG modes, OAM sprite helpers, controller (and mouse/superscope) reading, SPC700 music and sound integration, HiROM/FastROM support.
- Examples: including a Mode 7 demo and a full map/platformer engine, which is the documentation for how to draw tiles and read the pad.
- Docs: https://alekmaul.github.io/pvsneslib/ plus its GitHub wiki. Community on Discord.
- Its own advice is worth repeating: it assumes you already know C, and it assumes you are willing to learn the SNES hardware. Both apply to us — the C in question is the port of `src/game`.
- Licence and provenance checked at: https://github.com/alekmaul/pvsneslib

## Assembly-first alternatives (ca65 etc.)

- `sneskit` ("SNES Development Kit, Jan 2025 edition", MIT): templates, linker regions and cartridge header tooling around the cc65 toolchain (`ca65` assembler), plus `pmage` (image to tile converter), `snesmod`/`smconv` (tracker music), `snesbrr` (BRR sound), `sneschk` (ROM header), with `bin2ca` for binary data. Explicitly "low-level": its own README points people who want C at PVSnesLib. Requires python3, make, go. Repo: https://github.com/mukunda-/sneskit
- `libSFX` (https://github.com/Optiroc/libSFX): a ca65-based SNES framework, the other mature assembly route, with `SuperFamiconv` (command line tile converter) alongside it.
- `cc65` (https://cc65.github.io/): excellent 65816 _assembler_, and its C compiler targets the 6502 — relevant for NES, not for us. Easy trap for anyone assuming "cc65 = C for SNES".
- Assemblers on the SNESdev tool list: `ca65`, `64tass`, `asar`, `bass`, `wla-dx`, `xkas-plus`, plus the historical "Free SNES Assembler". Pick by taste; ca65 has the best debugger integration (Mesen).

## C compilers that are not free-of-licence

The SNESdev tool list also carries `Calypsi` (65c816 C compiler), `vbcc` (65c816 C) and the WDC 65c02/65c816 package. Calypsi and vbcc require a paid licence for commercial use. Fine for a hobby port, worth knowing the moment someone wants to sell the cartridge.

## The official Nintendo SDK (historical, and not for us)

The leaked Intelligent Systems SDK (Nintendo's internal name for the console was SHVC) is DOS-based: `IS65` (65816 assembler), `asm816` on Sony NEWS workstations, `ISLINK`, `SHVC.EXE` debugger, memory-map notes, and a whole assembly-language music pipeline (`GAK` scores, `KANKICHI`/N-SPC sound driver, `SBN` sound binaries). Third-party SDKs of the era (Sculptured Software's `SASM`/`SLINK`, SN Systems' Psy-Q) are also assembly and cross-development kits on DOS/Unix workstations. High-level language use on retail SNES titles is real (Bubsy 2 is credited as C by Accolade people) but the surviving official toolchain is not a C toolchain we can install today. Source: https://www.retroreversing.com/super-famicom-snes-sdk

## High-level languages beyond C

`DotnetSnes` builds working SNES ROMs from C# — evidence that the "no life beyond C" rule for the SNES is weakening. It is young; I would treat it as a research interest, not a port path, for a project whose C port is already small.

## Asset, audio and test tooling we will want anyway

From the SNESdev tool list (https://snes.nesdev.org/wiki/Tools):

- Graphics: `SuperFamiconv` (PNG to tiles), `tiledpalettequant` (image to tiles plus palettes), `M1TE2`/`M8TE` tilemap editors, `SPEZ` metasprite editor, `pmage` from `sneskit`. For 44 cards and fonts, `tiledpalettequant` plus a tilemap editor is the shortest path.
- Music and sound: `snesmod`/`smconv`, `Furnace`, `SNES GSS`, the Terrific Audio Driver. Choose one and commit; the SPC700 pipeline is its own project.
- Emulators and debugging: Mesen (recommended by the wiki, actively developed, scripting and hardware-accurate), `bsnes-plus`, `no$sns`, Snes9x, ZSNES. For a turn-based game the debugger matters more than the emulator's frontend: single-stepping a card engagement on the real CPU is how SNES bugs get understood.
- Flash carts for real hardware: SD2SNES with the FXPAK Pro firmware (https://sd2snes.de/) and Krikzz's EverDrive-SNES; FPGA cores (Analogue Super NT, the community FPGA cores) are another route. Emulators cover almost everything short of "does it really run on a 1991 motherboard".

## Sources

- SNESdev wiki tool list: https://snes.nesdev.org/wiki/Tools
- PVSnesLib: https://github.com/alekmaul/pvsneslib and https://alekmaul.github.io/pvsneslib/
- sneskit: https://github.com/mukunda-/sneskit
- libSFX: https://github.com/Optiroc/libSFX
- Official SDK archaeology: https://www.retroreversing.com/super-famicom-snes-sdk
- sd2snes: https://sd2snes.de/
