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

| Gate                     | Result                                                           |
| ------------------------ | ---------------------------------------------------------------- |
| `make -C snes test`      | green, `-Wall -Wextra -Werror -pedantic -std=c17`, 151871 checks |
| `make -C snes mutation`  | green, 51 of 51 mutants killed, source tree checksum unchanged   |
| `make -C snes fmt-check` | not run yet: `clang-format` is not in the `gcc` image either     |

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

## SNES toolchain: not verified

`PVSnesLib` is the plan of record (see `research/toolchains.md`), and the reason is that it bundles
its own 65816 C compiler and linker rather than needing a licensed one.

Not verified: it has not been downloaded, `PVSNESLIB_HOME` has not been exported, and no ROM has been
built on this machine. `make -C snes rom` therefore reports that `PVSNESLIB_HOME` is not set, which
is the truth rather than a failure.

Pending, in the order `research/port-plan.md` task 1 puts them:

1. install a release and export `PVSNESLIB_HOME`;
2. build the example ROM and load it in an emulator, to prove the build loop before any Scoundrel
   code is written;
3. record the release version that produced each ROM, the same way `package.json` pins npm packages;
4. confirm the C compiler's dialect and any restrictions it has (the rules module is plain C17 with
   no platform headers, which is the point of keeping it that way).

## Emulation: not verified

No emulator has run a Scoundrel ROM yet. Mesen is the recommended debugger for stepping the rules
through the real CPU; bsnes and Snes9x are the fallbacks for play testing.
