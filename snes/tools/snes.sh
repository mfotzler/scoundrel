#!/usr/bin/env bash
# Scoundrel SNES build helper.
#
# SteamOS has no system compiler or make, so everything runs in a container built
# from snes/tools/Containerfile. The PVSnesLib SDK is mounted read-write from the
# host (default: ~/pvsneslib/pvsneslib, override with PVSNESLIB_HOME).
#
#   ./snes/tools/snes.sh toolchain   # build the container image (once)
#   ./snes/tools/snes.sh test        # host tests: rules engine + headless UI
#   ./snes/tools/snes.sh rom         # build scoundrel.sfc
#   ./snes/tools/snes.sh luna [args] # play the ROM on luna: build it, convert
#                                    # the symbols, `luna test snes/tests`
#   ./snes/tools/snes.sh mutation    # every wrong rule in tools/mutants.tsv,
#                                    # through the host tests (~90s)
#   ./snes/tools/snes.sh fmt         # clang-format over the port's C (in the container)
#   ./snes/tools/snes.sh fmt-check   # the same, as a gate: fails on unformatted C
#   ./snes/tools/snes.sh clean       # remove build artifacts
set -euo pipefail

IMAGE=${IMAGE:-scoundrel-toolchain}
SDK=${PVSNESLIB_HOME:-$HOME/pvsneslib/pvsneslib}
LUNA=${LUNA:-luna}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SNES="$ROOT/snes"

# podman is the assumption (it is what SteamOS ships); machines with only the
# docker CLI are equally able to run the image, and the two take the same
# `build`, `run --rm -v ... -w ... -e ... image cmd` spells. The one real
# difference is SELinux: podman needs the volume labelled :Z, docker has no such
# label, so the mount spec is built here rather than written out at each call.
RUNTIME=${RUNTIME:-$(command -v podman >/dev/null && echo podman || echo docker)}
# The mount is the repository root, not snes/: the engine is one copy in common/src/game, and both
# the ROM build and the host suite compile it (research/common-library/). So the workdir says which
# port is being built - /src/snes for the ROM, /src/snes/test for the suite - while the tree the
# compiler sees is the whole project.
case "$RUNTIME" in
    podman) MOUNT_VOL="$ROOT:/src:Z" ;;
    docker) MOUNT_VOL="$ROOT:/src" ;;
    *) echo "RUNTIME=$RUNTIME: need podman or docker"; exit 1 ;;
esac
SDK_VOL="$SDK:/opt/pvsneslib"
[ "$RUNTIME" = podman ] && SDK_VOL="$SDK_VOL:Z"

# Runs make in the image: `in src` (the ROM build, which needs the SDK mounted)
# or `in test` (the host test suite, which needs nothing but the tree).
in_container() {
    local wd=$1
    shift
    if [ "$wd" = src ]; then
        [ -d "$SDK" ] || { echo "PVSnesLib not found at $SDK — set PVSNESLIB_HOME"; exit 1; }
        "$RUNTIME" run --rm -v "$MOUNT_VOL" -v "$SDK_VOL" -w /src/snes \
            -e PVSNESLIB_HOME=/opt/pvsneslib "$IMAGE" "$@"
    else
        "$RUNTIME" run --rm -v "$MOUNT_VOL" -w /src/snes/test "$IMAGE" "$@"
    fi
}

usage() {
    sed -n '2,17p' "${BASH_SOURCE[0]}"
    exit 1
}

cmd=${1:-}

case "$cmd" in
toolchain)
    # The file is named Containerfile (podman's spelling); docker only reads
    # Dockerfile by default, and -f names it for both.
    "$RUNTIME" build -t "$IMAGE" -f "$SNES/tools/Containerfile" "$SNES/tools"
    ;;
test)
    echo "# $RUNTIME"
    in_container test make test
    ;;
rom)
    echo "# $RUNTIME"
    in_container src make "${@:2}"
    ;;
luna)
    # Play the ROM on luna. The ROM first (luna reads wlalink's .sym in the
    # sectioned spelling, so tools/sym2luna.py converts it), then the manifests.
    # `--update` recaptures a manifest's fbhash / VRAM block after an intended
    # change; `--only room` runs one test. luna is a host binary, not a
    # container one: LUNA=luna ./snes/tools/snes.sh luna
    echo "# $RUNTIME"
    in_container src make
    python3 "$SNES/tools/sym2luna.py" "$SNES/scoundrel.symfull" "$SNES/scoundrel.luna.sym"
    "$LUNA" test "$SNES/tests" "${@:2}"
    ;;
mutation)
    # Not a container command: the gate compiles the host tests, with the host compiler and node.
    # The container is the ROM's toolchain; this gate is about the rules.
    # MUTATE_GATE=rules-test ./snes/tools/snes.sh mutation runs one layer of the tests.
    node "$SNES/tools/mutate.mjs" "${@:2}"
    ;;
fmt|fmt-check)
    # In the container: SteamOS has no clang-format, and the image carries it (tools/Containerfile).
    # Rebuild the image once after the image gains the package: ./snes/tools/snes.sh toolchain
    echo "# $RUNTIME"
    in_container src make "$cmd"
    ;;
clean)
    in_container src make clean
    in_container test make clean
    ;;
*)
    usage
    ;;
esac
