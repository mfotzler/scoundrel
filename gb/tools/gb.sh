#!/usr/bin/env bash
# Scoundrel Game Boy build helper.
#
#   ./gb/tools/gb.sh test        # the host suites: rules, screens on the mock, scenarios, sync
#   ./gb/tools/gb.sh gate        # the three suites a mutant has to fail
#   ./gb/tools/gb.sh art         # regenerate the tile set, then check it
#   ./gb/tools/gb.sh seed-probe  # what a seed changes, over the engine copy
#   ./gb/tools/gb.sh mutation    # every wrong rule, through the gate (~10 min)
#   ./gb/tools/gb.sh rom         # the build manifest the cartridge ROM is made from
#   ./gb/tools/gb.sh shot SHOT   # a screenshot, decoded back into tiles and text (--expect TEXT)
#   ./gb/tools/gb.sh clean
#
# Nothing here installs a compiler. The suites need a host cc, make, node and python3; SteamOS has
# node and python3 and no cc, so when cc is missing the suites run in the same container image the
# SNES port builds (snes/tools/Containerfile), with the fixtures mounted where the test Makefile
# looks for them. The ROM itself is never built here: it is built by romdev's bundled SDCC (its
# sm83 port), and `rom` prints the manifest that build takes.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
GB="$ROOT/gb"
IMAGE=${IMAGE:-scoundrel-toolchain}
RUNTIME=${RUNTIME:-$(command -v podman >/dev/null && echo podman || echo docker)}

usage() {
    sed -n '2,18p' "${BASH_SOURCE[0]}"
    exit 1
}

# Suites in a container, with the shared scenarios visible at the path the Makefile names
# (../../snes/fixtures/cases.txt from /src/test, which is /fixtures in the container).
suites() {
    local target=$1
    shift
    case "$RUNTIME" in
        podman) local vol="$GB:/src:Z" fx="$ROOT/snes/fixtures:/fixtures:Z" ;;
        docker) local vol="$GB:/src" fx="$ROOT/snes/fixtures:/fixtures" ;;
        *) echo "RUNTIME=$RUNTIME: need podman or docker, or put cc on PATH"; exit 1 ;;
    esac
    "$RUNTIME" run --rm -v "$vol" -v "$fx" -w /src/test "$IMAGE" make "$target" "$@"
}

run_suites() {
    local target=$1
    shift
    if command -v cc >/dev/null 2>&1; then
        make -C "$GB/test" "$target" "$@"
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
    python3 "$GB/tools/make_art.py"
    python3 "$GB/tools/check_art.py"
    ;;
seed-probe)
    if command -v cc >/dev/null 2>&1; then
        cc -std=c99 -Wall -Wextra -Werror -O1 -I"$GB" -I"$GB/src/game" \
            "$GB/tools/seed_probe.c" "$GB"/src/game/*.c -o "$ROOT/build/gb_seed_probe"
        "$ROOT/build/gb_seed_probe"
    else
        case "$RUNTIME" in
            podman) vol="$GB:/src:Z" ;; docker) vol="$GB:/src" ;;
        esac
        "$RUNTIME" run --rm -v "$vol" -w /src/tools "$IMAGE" sh -c \
            'cc -std=c99 -Wall -Wextra -Werror -O1 -I.. -I../src/game seed_probe.c ../src/game/*.c -o /tmp/probe && /tmp/probe'
    fi
    ;;
mutation)
    # Not a container command: the gate compiles the host suites, with the host compiler and node.
    # MUTATE_GATE=rules-test ./gb/tools/gb.sh mutation runs one layer of the tests.
    node "$GB/tools/mutate.mjs" "${@:2}"
    ;;
rom)
    # The cartridge is built by romdev, whose WASM toolchain carries SDCC's sm83 port: no host
    # compiler is involved, and the manifest below is the whole recipe. SDCC links an empty
    # cartridge header, so the manifest names a post-build step - patch_title.mjs - and this prints
    # it, then verifies the ROM in the tree against it. A ROM that has not had the step run fails
    # here, which is the point: the header is what makes the image a cartridge.
    node "$GB/tools/gb_rom.mjs"
    if [ -f "$GB/scoundrel.gb" ]; then
        node "$GB/tools/patch_title.mjs" --check
    fi
    ;;
shot)
    # A screenshot read as pictures. frame({op:'verify'}) counts pixels and is true for a screen
    # whose letters are missing; the staged map reads back perfectly; the tiles in VRAM read back
    # correctly. Matching every 8x8 cell against assets/art.h is the check that sees the holes.
    node "$GB/tools/screen_text.mjs" "${@:2}"
    ;;
clean)
    if command -v cc >/dev/null 2>&1; then
        make -C "$GB/test" clean
    else
        suites clean
    fi
    ;;
*)
    usage
    ;;
esac
