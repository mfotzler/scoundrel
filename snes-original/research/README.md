# Research: porting Scoundrel to the Super Nintendo

Research notes on what it would take to take this TypeScript/Node project and run it as an actual SNES cartridge. Written 2026-11-28.

## Read these in order

1. [verdict.md](verdict.md) — the short answer, and the recommended path.
2. [constraints.md](constraints.md) — SNES hardware versus what Scoundrel needs, with the numbers.
3. [toolchains.md](toolchains.md) — the SDK/compilers we could actually use, and their licensing.
4. [port-plan.md](port-plan.md) — the work breakdown, effort, and what we reuse versus rewrite.
5. [open-questions.md](open-questions.md) — what we still need to settle before writing code.

## What we are porting

Scoundrel today: TypeScript on Node 26, ESM, strict, 100% unit and mutation coverage on `src/game`, terminal UI reading line-based stdin. The rules are pure functions over immutable state: a 44-card deck, a 4-card room, integer card ranks (2-14), a weapon with attached monsters, health capped at 20, and a seeded shuffle. No physics, no realtime loop, no floating point requirement, no assets.

## Summary of findings

- The rules themselves are the easy part: the whole game fits in well under 1 KB of RAM and well under a megabyte of ROM, the CPU has hardware multiply and divide registers, and none of our logic needs SuperFX, the DSP or Mode 7.
- Nothing of the current code ships as-is. TypeScript cannot run on a 65c816, so the port is a rewrite of the logic in C or 65816 assembly, with our test suite re-used as a test oracle rather than as code.
- The terminal UI is not portable at all, conceptually: no terminal, no line-oriented input, no infinite scroll. It becomes a controller-driven tile-mode menu, and the weapon question becomes a yes/no dialog. This is the biggest single chunk of work.
- The homebrew scene solved the toolchain problem in 2025: PVSnesLib (MIT, bundles its own 65816 C compiler and linker) is the practical option, with `sneskit` and `libSFX` (ca65 assembly) as the lower-level alternatives. There is no official-toolchain route for us: Nintendo's SDK was assembly-only, DOS-based and licensed under NDA.
- Real hardware needs a flash cartridge (SD2SNES/FXPAK Pro, EverDrive-SNES) or an FPGA core; emulator testing (bsnes, Mesen, Snes9x) covers most of the work and can be automated, so our existing test habits survive the port.

## Confidence and sourcing

Each document lists the sources it leans on. Claims about toolchain capabilities come from the tool's own README/wiki; claims about hardware come from the SNESdev wiki, the Wikibooks specs page and the leaked Nintendo SDK documentation. Places where I am reasoning by analogy rather than citing are flagged inline. I have not run any of these toolchains yet — nothing here is a verified build.
