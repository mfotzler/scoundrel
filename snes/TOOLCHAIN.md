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

| Gate                     | Result                                                               |
| ------------------------ | -------------------------------------------------------------------- |
| `make -C snes test`      | green, `-Wall -Wextra -Werror -pedantic -std=c17`, 365 checks        |
| `make -C snes mutation`  | green, 14 of 14 cards mutants killed, source tree checksum unchanged |
| `make -C snes fmt-check` | not run yet: `clang-format` is not in the `gcc` image either         |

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
