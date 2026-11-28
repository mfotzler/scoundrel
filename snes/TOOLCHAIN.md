# Toolchain status

Honest status of what has been run and what has not. Update this file when a build step is verified,
not when it is merely planned.

## Host build (the rules tests): verified

The host build is what runs day to day, and it needs no SNES toolchain.

Verified 2026-11-28 with `gcc 14` in a container (`docker.io/library/gcc:14`), from the repository
root:

```sh
podman run --rm -v $PWD:/work:z -w /work --userns=keep-id docker.io/library/gcc:14 make -C snes test
podman run --rm -v $PWD:/work:z -w /work --userns=keep-id docker.io/library/gcc:14 make -C snes mutation
```

`--userns=keep-id` matters: without it the container writes its build outputs as root and the host
user cannot delete them with `make clean`.

On this machine (SteamOS, Steam Deck desktop mode) there is no C compiler in `PATH`: `cc`, `gcc` and
`clang` are all absent, and `sudo` needs a password. Either install one
(`sudo pacman -S --needed base-devel`, which brings `cc`, `make` and `gcc`) or use the container
commands above. The `Makefile` takes any host compiler: `make -C snes test CC=clang`.

Current results:

| Gate                        | Result                                                               |
| --------------------------- | -------------------------------------------------------------------- |
| `make -C snes test`         | green, `-Wall -Wextra -Werror -pedantic -std=c17`, 152045 checks     |
| `make -C snes fixture-test` | green, the 12 shared scenarios: 537 checks, and the fixture checksum |
| `make -C snes mutation`     | green, 86 of 86 mutants killed, source tree checksum unchanged       |
| `make -C snes fmt-check`    | not run yet: `clang-format` is not in the `gcc` image either         |

## Measurements behind the rules

Numbers that were measured rather than assumed, because the register and the shuffle are the two
parts of the port no one can inspect by eye on a cartridge.

| Measured                                       | Finding                                                                                                                                                                                                                                                            |
| ---------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| The 16 bit shift register's taps               | `0xB400` (taps 16, 14, 13, 11) cycles through all 65535 non zero states. The sparsest maximal taps found by brute force need four taps; the familiar `0xACCC` and `0xB34D` have no full period under this register's bit conventions.                              |
| Steps of the register spent per shuffle draw   | One byte per draw leaves every seat in the deck between 0% and 235% of its own average over 8000 deals. Seven steps or more fixes that, and 13 steps is the best of the candidates tried: every seat between 75% and 124%.                                         |
| The steps per draw and the register's period   | The number spent per draw has to be coprime with 65535 or a draw samples only part of the sequence: 15 steps spreads the index by 62%, 10 steps by 24%, 9 steps by 14%, and 13 steps, which shares nothing, by 3%.                                                 |
| A shuffle with an off by one in its swap range | Excluding the card a swap could pick for itself turns Fisher-Yates into Sattolo's algorithm, which never leaves a card where it started. About 1300 of 2000 deals do leave one, and the test that counts them is what tells that bug apart from a working shuffle. |

Nothing here is a claim about the cartridge yet: the numbers above are host measurements of the
rules module.

## SNES toolchain: verified

`PVSnesLib` is the toolchain of record (see `research/toolchains.md`), and the reason is that it
bundles its own 65816 C compiler and linker rather than needing a licensed one.

Installed 2026-11-26 and verified the same day:

| What                             | Value                                                                                                                                                                                           |
| -------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| release                          | PVSnesLib `4.8.0`, `pvsneslib_480_linux.zip`                                                                                                                                                    |
| archive sha256                   | `2ff760177c05fb1cf9f7eb33f5d430ffbac5bccaa90996d70f322f08405cee49`                                                                                                                              |
| installed at                     | `/home/deck/tools/PVSnesLib-4.8.0`                                                                                                                                                              |
| what the build of this repo uses | `devkitsnes/bin/816-tcc`, `devkitsnes/tools/816-opt`, `devkitsnes/tools/constify`, `devkitsnes/bin/wla-65816`, `devkitsnes/bin/wlalink`, `devkitsnes/snes_rules`, `pvsneslib/lib/HiROM_FastROM` |

The build runs in the same container as the host gates, with the toolchain mounted and exported:

```sh
podman run --rm -v $PWD:/work:z -v /home/deck/tools/PVSnesLib-4.8.0:/tools/pvsneslib:z \
  -w /work --userns=keep-id -e PVSNESLIB_HOME=/tools/pvsneslib docker.io/library/gcc:14 make -C snes rom
```

`make -C snes rom` builds `snes/build/rom/scoundrel.sfc`: the toolchain compiles a source next to
itself and links in the directory it is run from, and it runs a nested plain `make`, so the Makefile
stages the cartridge into `build/rom` as `Makefile`, `src` and `src/cart` and the sub-make runs there.
`snes.mk` is what is staged as that `Makefile`, and `devkitsnes/snes_rules` owns everything after
that: the compiler, `816-opt`, `constify`, the assembler, the auto generated `hdr.asm` and the link.

| ROM                            | Result                                                                                                      |
| ------------------------------ | ----------------------------------------------------------------------------------------------------------- |
| `snes/build/rom/scoundrel.sfc` | 524288 bytes, HiROM (8 banks of 64 KB), title `SCOUNDREL`                                                   |
| sha256                         | `cdb9d7dfefce8d98d07933da64b882f76e4cc013f2599c1abe4f78e238901316`                                          |
| VRAM it asks for               | 8192 bytes of tiles at words `0x1000` and `0x1800`, one 32x32 map of 2048 bytes at word `0x0000`, 16 colors |

## What 816-tcc and its assembler accept

The rules module is plain C17, and the cartridge compiler is not a plain C17 compiler. Measured by
compiling the rules modules with `816-tcc -H -F` and assembling the result with `wla-65816`:

| Construct or shape                                                                                                                                 | Finding                                                                                                                                                                                                                                                                                                |
| -------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| declarations in the first clause of a `for`                                                                                                        | rejected: the loop counter is declared before the loop instead                                                                                                                                                                                                                                         |
| `_Static_assert`                                                                                                                                   | rejected: a static check is the `SCOUNDREL_STATIC_ASSERT` macro in `src/rules.h`                                                                                                                                                                                                                       |
| declarations after a statement in a block, compound literals, struct copies, `long long`, `switch`, `//` comments, `snprintf`, `sprintf`, `sscanf` | accepted, and the toolchain's own `stdbool`, `stddef`, `stdint` and `stdio` headers are used                                                                                                                                                                                                           |
| a struct returned by value                                                                                                                         | a copy of it lands in the caller's frame, so an aggregate never is one: every deck, dungeon, player and game comes out through an out parameter                                                                                                                                                        |
| an aggregate local in a function that also takes an aggregate by value                                                                             | the frame grows past what the assembler can address: `INPUT_NUMBER: Out of 8-bit range.` then `ERROR: Couldn't parse "lda".`, which is what `wla-65816` says about `lda 141 + __game_engage_card_locals + 1,s`                                                                                         |
| an aggregate local in a function that takes no aggregate by value                                                                                  | accepted: `cart/main.c` copies `game.player.weapon` into a local inside its frame and assembles, so the rule above is about the frame the assembler has to address, not about copies                                                                                                                   |
| a function the compiler gives no frame at all, reading a parameter or handing one on                                                               | `PARSE_STACK: Unresolved reference to "__can_avoid_room_locals".` at link time: the assembler addresses a parameter through the frame label, and the compiler only emits that label for a function with a frame, so the field is named in a `volatile` local and an aggregate handed on in a plain one |

The two errors above are what the shape rules in `src/rules.h` were written against. Both are
cartridge facts, not preferences: 816-tcc is `tcc 0.9.25` with a WDC 65816 code generator
(`PVSneslib` fork), and `816-opt` has no option to switch its folding off.

`cart/main.c` met them a third time when it was written: the renderer that takes the whole game as
a parameter (`static void draw(Game game)`, reading it in a local) fails at `main.obj` with
`PARSE_STACK: Unresolved reference to "__draw_locals".`, and once that game became a plain local the
same build failed a second time with `HALT: .FAIL found.` from `wla-65816` — its own `HALT:` label on
a `.FAIL` directive, meaning the assembler met something it cannot encode. Both went away by the rule
the rules module already follows: the game, the deck-sized aggregate, lives in a file scope static
that `draw` reads, and nothing in the renderer takes one by value. Which emitted that `.FAIL` is not
isolated yet, and the cart build is the only thing that has ever shown it.

## Tile mode graphics: assembled, not run

The screen is BG1 in mode 1 (`setMode(BG_MODE1, 0)` with `bgSetDisable(1)` and `bgSetDisable(2)`):
8x8 tiles, 16 colors, no sprites. `cart/main.c` is what assembles it, and the tile bytes come from
`art/tiles.txt` through `node snes/tools/tiles.mjs` into `cart/tiles.h`. Measured against the
toolchain's own examples (`snes-examples/systems/games/breakout`, `systems/games/typeconsole`,
`graphics/Backgrounds/Mode1`) and its headers, and against the ROM build:

| Fact                                          | What it is, and where it was measured                                                                                                                                                                                                          |
| --------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| VRAM addresses are words, DMA sizes are bytes | the breakout demo DMAs its map as `dmaCopyVram(map, 0x0000, 0x800)`: 2048 bytes, which is a 32x32 map of 1024 words, and it loads tiles at word `0x1000` and `0x2000` (`dmaCopyVram(&tiles1, 0x1000, 0xF00)`, then `bgSetGfxPtr(0, 0x1000)`)   |
| a map word                                    | `tile \| palette << 10`: bits 0-9 the tile number, 10-11 the palette group, 12-13 the flips — which is why one tile can be drawn in four palettes and the font only has to be drawn once                                                       |
| a 4bpp tile                                   | 32 bytes: four bitplanes of eight rows, the LSB plane first, the leftmost pixel of a row its high bit; VRAM holds tile `n` at `gfx base + n * 8` words — the layout `snes/tools/tiles.mjs` emits and the layout the breakout tiles are         |
| a color                                       | sixteen 16 bit colors, loaded by `setPalette` (which is `dmaCopyCGram(bytes, entry, byte size)`), each `RGB5(r, g, b) = r \| g << 5 \| b << 10` — `video.h`'s own macro, and the byte order the breakout demo's `.dat` palettes are written in |
| the tile and map budget                       | 256 tiles = 8192 bytes, and the map 1024 words = 2048 bytes: the whole screen of Scoundrel fits in them, and both are DMA'd — the tiles once at boot, the map every frame during vblank                                                        |

Nothing above is a claim about what the screen shows: it is what the toolchain accepts and what the
examples do. What the screen shows is the next section's business.

## Emulation: one ROM run, and it is the text mode one

2026-11-28: the ROM built before the tile renderer — sha256
`643860052213f6d1580e0b765d4e8cb3aa14ad28743945479b1ebf29df87b4e1`, the one that draws with the
console text layer — was loaded in an emulator by the project's user, and it runs and plays. What
came back was "the rom does run but the text is pretty buggy": the console text layer is what was
buggy, and that layer is what the tile renderer above replaces. Which emulator, and on what, was not
recorded with the report.

The graphics ROM in the table above has not been run yet. It draws no console text at all, so the
report above is not a warning about it, and its first run is what proves the tiles, the palette and
the two DMAs are what `TOOLCHAIN.md` read them to be. Mesen is the recommended debugger for stepping
the rules through the real CPU; bsnes and Snes9x are the fallbacks for play testing. The pad is the
same as it was: left and right move the cursor, `A` engages a card, `B` avoids the room, `X` takes
the next room, and `Y` or `START` shuffles a new game.
