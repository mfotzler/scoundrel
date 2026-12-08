# Verdict: yes, and here is the shape of it

## Short answer

Scoundrel is an unusually good candidate for a 16-bit console port: it is a turn-based card game with integer-only rules, no realtime requirement, no physics, no assets to speak of, and a total live state that fits in a few hundred bytes. Nothing about it needs the SNES co-processors. It is also a small enough game that a port is measured in weeks, not months, once the toolchain is set up.

The catch is what does not carry over:

- No source code ships. TypeScript does not compile to 65816 machine code, so the game logic is a rewrite in C (or assembly), guided by `README.md` as the specification and by our unit tests as the oracle.
- No UI ships. A terminal is a line-oriented, unbounded-text, keyboard-buffered device. The SNES has a 256x224 tile framebuffer, a 16-direction gamepad polled at 60 Hz, and no notion of a text line. Our UI module becomes a tile-mode menu with a cursor, which is a design job, not a translation.
- The mutation-test gate does not follow us. Stryker has no 65816 mutant generator. The C port gets unit tests (host-side) plus golden outputs from the TypeScript tests, not mutation coverage.

## The recommended path

Re-implement `src/game` in C on top of PVSnesLib, keep the TypeScript module as the executable specification, and generate the gamepad UI as a set of fixed screens.

Why this specific combination:

- PVSnesLib bundles its own toolchain (`816-tcc` C compiler plus linker), so there is nothing to license, nothing to cross-compile by hand, and it ships examples for backgrounds, sprites, controller input and SPC700 music. MIT licence, active community, games shipped on it.
- Our rules are pure functions on immutable state in TypeScript. That maps cleanly onto plain C structs and free functions, and it maps cleanly onto host-side unit tests: the same test vectors can drive both implementations.
- Because the logic is deterministic, we can make the two implementations agree exactly by exporting the shuffle seed and the card order from the TypeScript tests as golden fixtures. That is how the C port gets tested before it has any graphics.

The other options, and why they lose:

| Option                                            | Why it loses for us                                                                                                                                                                     |
| ------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Stay in TypeScript, run it on SNES-class hardware | There is no 65816 JavaScript engine we could run a Node ESM module in. Retrochip-class devices (ARM Linux) are a different question, and there the port is nearly free.                 |
| Official Nintendo SDK                             | DOS-era, assembly-only (`IS65`, `asm816`), needs the licence and the NDA, and the surviving tools are a sound pipeline more than a C toolchain.                                         |
| ca65 assembly only (`sneskit`, `libSFX`)          | Best-in-class assembler, but hand-writing a 65816 version of our rules and UI is a rewrite with no test leverage, and our TS suite stops being the specification in any mechanical way. |
| cc65                                              | cc65's C compiler targets the 6502 (NES); for 65816 it is an assembler. Attractive and wrong for this target.                                                                           |
| C# via DotnetSnes                                 | Interesting proof that high-level languages target the SNES now. Too young, and it buys us a second UI abstraction on top of a tile renderer we have to design anyway.                  |

## What I would tell you to spend the time on

Roughly a fifth of the effort is the logic port (it is small, and we already have its tests written). The other four fifths is the UI as tiles, the art and fonts for 44 cards plus menus, and the parts of SNES programming that are not programming — palettes, tile maps, VRAM budgets, flashing a cartridge. That is the honest shape of the project: this is a graphics-and-inputs port with a one-day logic port stapled to the front of it.

Two things we keep exactly as they are: the rules (the README _is_ the port's specification) and the discipline of writing the rules before the graphics. Everything else is on the other side of the port.

## Sources

- PVSnesLib README (features, bundled `816-tcc` toolchain, MIT, examples): https://github.com/alekmaul/pvsneslib
- SNESdev wiki tool list (assemblers, C compilers, frameworks, graphics and audio tools): https://snes.nesdev.org/wiki/Tools
- Leaked official Nintendo (Intelligent Systems) SNES SDK, assembly-only tools and file formats: https://www.retroreversing.com/super-famicom-snes-sdk
- `sneskit` (ca65-based SNES SDK, Jan 2025 edition, MIT): https://github.com/mukunda-/sneskit
