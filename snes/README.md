# Scoundrel for the Super Nintendo

Homebrew port of the terminal game to a SNES cartridge. The rules come from `README.md` in
the project root, the TypeScript implementation in `src/game` is the design document and the
source of the shared test scenarios, and the research in `research/` explains why the port is
shaped the way it is. Read `research/README.md` first.

## Layout

| Path | What lives there |
| --- | --- |
| `src/` | Game logic in C. One module per rule, same names and meaning as `src/game`: `cards`, `deck`, `dungeon`, `player`, `game`. Pure logic only: no hardware, no drawing, no `pvsneslib.h`. |
| `cart/` | The cartridge shell: `main.c` and rendering, the only files that may include `pvsneslib.h`. |
| `tests/` | Host-side unit tests for the logic plus the scenario runner. These build with the host compiler, not the 65816 toolchain. |
| `fixtures/cases.txt` | Shared test scenarios. The same file drives the TypeScript tests (`tests/snes-fixtures.test.ts`) and the C tests (`make -C snes test`). This is the test oracle that replaces mutation testing. |
| `tools/` | Fixture tooling: regenerating the fixture checksum so both sides can prove they agree. |
| `research/` | The port research, findings and open questions. |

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
- **One module boundary with the hardware.** Only `snes/` may include `pvsneslib.h`. If the logic
  needs a message it returns a message id, and the UI looks up the text.
- **Every rule change needs both sides green.** `make -C snes test` and `npm test` must both pass.
  The fixture file is the arbiter; when the rules change, change `fixtures/cases.txt` first.

## Building

```sh
make -C snes test    # host compiler (gcc or clang): logic unit tests + fixture run
make -C snes         # the ROM, needs PVSNESLIB_HOME pointing at a PVSnesLib release
```

The host build needs no SNES toolchain at all, which is the point: the rules can be developed and
tested without ever flashing a cartridge.

## Toolchain

- `PVSnesLib` release `4.8.0` (https://github.com/alekmaul/pvsneslib/releases/latest), MIT licensed,
  bundles the `816-tcc` C compiler and linker. Status of the toolchain spike: `TOOLCHAIN.md`.
- Emulators for testing: Mesen, bsnes, Snes9x. `make -C snes rom` prints the ROM path and its checksum,
  and the checksum is what proves the emulator ran the same bytes we built.

## Status

Logic port: `cards`, `deck`, `dungeon`, `player` and `game` are ported and covered by the host tests
and the shared fixture. The cartridge shell is a scaffold: it renders text to a tile layer and reads
the pad, but the card art, the room layout and the screen flow are open work — see
`research/port-plan.md`, tasks 4 to 6, and `research/open-questions.md` for the decisions they need.
