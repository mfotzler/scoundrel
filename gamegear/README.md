# SCOUNDREL

**A working gg starting point** (C (SDCC z80)) - forked from the romdev `gg/puzzle` example. It builds, runs, and renders RIGHT NOW, before you change a line.

This is SCAFFOLDING, not a finished game. The gameplay is deliberately thin - treat it as placeholder and make it yours. Its value is that the hard part is already done and working: the gg boot sequence, hardware init, and APIs are wired up correctly, so you evolve a running ROM instead of getting a long chain of fragile setup right from a blank file.

SLUICE STACK - falling-gem versus match-3 to the full contract, fit to the GG's 160x144 visible window (VIS_* offset idiom): title shell, 1P MARATHON (levels speed the fall as you clear) and 2P SIMULTANEOUS versus (P2 on PORT B via gg_joypad_read_p2 - gpgx wires the SMS second pad for GG) on two narrow side-by-side wells where cascade chains lay garbage rows on your rival. The GG-window adaptation: wells are 5 cells wide (vs the SMS's 6) so two + a centre gutter fit the 20-col window - documented in-file. Move/cycle-colour/soft-drop/hard-drop, 3+ clears in all 4 directions, gravity cascades chain for multiplied score. Fixed HUD under the GG line-IRQ split (split at full-frame scanline 47, not the SMS's 23). 12-bit CRAM palette. Hi-score persists to Sega-mapper cart RAM (verified across power-cycle on 64KB; in-session only at 32KB).

## How to make it yours

Modify ONE thing at a time and re-run the build after each change - the working game is your regression oracle (it rendered before your edit; if it stops, your last edit broke it):

```js
build({
  output: "project",
  platform: "gg",
  path: "/storage/syncthing/projects/scoundrel/gamegear",
  outputPath: "scoundrel.gg",
})
```

Use `output:"run"` to build + load + run + screenshot in one round trip. Don't start over in a blank file - retro bring-up is a chain of fragile hardware init with no partial credit; evolve this game instead, even into a very different game.

## Marker legend (read before restructuring anything)

- `/* ── HARDWARE IDIOM (load-bearing) ── */` - this code dodges a documented hardware footgun (the comment says which). **Reshape your gameplay around these regions**; if you must change one, read the cited TROUBLESHOOTING entry first. Each block's header lists what it needs (interrupt hooks, memory regions, register modes) - that's also what a transplant into another game must satisfy.
- `/* ── GAME LOGIC (clay) ── */` - enemy patterns, scoring, art, tuning. **Reshape freely** - this is where your game happens.

Need a technique this game doesn't have (another example does)? `examples({op:"show", example:"<platform>/<name>", technique:"..."})` extracts that example's marked block with its dependency header - graft it here instead of rewriting it.

## Files

- `main.c` - the game. Title screen, game loop, all the GAME LOGIC clay.
- `gg_crt0.s` - startup assembly (reset/interrupt vectors, RAM init; routed as the crt0 by the project build). **Load-bearing**: replacing a bundled crt0 once black-screened every project on a platform for a month. Edit with the platform TROUBLESHOOTING doc open.
- `gg_hw.h` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `vdp_init.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `load_palette.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `load_tiles.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `vblank_wait.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `joypad_read.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `sprite_table.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `gg_sfx.h` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `gg_sfx.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `gg_music.h` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.
- `gg_music.c` - runtime library (rendering/input/sound helpers the game calls). Yours to extend; the HARDWARE IDIOM markers inside say which parts are load-bearing.

Every byte that compiles into your ROM is in this directory. If you move the repo somewhere else, you don't need to install anything from romdev to rebuild it - the compiler binaries are the only external dependency.

## SDCC is C89

Compiles **C89**, not C99/C11. Stick to:
- Declare loop variables at the top of blocks: `uint8_t i; for (i = 0; ...) { ... }`.
- All declarations at the top of every block - no mixed declarations + code.
- No designated initializers, no compound literals, no `//` line comments in some places.

<details>
<summary>Alternative: build from a hand-specified source manifest (when compiling edited loose source, not a project dir)</summary>

```js
build({
  output: "run",
  platform: "gg",
  sourcesPaths: {
    "main.c": "main.c",
    "vdp_init.c": "vdp_init.c",
    "load_palette.c": "load_palette.c",
    "load_tiles.c": "load_tiles.c",
    "vblank_wait.c": "vblank_wait.c",
    "joypad_read.c": "joypad_read.c",
    "sprite_table.c": "sprite_table.c",
    "gg_sfx.c": "gg_sfx.c",
    "gg_music.c": "gg_music.c",
  },
  includePaths: {
    "gg_hw.h": "gg_hw.h",
    "gg_sfx.h": "gg_sfx.h",
    "gg_music.h": "gg_music.h",
  },
  frames: 240,
})
```
</details>

## Inspecting + playtesting

- Byte level: `memory({op:"read"})`, `sprites({op:"inspect"})`, `palette({source:"live"})`, `background({view:"rendered"})`.
- No-vision render health: `frame({op:"verify"})` - "is the game actually rendering?" in one call.
- Human eyes: `playtest({op:"open"})` - a live window that follows your rebuilds; the emulator stays available to every other tool.
