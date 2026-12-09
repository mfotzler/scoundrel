#!/usr/bin/env bash
# Scoundrel Game Gear build helper.
#
#   ./gamegear/tools/gg.sh test        # the host suites: rules, screens on the mock, scenarios, sync
#   ./gamegear/tools/gg.sh gate        # the three suites a mutant has to fail
#   ./gamegear/tools/gg.sh art         # regenerate the tile set, then check it
#   ./gamegear/tools/gg.sh mutation    # every wrong rule, through the gate (~10 min)
#   ./gamegear/tools/gg.sh rom         # the build manifest the cartridge ROM is made from
#   ./gamegear/tools/gg.sh shot SHOT   # a screenshot, decoded back into tiles and text (--expect TEXT)
#   ./gamegear/tools/gg.sh clean
#
# Nothing here installs a compiler. The suites need a host cc, make, node and python3; SteamOS has
# node and python3 and no cc, so when cc is missing the suites run in the same container image the
# SNES and Game Boy ports build in (snes/tools/Containerfile), with the fixtures mounted where the
# test Makefile looks for them. The ROM itself is never built here: it is built by romdev's bundled
# SDCC (its z80 port), and `rom` prints the manifest that build takes.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
GG="$ROOT/gamegear"
IMAGE=${IMAGE:-scoundrel-toolchain}
RUNTIME=${RUNTIME:-$(command -v podman >/dev/null && echo podman || echo docker)}

usage() {
    sed -n '2,13p' "${BASH_SOURCE[0]}"
    exit 1
}

# Suites in a container, with the shared scenarios visible at the path the Makefile names
# (../../snes/fixtures/cases.txt from /src/test, which is /fixtures in the container).
suites() {
    local target=$1
    shift
    case "$RUNTIME" in
        podman) local vol="$GG:/src:Z" fx="$ROOT/snes/fixtures:/fixtures:Z" ;;
        docker) local vol="$GG:/src" fx="$ROOT/snes/fixtures:/fixtures" ;;
        *) echo "RUNTIME=$RUNTIME: need podman or docker, or put cc on PATH"; exit 1 ;;
    esac
    "$RUNTIME" run --rm -v "$vol" -v "$fx" -w /src/test "$IMAGE" make "$target" "$@"
}

run_suites() {
    local target=$1
    shift
    if command -v cc >/dev/null 2>&1; then
        make -C "$GG/test" "$target" "$@"
    else
        suites "$target" "$@"
    fi
}

cmd=${1:-}

case "$cmd" in
test)
    run_suites test
    ;;
gate)
    run_suites gate
    ;;
art)
    # The generator, then the gate: a tile number that points at the wrong bitmap is silent on this
    # platform, so the check is the only thing that sees it.
    python3 "$GG/tools/make_art.py"
    python3 "$GG/tools/check_art.py"
    ;;
mutation)
    # Not a container command: the gate compiles the host suites, with the host compiler and node.
    # MUTATE_GATE=rules-test ./gamegear/tools/gg.sh mutation runs one layer of the tests.
    node "$GG/tools/mutate.mjs" "${@:2}"
    ;;
rom)
    # The cartridge is built by romdev, whose WASM toolchain carries SDCC's z80 port: no host
    # compiler is involved, and the manifest below is the whole recipe. The build writes the
    # `TMR SEGA` header and its checksum, and `rom` verifies the ROM in the tree against the
    # manifest - a ROM that has not been built from the recipe fails here, which is the point.
    node "$GG/tools/gg_rom.mjs"
    if [ -f "$GG/scoundrel.gg" ]; then
        node "$GG/tools/check_header.mjs" --check
    fi
    ;;
shot)
    # A screenshot read as pictures. frame({op:'verify'}) counts pixels and is true for a screen
    # whose letters are missing; the staged map reads back perfectly; the name table in VRAM reads
    # back correctly. Matching every 8x8 cell of the 160x144 window against assets/art.h is the
    # check that sees the holes.
    node "$GG/tools/screen_text.mjs" "${@:2}"
    ;;
clean)
    if command -v cc >/dev/null 2>&1; then
        make -C "$GG/test" clean
    else
        suites clean
    fi
    ;;
*)
    usage
    ;;
esac
