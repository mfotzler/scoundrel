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
#   ./snes/tools/snes.sh sdk         # build the PVSnesLib toolchain for this CPU, into
#                                    # ~/scoundrel-snes-sdk (see tools/sdk-build.sh)
#   ./snes/tools/snes.sh luna [args] # play the ROM on luna: build it, convert
#                                    # the symbols, `luna test snes/tests`
#   ./snes/tools/snes.sh mutation    # every wrong rule in tools/mutants.tsv,
#                                    # through the host tests (~90s)
#   ./snes/tools/snes.sh fmt         # clang-format over the port's C (in the container)
#   ./snes/tools/snes.sh fmt-check   # the same, as a gate: fails on unformatted C
#   ./snes/tools/snes.sh clean       # remove build artifacts
#
# The SDK decides the cartridge's bytes, so the script names the one it uses. The
# release-zip SDK needs x86-64-v3 (AVX2); a CPU without it - measured 2026-12-10 on
# an i7-3615QM - gets SIGILL from the SDK's tools/816-opt, so `rom` stops. Build one
# at -march=x86-64-v2 with `sdk` and select it with SNES_SDK=v2:
#
#   (unset)      ~/pvsneslib/pvsneslib - the release-zip SDK, the one the ROM of record
#                came from (snes/README.md). Needs x86-64-v3.
#   SNES_SDK=v2  ~/scoundrel-snes-sdk  - this script's build, -march=x86-64-v2, so it
#                runs on a v2 CPU. Measured 2026-12-10 at 0713d15: its cartridge is
#                byte-identical to the record's, ae5cb00a…, 262 144 B.
#   PVSNESLIB_HOME=/path  wins over both.
#
# `sdk` writes to ~/scoundrel-snes-sdk at -march=x86-64-v2; SNES_SDK_OUT and
# SNES_SDK_MARCH move that directory and that -march.
set -euo pipefail

IMAGE=${IMAGE:-scoundrel-toolchain}
SDK_V2=${SNES_SDK_OUT:-$HOME/scoundrel-snes-sdk}
if [ -n "${PVSNESLIB_HOME:-}" ]; then
    SDK=$PVSNESLIB_HOME
    SDK_WHY='PVSNESLIB_HOME'
elif [ "${SNES_SDK:-prebuilt}" = v2 ]; then
    SDK=$SDK_V2
    SDK_WHY='SNES_SDK=v2, built at -march=x86-64-v2 by snes.sh sdk'
elif [ "${SNES_SDK:-prebuilt}" = prebuilt ]; then
    SDK="$HOME/pvsneslib/pvsneslib"
    SDK_WHY='the release-zip SDK, x86-64-v3'
else
    echo "SNES_SDK=$SNES_SDK: expected v2, prebuilt, or unset"
    exit 1
fi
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
    # The usage is the header comment: from the shebang line to the end of the file's prose, so a
    # line added to the header shows up here without editing a range.
    sed -n '2,/^set -euo/p' "${BASH_SOURCE[0]}" | sed '$d'
    exit 1
}

cmd=${1:-}

case "$cmd" in
toolchain)
    # The file is named Containerfile (podman's spelling); docker only reads
    # Dockerfile by default, and -f names it for both.
    "$RUNTIME" build -t "$IMAGE" -f "$SNES/tools/Containerfile" "$SNES/tools"
    ;;
sdk)
    # A toolchain for this CPU, built from the SDK's own sources at -march=$march (default
    # x86-64-v2: the result runs on a v2, v3 or v4 CPU). The image carries the builders for it -
    # cmake, flex, bison, patch, git (tools/Containerfile). The checkout is the PVSNESLIB_HOME the
    # SDK's Makefiles install into, and it lives outside the repo; it survives the container, so a
    # rebuild is incremental and `git -C "$SDK_V2" submodule status` names the pins.
    march=${SNES_SDK_MARCH:-x86-64-v2}
    label=""
    [ "$RUNTIME" = podman ] && label=":Z"
    mkdir -p "$SDK_V2"
    echo "# $RUNTIME  -march=$march -> $SDK_V2"
    "$RUNTIME" run --rm -v "$MOUNT_VOL" -v "$SDK_V2:/sdk$label" -w /src "$IMAGE" \
        bash snes/tools/sdk-build.sh /sdk "$march"
    echo "next: SNES_SDK=v2 ./snes/tools/snes.sh rom"
    ;;
test)
    echo "# $RUNTIME"
    in_container test make test
    ;;
rom)
    # The compiler is the provenance of the cartridge's bytes, so the build log names it: the SDK,
    # its 816-tcc's hash, and the ISA note the loader checks. See the record in SNES_TASKS.md.
    echo "# $RUNTIME  SDK: $SDK  ($SDK_WHY)"
    if [ -f "$SDK/devkitsnes/bin/816-tcc" ]; then
        sha256sum "$SDK/devkitsnes/bin/816-tcc" | sed 's|^|    |'
        readelf -nW "$SDK/devkitsnes/bin/816-tcc" 2>/dev/null |
            sed -n 's/.*x86 ISA needed: /    816-tcc requires x86 ISA: /p'
    fi
    echo "# $RUNTIME"
    in_container src make "${@:2}"
    ls -l "$SNES/scoundrel.sfc" | sed 's|^|    |'
    sha256sum "$SNES/scoundrel.sfc" | sed 's|^|    |'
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
