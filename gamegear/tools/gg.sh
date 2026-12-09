#!/usr/bin/env bash
# Scoundrel Game Gear build helper.
#
#   ./gamegear/tools/gg.sh test        # the host suites: rules, screens on the mock, scenarios, sync
#   ./gamegear/tools/gg.sh gate        # the three suites a mutant has to fail
#   ./gamegear/tools/gg.sh art         # regenerate the tile set, then check it
#   ./gamegear/tools/gg.sh mutation    # every wrong rule, through the gate (~10 min)
#   ./gamegear/tools/gg.sh rom         # the build manifest the cartridge ROM is made from, and the header check
#   ./gamegear/tools/gg.sh shot SHOT   # a screenshot, decoded back into tiles and text (--expect TEXT)
#   ./gamegear/tools/gg.sh format SHOT # which of the five tile byte layouts the VDP is reading (--expect PLANAR)
#   ./gamegear/tools/gg.sh probe PAGE  # a $D100 probe dump, decoded through the page's own offset table
#   ./gamegear/tools/gg.sh cram CRAM   # a gg_cram dump, against assets/art.c's palette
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
    # compiler is involved, and the manifest below is the whole recipe. The link writes a `TMR
    # SEGA` window, its own region/size byte and a checksum that is not the sum, and it leaves the
    # Game Gear's signature bytes empty - so the manifest names a post-build step, gg_header.mjs,
    # and `rom` verifies the ROM in the tree against it. A ROM that has not had the step run fails
    # here, which is the point: the header is what makes the image a Game Gear cartridge.
    # `--json-out` first, so the handoff file the agent that drives romdev reads is this tree's
    # recipe: it is a build artifact, and a stale one names sources the migration deleted - it did,
    # on 2026-12-09, naming `gamegear/src/game/*.c` after the engine moved to `common/src/game`.
    node "$GG/tools/gg_rom.mjs" --json-out
    node "$GG/tools/gg_rom.mjs"
    if [ -f "$GG/scoundrel.gg" ]; then
        node "$GG/tools/gg_header.mjs" --check
    fi
    ;;
shot)
    # A screenshot read as pictures. frame({op:'verify'}) counts pixels and colours and is true for
    # a screen whose letters are missing and for a screen whose hearts are black; the staged map
    # reads back perfectly; the name table in VRAM reads back correctly. Matching every 8x8 cell of
    # the 160x144 window - name-table column 6, row 3 - against assets/art.c is the check that sees
    # the holes.
    node "$GG/tools/gg_screen_text.mjs" "${@:2}"
    ;;
format)
    # Five byte layouts claim a Game Gear tile; one is what the VDP reads. The tool scores all five
    # against a real picture, so the answer is the picture's, not a comment's - and read the caveat
    # in the tool's header: the score compares the picture to art.c decoded under the layout being
    # scored, which the VDP decodes the same way, so a full score is guaranteed for any bytes and
    # says nothing about the art's format. That is what `art` is for: it answers the bytes to the
    # canvas the generator drew, under the layout the hardware reads.
    node "$GG/tools/gg_tile_format.mjs" "${@:2}"
    ;;
diag)
    # The diagnostic cartridge: 24 generated tiles, no game code, the same VDP setup. A 16-tile
    # palette bar (16 colours on a core reading 4bpp planar, stripes on one reading nibbles), a
    # strip of tiles that disambiguate the layouts, and $BF, $7E, the frame and START counts as
    # glyphs. Hand it to a player whose screen is garbled: if this cart is readable and
    # scoundrel.gg is not, the difference is not the VDP setup. Built by romdev from three units -
    # `diag/diag.c`, `gg_runtime.c`, `assets/art.c` - with the same manifest shape as the game:
    #   build({output:'rom', platform:'gg', language:'c',
    #          sourcesPaths: {'diag.c': 'gamegear/diag/diag.c',
    #                         'gg_runtime.c': 'gamegear/gg_runtime.c',
    #                         'assets/art.c': 'gamegear/assets/art.c'},
    #          includePaths: {gg_hardware.h, gg_runtime.h, assets/art.h,
    #                         src/ui/gg/gg_shim.h, src/ui/gg/gg_layout.h},   # both spellings
    #          crt0Path: 'gamegear/gg_crt0.s', codeLoc: 0x100,
    #          outputPath: 'gamegear/diag/scoundrel-diag.gg'})
    echo 'diag/diag.c - build it with romdev (the recipe is in this case); see' \
        'gamegear/README.md "The diagnostic cartridge"'
    ;;
probe)
    # A probe page dump (memory({op:'read', region:'system_ram', offset:0x1100, length:512})),
    # decoded through the field-offset table the cartridge itself publishes: nothing on this side
    # counts struct bytes.
    node "$GG/tools/gg_probe.mjs" "${@:2}"
    ;;
cram)
    # A CRAM dump (memory({op:'read', region:'gg_cram', offset:0, length:64})), byte for byte
    # against assets/art.c's palette, with the 4-level ramp and the bits the console discards.
    node "$GG/tools/gg_cram.mjs" "${@:2}"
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
