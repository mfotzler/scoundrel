# Links

Answers: **where to read the rule behind each claim in this bundle, with the spelling that resolves.**

## 0. How this table was made, and how to read it

- **Method**: `curl -A "<browser UA>" -o /dev/null -s -m 15 -w "%{http_code}" -L <url>`, run over 118 URLs
  in parallel, on **2026-12-10**, from this machine. The list is in the commit that added this file
  (`/tmp/opencode/urls3.txt` and its status output while the bundle was written).
- **`200` means the spelling resolves.** It is a statement about the URL, not about the page's content:
  nobody has read all of these.
- **`403` means the host exists and blocks bots** (nesdev and SourceForge do this to every scripted
  client). Read them in a browser. They are **not** verified by this sweep beyond "the host answers".
- **`404` means dead** for that spelling. Two are near-misses worth knowing:
  `git-scm.com/docs/gitworktree` is 404 and `git-scm.com/docs/git-worktree` is 200;
  `rgbds.gbdev.io/docs` is 200 and `rgbds.gbdev.io/docs/` was 404 in an earlier sweep.
- **A UA matters**: `6502.org` answers 404 to a plain client and 200 with a browser UA.
- **Pan Docs subpages must be probed by spelling**: the sidebar is JS-rendered, so a crawler sees nothing.
  `Rendering`, `Palettes`, `Audio`, `Interrupts`, `Memory_Map`, `Tile_Data` resolve; `Sprites`, `Objects`,
  `Tilemaps`, `Tiles`, `OAM_DMA`, `LCD`, `Registers`, `Timer`, `Serial_data_transfer` all answer **404**.
  **`gbdev.io/pandocs/single.html` is the whole book in one page** — cite that when a subpage name matters.
- Every row is a _pointer_, not a proof: the measurements in this bundle came from carts and compilers, and
  an external doc's claim is labelled as external wherever the bundle uses one.

## 1. Game Boy

| URL                                                              | Answers                                                                      | 2026-12-10 |
| ---------------------------------------------------------------- | ---------------------------------------------------------------------------- | ---------- |
| [gbdev.io/pandocs/](https://gbdev.io/pandocs/)                   | Pan Docs: the hardware reference everyone cites                              | 200        |
| [Pan Docs, one page](https://gbdev.io/pandocs/single.html)       | the whole book, greppable — the safe citation                                | 200        |
| [Rendering](https://gbdev.io/pandocs/Rendering)                  | PPU modes, HBlank/vblank windows, when a VRAM write is honoured              | 200        |
| [Tile Data](https://gbdev.io/pandocs/Tile_Data)                  | the 2bpp/4bpp planar tile layout                                             | 200        |
| [Palettes](https://gbdev.io/pandocs/Palettes)                    | DMG `BGP`/`OBP*`, CGB palette RAM and the `BCPS` auto-inc bit                | 200        |
| [Memory Map](https://gbdev.io/pandocs/Memory_Map)                | WRAM 8 KB, VRAM, OAM at `$FE00`, HRAM `$FF80-$FFFE`                          | 200        |
| [Interrupts](https://gbdev.io/pandocs/Interrupts)                | `IE`/`IF`, the vblank interrupt, `HALT` behaviour                            | 200        |
| [Audio](https://gbdev.io/pandocs/Audio)                          | the APU registers — the sound this port does not have                        | 200        |
| [gbdev.io/resources.html](https://gbdev.io/resources.html)       | the official index of GB dev resources                                       | 200        |
| [gbdev.io/guides/tools.html](https://gbdev.io/guides/tools.html) | the toolchain guide (rgbds, emulators, debuggers)                            | 200        |
| [gb-opcodes optables](https://gbdev.io/gb-opcodes/optables)      | the sm83 opcode table, machine-readable                                      | 200        |
| [gb-asm-tutorial](https://gbdev.io/gb-asm-tutorial/)             | rgbds-era asm from scratch                                                   | 200        |
| [hardware.inc](https://github.com/gbdev/hardware.inc)            | the register equates, and the version history in its header                  | 200        |
| [rgbds docs](https://rgbds.gbdev.io/docs)                        | rgbasm / rgblink / rgbfix / rgbsign — the header fields rgbfix writes        | 200        |
| [rgbds](https://github.com/gbdev/rgbds)                          | the source, and the changelog for header behaviour                           | 200        |
| [gbdk-2020 docs](https://gbdk-2020.github.io/)                   | the SDCC-based GB SDK; the `-msm83` docs (`gbdk-2020.github.io` is the site) | 200        |
| [gbdk-2020](https://github.com/gbdk-2020/gbdk-2020)              | SDK source, and SDCC examples (its `.ihx`/`.ihx` notes: ihx is ROM, not RAM) | 200        |
| [gbdev.gg8.se/wiki/](https://gbdev.gg8.se/wiki/)                 | the GB dev wiki: pinout, mappers, homebrew FAQ                               | 200        |
| [Gekkio's gbctr.pdf](https://gekkio.fi/files/gb-docs/gbctr.pdf)  | the gbctr hardware document (cited by the community, not read here)          | 200        |
| [GBEDG repo](https://github.com/hacktix/GBEDG)                   | the Game Boy Event Driven Guide, **in its repo** — see §9 for the dead site  | 200        |

## 2. SNES

| URL                                                                                              | Answers                                                                       | 2026-12-10        |
| ------------------------------------------------------------------------------------------------ | ----------------------------------------------------------------------------- | ----------------- |
| [snes.nesdev.org/wiki/Main_Page](https://snes.nesdev.org/wiki/Main_Page)                         | the SNESdev wiki: registers, OAM, DMA, HDMA, PPU memory, init code            | 403, bot-blocked  |
| [problemkaputt.de/fullsnes.htm](https://problemkaputt.de/fullsnes.htm)                           | FullSnes: the complete hardware reference, register by register               | 200               |
| [FullSnes, archived](https://web.archive.org/web/2020/https://problemkaputt.de/fullsnes.htm)     | the same, in a stable snapshot                                                | 200               |
| [6502.org, Obelisk reference](https://6502.org/users/obelisk/6502/reference.html)                | per-opcode 6502 behaviour, flags and cycles — the instruction-level reference | 200 (UA required) |
| [6502 opcodes tutorial](https://6502.org/tutorials/6502opcodes.html)                             | the same, as a tutorial with addressing-mode tables                           | 200 (UA required) |
| [pvsneslib](https://github.com/alekmaul/pvsneslib)                                               | the SDK a SNES port forks from; `libpvsneslib.a` is checked in                | 200               |
| [pvsneslib: Tips and Bugs](https://github.com/alekmaul/pvsneslib/wiki/Tips-and-Bugs)             | the SDK's own list of traps — read before writing a line of its API           | 200               |
| [pvsneslib: Write assembly code](https://github.com/alekmaul/pvsneslib/wiki/Write-assembly-code) | the calling convention for `__fastcall`, the `__preservesignature` trap       | 200               |
| [pvsneslib: Installation](https://github.com/alekmaul/pvsneslib/wiki/Installation)               | the 816-tcc / asar / luac versions it expects                                 | 200               |
| [pvsneslib: Community FAQ](https://github.com/alekmaul/pvsneslib/wiki/Community-FAQ)             | the sample-game layout the scaffold mirrors                                   | 200               |
| [sneslab.net/wiki/PVSnesLib](https://sneslab.net/wiki/PVSnesLib)                                 | the SDK's function list (the community mirror of the doxygen set)             | 200               |
| [nesdoug: what you need for snesdev](https://nesdoug.com/2020-05-07/what-you-need-snesdev/)      | a toolchain tour, and the SDK landscape (the xkas→asar changelog)             | 200               |
| [awesome-snesdev](https://github.com/Scottcjn/awesome-snesdev)                                   | a list of SNES toolchains, libraries and docs — of varying age                | 200               |
| [snes9x](https://github.com/snes9xgit/snes9x)                                                    | the core a SNES wasm cart is built from                                       | 200               |
| [forums.nesdev.org/](https://forums.nesdev.org/)                                                 | where a hardware question gets answered by people who own the chip            | 403, bot-blocked  |

The SNES wiki pages this bundle's claims point at — `OAM`, `Registers`, `CGRAM`, `Tiles`, `Tilemap`,
`HDMA`, `DMA_registers`, `Init_code`, `Reading_and_writing_PPU_memory` — all answer **403 to a scripted
client**, so they are cited by name and read in a browser. The **SPC-2600/SPC-700** pages under
`snes.nesdev.org/wiki/` were 404 in an earlier sweep, which is why the audio sections of the SNES port are
documented from pvsneslib and hUGETracker, not from that wiki.

## 3. Game Gear / Master System

| URL                                                                                                  | Answers                                                                     | 2026-12-10 |
| ---------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------- | ---------- |
| [smspower.org/Development](https://www.smspower.org/Development)                                     | the SMS/GG development index                                                | 200        |
| [VDP Registers](https://www.smspower.org/Development/VDPRegisters)                                   | every VDP register, the status port `$BF`, the vblank flag, the DMA command | 200        |
| [Getting Started](https://www.smspower.org/Development/GettingStarted)                               | the platform's own bring-up guide                                           | 200        |
| [Palette](https://www.smspower.org/Development/Palette)                                              | CRAM format: 64 bytes, 12-bit RGB, 32 entries                               | 200        |
| [Sprites](https://www.smspower.org/Development/Sprites)                                              | 64 slots, the SAT, Y+1, the per-line limit, the `$E0`/`$D0` scan-stop rule  | 200        |
| [Joypad](https://www.smspower.org/Development/Joypad)                                                | `$DC`/`$DD`/`$BF`/`$E0`, **and why START is not on the joystick port**      | 200        |
| [Game Gear Stereo](https://www.smspower.org/Development/GameGearStereo)                              | the PSG stereo register `$06` (the port writes `$7E`, not `$7F`)            | 200        |
| [Development Documents](https://www.smspower.org/Development/Documents)                              | the document shelf: official Sega manuals, the header format, Power Base    | 200        |
| [maxim: How To Program](https://www.smspower.org/maxim/HowToProgram/Index)                           | the classic SMS/GG programming guide, in chapters                           | 200        |
| [maxim: Documents Index](https://www.smspower.org/maxim/Documents/Index)                             | maxim's document set (VDP, interrupts, the header, the GG registers)        | 200        |
| [SN76489 notes](https://www.smspower.org/maxim/Documents/SN76489)                                    | the PSG chip: register format, tone/noise, the write-only latches           | 200        |
| [Music Engine Advanced Hacking](https://www.smspower.org/maxim/Documents/MusicEngineAdvancedHacking) | how a PSG driver is built — the road this port's known-bad list declines    | 200        |
| [smspower forums, Development](https://www.smspower.org/forums/viewforum.php?f=3)                    | where a VDP question gets answered                                          | 200        |

## 4. Compilers, assemblers, formatters

| URL                                                                                   | Answers                                                                         | 2026-12-10       |
| ------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------- | ---------------- |
| [sdcc.sourceforge.net/](https://sdcc.sourceforge.net/)                                | the SDCC site: downloads, manuals (`sdcc-manual.pdf` is the asm-syntax chapter) | 403, bot-blocked |
| [sdcc wiki](https://sourceforge.net/p/sdcc/wiki/FrontPage/)                           | the SDCC community front page                                                   | 403, bot-blocked |
| [wla-dx](https://github.com/vhelin/wla-dx)                                            | the z80/sm83-65816/6502 assembler family                                        | 200              |
| [cc65 docs](https://cc65.github.io/doc/)                                              | cc65's manuals, for the NES side of the family                                  | 200              |
| [ClangFormat](https://clang.llvm.org/docs/ClangFormat.html)                           | the formatter a SNES port's `fmt-check` runs                                    | 200              |
| [ClangFormat style options](https://clang.llvm.org/docs/ClangFormatStyleOptions.html) | every key in a `.clang-format`, which is what a `format` target is asserting    | 200              |
| [make manual](https://www.gnu.org/software/make/manual/)                              | `MAKEFLAGS`, `-j` behaviour, the `.NOTPARALLEL` escape hatch                    | 200              |
| [git worktree](https://git-scm.com/docs/git-worktree)                                 | the tool every byte-level A/B is built on                                       | 200              |
| [Stryker](https://github.com/stryker-mutator/stryker-js)                              | the mutation tester behind the TypeScript gate                                  | 200              |

`github.com/sdcc-compiler/sdcc` answered **404** in an earlier sweep, and zilog's z80 PDFs answer **403**:
both are documented here as "read in a browser", not cited as verified.

## 5. libretro, and the cart ABI

| URL                                                                                                            | Answers                                                                                                                                                                                  | 2026-12-10 |
| -------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------- |
| [libretro.h, master raw](https://raw.githubusercontent.com/libretro/libretro-common/master/include/libretro.h) | **the 32-bit `RETRO_DEVICE_ID_JOYPAD_*` bit field** — the vocabulary every wasm cart's input word uses. Fetch it; the enum is the pad table's source of names ([`51-pad.md`](51-pad.md)) | 200        |
| [libretro-common](https://github.com/libretro/libretro-common)                                                 | the header's home                                                                                                                                                                        | 200        |
| [docs.libretro.com/](https://docs.libretro.com/)                                                               | the API reference: input, av info, memory, the core options                                                                                                                              | 200        |
| [RetroArch](https://github.com/libretro/RetroArch)                                                             | the reference implementation, and the cheat DB (`cheats/`)                                                                                                                               | 200        |
| [gambatte-libretro](https://github.com/libretro/gambatte-libretro)                                             | the Game Boy core a GB cart is built from                                                                                                                                                | 200        |
| [Genesis-Plus-GX](https://github.com/libretro/Genesis-Plus-GX)                                                 | the SMS/GG/Genesis core a GG cart is built from (its licence file answered 429, rate-limited)                                                                                            | 200        |
| [snes9x](https://github.com/snes9xgit/snes9x)                                                                  | the SNES core                                                                                                                                                                            | 200        |
| [cartwheel-engine](https://github.com/monteslu/cartwheel-engine)                                               | the wasm cart runtime and its ABI (v4: `wc_info`, `wc_render`, `wc_step`; the ABI v5 additions are **not documented here, because nobody has read the spec**)                            | 200        |
| [romdev](https://github.com/monteslu/romdev)                                                                   | the toolchain and recompiler this bundle's tool calls come from                                                                                                                          | 200        |

## 6. The browser side

| URL                                                                                                                                                                   | Answers                                                                          | 2026-12-10 |
| --------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------- | ---------- |
| [WebAssembly spec](https://webassembly.github.io/spec/core/)                                                                                                          | the binary format, the section layout, memory pages (64 KiB each)                | 200        |
| [WebAssembly design](https://github.com/WebAssembly/design)                                                                                                           | the design docs, incl. the JS-API limits (a string returned across the boundary) | 200        |
| [MDN: WebAssembly](https://developer.mozilla.org/en-US/docs/WebAssembly/JavaScript_interface)                                                                         | `compile`, `Instance`, the import object                                         | 200        |
| [MDN: WebAssembly.Memory](https://developer.mozilla.org/en-US/docs/WebAssembly/JavaScript_interface/Memory)                                                           | `buffer`, growth, and why you take it off the instance                           | 200        |
| [MDN: Instance](https://developer.mozilla.org/en-US/docs/WebAssembly/JavaScript_interface/Instance)                                                                   | exports, memory                                                                  | 200        |
| [MDN: compile](https://developer.mozilla.org/en-US/docs/WebAssembly/JavaScript_interface/compile)                                                                     | the async compile path, and its failure modes                                    | 200        |
| [MDN: canvas](https://developer.mozilla.org/en-US/docs/Web/API/HTMLCanvasElement)                                                                                     | the canvas, `width`/`height` (native resolution, CSS scale)                      | 200        |
| [MDN: putImageData](https://developer.mozilla.org/en-US/docs/Web/API/CanvasRenderingContext2D/putImageData)                                                           | the RGBA byte order, and why a BGRA cart needs a swap                            | 200        |
| [MDN: ImageData](https://developer.mozilla.org/en-US/docs/Web/API/ImageData)                                                                                          | the buffer format you reuse every frame                                          | 200        |
| [MDN: Web Audio](https://developer.mozilla.org/en-US/docs/Web/API/Web_Audio_API)                                                                                      | the audio graph, sample rates, the user-gesture rule                             | 200        |
| [MDN: AudioWorklet](https://developer.mozilla.org/en-US/docs/Web/API/AudioWorklet)                                                                                    | the low-latency path a cart's audio buffer wants                                 | 200        |
| [MDN: Gamepad API](https://developer.mozilla.org/en-US/docs/Web/API/Gamepad_API)                                                                                      | polling, `gamepadconnected`, the button order                                    | 200        |
| [MDN: getGamepads](https://developer.mozilla.org/en-US/docs/Web/API/Navigator/getGamepads)                                                                            | the per-frame poll (events are not a controller state)                           | 200        |
| [MDN: requestAnimationFrame](https://developer.mozilla.org/en-US/docs/Web/API/Window/requestAnimationFrame)                                                           | the clock, tab-hidden behaviour, why you need an accumulator                     | 200        |
| [MDN: Content-Encoding](https://developer.mozilla.org/en-US/docs/Web/HTTP/Headers/Content-Encoding)                                                                   | serving gzip/brotli for a 1.16 MB transfer                                       | 200        |
| [MDN: COOP](https://developer.mozilla.org/en-US/docs/Web/HTTP/Headers/Cross-Origin-Opener-Policy) and [web.dev's COOP+COEP guide](https://web.dev/articles/coop-coep) | the isolation headers, and what they break, if you need `SharedArrayBuffer`      | 200        |
| [MDN: SharedArrayBuffer](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/SharedArrayBuffer)                                          | the requirement for threads — the `Web/API/SharedArrayBuffer` spelling is 404    | 200        |
| [Emscripten](https://emscripten.org/)                                                                                                                                 | the wasm toolchain a core is built with, its memory model, and its audio layers  | 200        |
| [wasm-bindgen](https://github.com/rustwasm/wasm-bindgen)                                                                                                              | the JS bridge, if your core is Rust                                              | 200        |

## 7. Repo tooling, CI, style

| URL                                                                                              | Answers                                                                                                                      | 2026-12-10 |
| ------------------------------------------------------------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------- | ---------- |
| [TypeScript docs](https://www.typescriptlang.org/docs/)                                          | the compiler the `typecheck` step runs                                                                                       | 200        |
| [ESLint docs](https://eslint.org/docs/latest/)                                                   | the lint layer; `npx eslint .` prints a config-deprecation warning, as noted in [`10-repo-scaffold.md`](10-repo-scaffold.md) | 200        |
| [Vitest guide](https://vitest.dev/guide/)                                                        | the test runner every `npm run check` count in this bundle came from                                                         | 200        |
| [Prettier docs](https://prettier.io/docs/)                                                       | the formatter that owns the markdown in this bundle — and the `--check` idempotency rule                                     | 200        |
| [Prettier repo](https://github.com/prettier/prettier)                                            | release notes; the version in `package.json` is the one that owns your diffs                                                 | 200        |
| [GitHub Actions](https://docs.github.com/en/actions)                                             | the CI layer that runs the gate table, not a bespoke script                                                                  | 200        |
| [Podman docs](https://docs.podman.io/en/latest/) and [podman.io/docs](https://podman.io/docs)    | the container the SNES toolchain image (and the handheld test suites) run in                                                 | 200        |
| [semver.org](https://semver.org/)                                                                | the version pinning of a toolchain that moves ROM bytes                                                                      | 200        |
| [SPX: SPDX license expressions](https://spdx.github.io/spdx-spec/v2.3/SPDX-license-expressions/) | how to read the `GPL-2.0-only AND MIT` an emulator core states about itself                                                  | 200        |
| [SPDX license list](https://spdx.org/licenses/)                                                  | the identifiers in a cart's licence field                                                                                    | 200        |

## 8. Licences worth reading before line one

A wasm cart built from an emulator core **is a derivative of that core**, and the cart carries its own
licence statement (see [`50-wasm-cart.md`](50-wasm-cart.md) §0). Read the licence of every core you link:

| Core                     | Statement in the cart (measured 2026-12-10 from the section's own text)             | Upstream text                                                                                                                                                   |
| ------------------------ | ----------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| gambatte (Game Boy)      | `GPL-2.0-only AND MIT`, with a source-offering term                                 | [gambatte-libretro `COPYING`](https://github.com/libretro/gambatte-libretro/blob/master/COPYING) (200), [GPL-2.0](https://opensource.org/license/gpl-2-0) (200) |
| Genesis Plus GX (SMS/GG) | `LicenseRef-GenesisPlusGX AND LGPL-2.1-or-later`, and the **non-commercial** clause | [LGPL-2.1](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html) (200); the repo's own licence file answered **429** to this sweep                           |
| snes9x (SNES)            | `LicenseRef-snes9x AND LGPL-2.1-or-later`, and the **non-commercial** clause        | [snes9x `LICENSE`](https://github.com/snes9xgit/snes9x/blob/master/LICENSE) (200)                                                                               |

Scoundrel read these from the cart's own `romdev.recompile` section and **did not read the toolchain's
`LICENSES/` directory** — record which of the two you read, and say which you did not.

## 9. Dead ends: do not cite these

Measured 2026-12-10 (and in the earlier sweeps recorded in `research/wasm-emulators/README.md`), all **404**:

- **GB**: `gbdev.io/gb-edg/`, `gbdev.io/gb-faq/`, `gbdev.github.io/gb-edg/`, `hacktix.github.io/GBEDG/`,
  `gbedg.xyz`, `gbdev.gg8.se/wiki/articles/The_GB_FAQ`, `gbdev.gg8.se/wiki/articles/GB_Dev`,
  `github.com/borgar/gbdoc`, and the Pan Docs subpages listed in §0. The GBEDG content lives in the
  **repo** (`github.com/hacktix/GBEDG`, 200).
- **SNES**: `snes.nesdev.org/wiki/{Colors,APU,SFX,SPC_2800}`, `www.nesdev.org/wiki/SNES_development`,
  `www.nesdev.org/odma.html`.
- **SMS/GG**: `smspower.org/maxim/Programing`, `smspower.org/Development/VDP`,
  `smspower.org/maxim/Documents/{VDPRegisters,SMSVDP,PSGPrograming,SMSPrograming,Programming,GGDocuments}`,
  `smspower.org/Documents`, `smspower.org/Documents/GameGear`, `smspower.org/13455`,
  `smspower.org/pub/lib/smssms.txt`, `dev.engineering/sega`, `z80.info` (unreachable).
- **Tools and runtimes**: `github.com/sdcc-compiler/sdcc`, `github.com/monteslu/wasmcart`,
  `github.com/elfmap/hugetracker`, `github.com/jsummers/gbtp`, `strykermutationtesting.com`
  (unreachable; the project lives at `github.com/stryker-mutator/stryker-js`),
  `git-scm.com/docs/gitworktree`, `github.com/llvm/llvm-project/blob/main/clang/docs/ClangFormatStyleOptions.rst`,
  `developer.mozilla.org/en-US/docs/Web/API/SharedArrayBuffer`,
  `github.com/libretro/Genesis-Plus-GX/blob/master/license.txt`.

The rule that produced this list: **a citation is a spelling, and a spelling decays.** Every URL in this
bundle was resolved the day it was written; re-resolve before you trust one, and keep the dead ends named
so the next reader does not re-probe them.

## 10. Not measured, and worth measuring on your project

- **Nobody has read most of these pages.** `200` is a URL fact, not a content fact. The hardware rules in
  this bundle come from carts, compilers and emulators; where a doc is cited for a rule, it is labelled
  "external, not measured here".
- **Bot-blocked hosts** (all of §2's nesdev family, SourceForge, zilog): the sweep proves the host answers,
  nothing more.
- **The Pan Docs page inventory** (which titles exist under `/pandocs/`) was not enumerated: the sidebar is
  JS-rendered, and the 404s in §0 are probes of guesses, not a survey.
- **No page in this table has a documented version stamp.** Hardware docs drift; a claim that depends on
  a doc revision needs the revision, dated, in the claim.
- **The wasm cart ABI spec is not published as a document** this bundle found: v4 is what the carts report
  and what `52-page-host.md` checks, and v5's additions are undocumented here on purpose.
- **The libretro bit field**: `libretro.h` at `master` (the raw URL above) is the source of the _names_.
  **Which bit does what on your cart is a measurement, per core** — that is a property of your cartridge,
  not of that header ([`51-pad.md`](51-pad.md)).
