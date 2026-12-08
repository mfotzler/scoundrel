#!/usr/bin/env bash
# Scoundrel SNES build helper.
#
# SteamOS has no system compiler or make, so everything runs in a podman
# container built from snes/tools/Containerfile. The PVSnesLib SDK is mounted
# read-write from the host (default: ~/pvsneslib/pvsneslib, override with
# PVSNESLIB_HOME).
#
#   ./snes/tools/snes.sh toolchain   # build the container image (once)
#   ./snes/tools/snes.sh test        # host tests: rules engine + headless UI
#   ./snes/tools/snes.sh rom         # build scoundrel.sfc
#   ./snes/tools/snes.sh luna [args] # play the ROM on luna: build it, convert
#                                    # the symbols, `luna test snes/tests`
#   ./snes/tools/snes.sh clean       # remove build artifacts
set -euo pipefail

IMAGE=${IMAGE:-scoundrel-toolchain}
SDK=${PVSNESLIB_HOME:-$HOME/pvsneslib/pvsneslib}
LUNA=${LUNA:-luna}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SNES="$ROOT/snes"

usage() {
    sed -n '2,14p' "${BASH_SOURCE[0]}"
    exit 1
}

cmd=${1:-}

case "$cmd" in
toolchain)
    podman build -t "$IMAGE" "$SNES/tools"
    ;;
test)
    podman run --rm -v "$SNES":/src -w /src/test "$IMAGE" make test
    ;;
rom)
    [ -d "$SDK" ] || { echo "PVSnesLib not found at $SDK — set PVSNESLIB_HOME"; exit 1; }
    podman run --rm -v "$SNES":/src -w /src -v "$SDK":/opt/pvsneslib \
        -e PVSNESLIB_HOME=/opt/pvsneslib "$IMAGE" make "${@:2}"
    ;;
luna)
    # Play the ROM on luna. The ROM first (luna reads wlalink's .sym in the
    # sectioned spelling, so tools/sym2luna.py converts it), then the manifests.
    # `--update` recaptures a manifest's fbhash / VRAM block after an intended
    # change; `--only room` runs one test. luna is a host binary, not a
    # container one: LUNA=luna ./snes/tools/snes.sh luna
    [ -d "$SDK" ] || { echo "PVSnesLib not found at $SDK — set PVSNESLIB_HOME"; exit 1; }
    podman run --rm -v "$SNES":/src -w /src -v "$SDK":/opt/pvsneslib \
        -e PVSNESLIB_HOME=/opt/pvsneslib "$IMAGE" make
    python3 "$SNES/tools/sym2luna.py" "$SNES/scoundrel.symfull" "$SNES/scoundrel.luna.sym"
    "$LUNA" test "$SNES/tests" "${@:2}"
    ;;
clean)
    podman run --rm -v "$SNES":/src -w /src -v "$SDK":/opt/pvsneslib \
        -e PVSNESLIB_HOME=/opt/pvsneslib "$IMAGE" make clean
    podman run --rm -v "$SNES":/src -w /src/test "$IMAGE" make clean
    ;;
*)
    usage
    ;;
esac
