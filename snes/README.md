# Scoundrel for the Super Nintendo

Homebrew port of the terminal game to a SNES cartridge. The rules come from `README.md` in
the project root, the TypeScript implementation in `src/game` is the design document and the
source of the shared test scenarios, and the research in `research/` explains why the port is
shaped the way it is. Read `research/README.md` first.

## Layout

| Path                 | What lives there                                                                                                                                                                                                                     |
| -------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `src/`               | Game logic in C. One module per rule, same names and meaning as `src/game`: `cards`, `deck`, `dungeon`, `player`, `game`. Pure logic only: no hardware, no drawing, no `pvsneslib.h`.                                                |
| `cart/`              | The cartridge shell: `main.c` lays out the screen and the pad, and `tiles.h` is the generated tiles it draws. The only files that may include `pvsneslib.h`, and the only ones the ROM build stages into `src/cart` (see `snes.mk`). |
| `art/`               | `tiles.txt`: every tile and every color of the cartridge, as ASCII art. `cart/tiles.h` is generated from it by `node snes/tools/tiles.mjs`.                                                                                          |
| `tests/`             | Host-side unit tests for the logic plus the scenario runner. These build with the host compiler, not the 65816 toolchain.                                                                                                            |
| `fixtures/cases.txt` | Shared test scenarios. The same file drives the TypeScript tests (`tests/snes-fixtures.test.ts`) and the C tests (`make -C snes test`). This is the test oracle that replaces mutation testing.                                      |
| `tools/`             | Fixture and art tooling: regenerating the fixture checksum, and compiling `art/tiles.txt` into `cart/tiles.h`.                                                                                                                       |
| `research/`          | The port research, findings and open questions.                                                                                                                                                                                      |

## Rules of engagement

These are not style preferences, they are what keeps a 65816 port testable:

- **Integers only.** No `float`, no `double`, no division. Health, card ranks, damage, the score:
  all fit in 8 or 16 bits. The shuffle takes an integer index straight out of the RNG, and the RNG
  is a 16-bit xorshift, not the float LCG the TypeScript uses.
- **Fixed sizes, no allocation.** The deck is a 44-card array, the room 4, the engagement list 3,
  the weapon's attached monsters are capped by the cards in play. Nothing is `malloc`ed, nothing is
  freed, there is no recursion.
- **No side effects in the logic.** Every rule function takes the state by value and writes a
  result. Mutating the input is only allowed through the out parameter.
- **State is handed back, never returned.** An aggregate (a deck, a dungeon, a player, a game) is
  never a return value and never a local in a function that also takes one by value, and a function
  that hands one on names it in a local first. The 65816 assembler addresses a stack frame through
  one label with 8 bit displacements; `TOOLCHAIN.md` records the two assembler errors that were the
  measurement, and `src/rules.h` states the shape.
- **One module boundary with the hardware.** Only `snes/` may include `pvsneslib.h`. If the logic
  needs a message it returns a message id, and the UI looks up the text.
- **Every rule change needs both sides green.** `make -C snes test` and `npm test` must both pass.
  The fixture file is the arbiter; when the rules change, change `fixtures/cases.txt` first.

## Building

```sh
make -C snes test      # host compiler (any of cc, gcc, clang): logic unit tests, plus scenarios
make -C snes mutation  # prove those tests fail when a rule is wrong
node snes/tools/tiles.mjs  # regenerate cart/tiles.h after editing art/tiles.txt (host-side node)
make -C snes rom       # the ROM, needs PVSNESLIB_HOME pointing at a PVSnesLib release
```

`make -C snes rom` prints the ROM's sha256 and leaves `snes/build/rom/scoundrel.sfc`, which is what
goes into an emulator. The host build needs no SNES toolchain at all, which is the point: the rules
can be developed and tested without ever flashing a cartridge.

## Toolchain

- `PVSnesLib` release `4.8.0` (https://github.com/alekmaul/pvsneslib/releases/latest), MIT licensed,
  bundles the `816-tcc` C compiler and linker. Verified on this machine: `TOOLCHAIN.md` records the
  release, its checksum, the ROM it built and what the compiler and its assembler accept.
- The host build needs no SNES toolchain and any host compiler, and it is the build that matters day
  to day. On a machine with no compiler at all it also runs in a container; `TOOLCHAIN.md` has the
  command that was verified.
- Emulators for testing: Mesen, bsnes, Snes9x. `make -C snes rom` prints the ROM checksum, and the
  checksum is what proves the emulator ran the same bytes we built.

## Status

Rules module: `cards`, `deck`, `dungeon`, `player` and `game` are ported and covered, their
checked-in mutants are killed, and they compile and assemble for the 65816. This is the whole rules
module: the cartridge shell is what is left.

Cartridge shell: started, and it plays with graphics. `cart/main.c` lays the screen out in tiles —
the room's cards as framed art with their rank and suit, what was engaged from them, the cursor, hit
points as hearts, the weapon and what is attached to it, the cards left in the deck, and two lines
for what the last action did or why it was refused — and the pad drives it. `art/tiles.txt` is that
art as ASCII drawings and `node snes/tools/tiles.mjs` turns it into `cart/tiles.h`. `make -C snes rom`
builds `snes/build/rom/scoundrel.sfc`, and the ROM that plays now is the tile one: `TOOLCHAIN.md`
records its checksum, the VRAM it asks for, and that the last emulator run we have is the text mode
ROM before it.

Shared scenarios: `fixtures/cases.txt` is written and both sides read it. `node snes/tools/gen_fixtures.mjs`
replays its cases against the TypeScript rules and writes the state they end in, the C runner
(`tests/fixture_runner.c`) and the TypeScript test (`tests/snes-fixtures.test.ts`) both prove they read
the same bytes with the checksum at the end of the file, and both are green.

Cartridge art: the tiles are drawn, and they are the whole user interface now. The card frame, the
four suits as 16x16 icons, the font (the rank labels the rules spell, and the text the shell prints),
the cursor, the health pips and the palette are all in `art/tiles.txt`. What is left of the screen
flow is `research/port-plan.md` task 6: a title screen, an avoid confirmation, and a game over screen
that is more than the two message lines the renderer writes today.
