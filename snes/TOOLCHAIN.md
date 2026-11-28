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

| ROM                            | Result                                                             |
| ------------------------------ | ------------------------------------------------------------------ |
| `snes/build/rom/scoundrel.sfc` | 524288 bytes, HiROM (8 banks of 64 KB), title `SCOUNDREL`          |
| sha256                         | `643860052213f6d1580e0b765d4e8cb3aa14ad28743945479b1ebf29df87b4e1` |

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
| a function the compiler gives no frame at all, reading a parameter or handing one on                                                               | `PARSE_STACK: Unresolved reference to "__can_avoid_room_locals".` at link time: the assembler addresses a parameter through the frame label, and the compiler only emits that label for a function with a frame, so the field is named in a `volatile` local and an aggregate handed on in a plain one |

The two errors above are what the shape rules in `src/rules.h` were written against. Both are
cartridge facts, not preferences: 816-tcc is `tcc 0.9.25` with a WDC 65816 code generator
(`PVSneslib` fork), and `816-opt` has no option to switch its folding off.

## Emulation: not verified

No emulator has run a Scoundrel ROM yet. Loading `snes/build/rom/scoundrel.sfc` is the next step: the
screen it draws is the room, the pad drives it (left and right pick a card, `A` engages, `B` avoids,
`X` takes the next room, `Y` or `START` shuffles a new game). Mesen is the recommended debugger for
stepping the rules through the real CPU; bsnes and Snes9x are the fallbacks for play testing.
