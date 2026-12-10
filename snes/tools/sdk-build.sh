#!/usr/bin/env bash
# Builds the 64-bit PVSnesLib SDK from its own sources, for a host whose CPU cannot run the
# prebuilt release. That release needs x86-64-v3 (AVX2): measured 2026-12-10 on an i7-3615QM (AVX,
# SSE4.2, no AVX2), its `devkitsnes/bin/*` are refused by the loader with `CPU ISA level is lower
# than required` (exit 127), and `devkitsnes/tools/816-opt` dies of SIGILL, so a ROM build stops at
# `snes_rules:194: src/ui/snes/main.asm  Illegal instruction (core dumped)`.
#
# The SDK needs no libraries to build itself - 816-tcc is tcc 0.9.25 plus Ulrich Hecht's 65816 back
# end, and the 65816 tcc runtime is a prebuilt .obj under pvsneslib/lib - so one gcc is the whole
# toolchain. Run it in the port's container image, which carries that gcc:
#
#     ./snes/tools/snes.sh sdk                       # SNES_SDK_MARCH=x86-64-v2 by default
#
# The tree it builds is a PVSNESLIB_HOME: the SDK's own Makefiles install into the checkout
# (`compiler/Makefile: BIN_DIR := ../devkitsnes/bin`), and snes_rules reads the compiler, assembler,
# link editor and asset converters from there.
#
#     bash snes/tools/sdk-build.sh <sdk-dir> [march]
#
#   sdk-dir  a checkout of pvsneslib at tag 4.8.0 with its submodules; cloned here if absent, kept
#            after, so a rebuild is incremental and `git -C <sdk-dir> submodule status` names the pins
#   march    the -march of the host binaries. Default x86-64-v2: measured 2026-12-10, its drivers
#            declare `x86-64-baseline, x86-64-v2`, so they run on a v2, v3 and v4 CPU. A -v3/-v4
#            request on a CPU with no avx2 is refused below, so no v3 build has been measured here.
set -u

SDK=$(realpath -m "$1")
MARCH=${2:-x86-64-v2}

fail() {
    echo "sdk-build: $*" >&2
    exit 1
}

# A toolchain built for an ISA the build host lacks is unusable - it SIGILLs on its first call. That
# is exactly the state the prebuilt SDK is in on this machine, so the march is checked against the
# CPU before anything compiles, not after.
if [ "$MARCH" = x86-64-v3 ] || [ "$MARCH" = x86-64-v4 ]; then
    grep -q avx2 /proc/cpuinfo ||
        fail "march $MARCH on a CPU with no avx2 in /proc/cpuinfo: this build would produce a" \
            "toolchain this host cannot run. That is the prebuilt SDK's state; use x86-64-v2."
elif [ "$MARCH" != x86-64-v2 ] && [ "$MARCH" != native ]; then
    fail "march $MARCH: expected x86-64-v2, x86-64-v3, x86-64-v4 or native"
fi

CC="gcc -march=$MARCH"
export LDFLAGS=-s
# The tree this script builds is the SDK home, and pvsneslib/Makefile's first line refuses to run
# without it: `*** "Please create an environment variable PVSNESLIB_HOME ..."`.
export PVSNESLIB_HOME="$SDK"

if [ ! -f "$SDK/compiler/tcc/816-gen.c" ] || [ -z "$(ls -A "$SDK/compiler/tcc" 2>/dev/null)" ]; then
    echo "==> clone pvsneslib at tag 4.8.0, with the submodules that tag pins"
    git clone --depth 1 --branch 4.8.0 --recurse-submodules --shallow-submodules \
        https://github.com/alekmaul/pvsneslib.git "$SDK" || fail "clone failed"
fi

echo "==> provenance: the pins this build compiles"
git -C "$SDK" describe --tags
git -C "$SDK" rev-parse HEAD
git -C "$SDK" submodule status

echo "==> 816-tcc, wla-65816, wla-spc700, wlalink ($CC)"
# No configure step for tcc: the SDK's compiler/Makefile runs tcc's own configure and make, and
# `install` copies the binary into ../devkitsnes/bin.
make -C "$SDK/compiler" -j8 CC="$CC" >/dev/null || fail "the compilers did not build"
make -C "$SDK/compiler" install >/dev/null || fail "the compilers did not install"

echo "==> the SDK's 11 asset and code tools ($CC)"
# 816-opt, constify, fnt4snes, gfx2snes, gfx4snes, smconv, snesbrr, bin2txt, snestools, tmx2snes,
# snesromusage: each is a `$(CC) -o <name> ... -lm`, and `install` copies them to devkitsnes/tools.
# Serial, not -j8: the sub-Makefiles all build into one shared ../libbase.a, and at -j8 two of them
# append to it at once - measured 2026-12-10, `ar: ../libbase.a: error reading OptionParser.cpp.o:
# file truncated`, `make[2]: *** [<builtin>: ../libbase.a(StreamException.cpp.o)] Error 1`,
# `make: *** [Makefile:20: snesbrr] Error 2`. The SDK's own make says as much: `warning: -j1 forced
# in submake: resetting jobserver mode`.
make -C "$SDK/tools" CC="$CC" >/dev/null || fail "the SDK tools did not build"
make -C "$SDK/tools" install >/dev/null || fail "the SDK tools did not install"

echo "==> pvsneslib: crt0 and libc/libm/libtcc as 65816 .obj, per ROM mode and speed"
# This is the 65816 tcc runtime, the reason a self-built 816-tcc needs no tcc install prefix.
#
# No CC here, and that is load-bearing: `pvsneslib/source/Makefile` includes
# `${PVSNESLIB_HOME}/devkitsnes/snes_rules`, where `$(CC)` is **816-tcc**, and its mode flags
# (`-H` = HiROM, `-F` = FastROM) are tcc flags. A command-line `CC="gcc -march=..."` is an override
# and reaches that rule; measured 2026-12-10, gcc ran
# `gcc -march=x86-64-v2 … -Wall -c libc_c.c -H -F -o libc_c.ps`, where `-F` ate the `-o`, gcc wrote
# `libc_c.o` for the host and named `libc_c.ps` a linker input, and the stage compiled **no** 65816
# (0 `816-tcc` lines in its log) and left `pvsneslib/lib/` with no files. The host-ISA flag belongs
# to `compiler/` and `tools/`, which build native code; here the compiler is the tree's own driver.
#
# Serial, and that is not a preference. `pvsneslib/Makefile`'s `release` target loops the four
# HIROM x FASTROM modes on one recipe line (`$(MAKE) build; $(MAKE) clean;` per mode), and inside one
# iteration `source/Makefile` writes `comp_defs.asm` (the `.DEFINE HIROM`/`.FASTROM` the driver
# includes), builds, and `rm -f comp_defs.asm`. At -j8 the rm and the assembly of `hdr.asm` race:
# measured 2026-12-10, `hdr.asm:26: FIND_FILE: Could not open "comp_defs.asm"`, `ERROR: Couldn't
# parse ".include"`, `make[2]: *** [snes_rules:207: crt0_snes.obj] Error 1`. The rule that lost owns
# the mode's crt0, so that mode's library directory keeps the *previous* iteration's driver: measured
# in that tree, all four `lib/*/crt0_snes.obj` are one hash (`17785cbd…`), where the shipped
# 4.8.0 zip has four different ones (`b92f4716` LoROM_FastROM, `1115c335` HiROM_FastROM, `77bb6ae4`
# LoROM_SlowROM, `b3d52ddd` HiROM_SlowROM). A port linking LoROM_FastROM would then run a SlowROM
# driver.
#
# The stage is also checked by its output, not only its exit status: because that loop is one recipe
# line of `;`-separated sub-makes ending in `clean`, a mid-line failure is swallowed - measured, the
# top `make -C pvsneslib` exited 0 with the failure above in its stderr.
if ! make -C "$SDK/pvsneslib" >"$SDK/.pvsneslib.log" 2>&1; then
    fail "pvsneslib did not build (see $SDK/.pvsneslib.log)"
fi
grep -E "FIND_FILE:|Couldn't parse|Error [0-9]" "$SDK/.pvsneslib.log" | head -3 | sed 's/^/    /'
[ "$(grep -c "Couldn't parse" "$SDK/.pvsneslib.log")" = 0 ] ||
    fail "pvsneslib's release loop lost a mode's crt0 (comp_defs.asm race); its Makefile hides the failure, so the stage's own log is the check"
[ "$(grep -c '816-tcc' "$SDK/.pvsneslib.log")" -gt 0 ] ||
    fail "pvsneslib built no 65816 code: its log names 816-tcc 0 times (a CC override put the host compiler in $(CC)'s place)"

echo "==> checks"
# The contract is `snes_rules`: the lines that name something under `$(PVSNESLIB_HOME)` are exactly
# what the port's build execs, so the list of binaries to check is read out of that file - the check
# cannot drift from the build. 14 binaries and hdr.asm.in, measured 2026-12-10 from tag 4.8.0.
contract=$(sed -n 's|.*\$(PVSNESLIB_HOME)/\(devkitsnes/[a-z]*\)/\([A-Za-z0-9_.-]*\).*|\1/\2|p' \
    "$SDK/devkitsnes/snes_rules" | sort -u)
want=$(echo "$contract" | wc -l)
missing=
for f in $contract; do
    case "$f" in
    devkitsnes/include/*) [ -f "$SDK/$f" ] || missing="$missing $f" ;;
    *) [ -x "$SDK/$f" ] || missing="$missing $f" ;;
    esac
done
[ -z "$missing" ] || fail "snes_rules calls these and the tree does not have them:$missing"

bin=$(find "$SDK/devkitsnes/bin" -maxdepth 1 -type f ! -name '.keepme' | wc -l)
tools=$(find "$SDK/devkitsnes/tools" -maxdepth 1 -type f ! -name '.keepme' | wc -l)
modes=$(find "$SDK/pvsneslib/lib" -mindepth 1 -maxdepth 1 -type d | wc -l)
obj=$(find "$SDK/pvsneslib/lib" -name '*.obj' | wc -l)
hdr=$(find "$SDK/devkitsnes/include" -name '*.h' | wc -l)
ihdr=$(find "$SDK/pvsneslib/include" -name '*.h' | wc -l)
echo "    snes_rules calls $want; devkitsnes/bin/$bin devkitsnes/tools/$tools pvsneslib/lib modes/$modes"
echo "    .obj/$obj devkitsnes/include .h/$hdr pvsneslib/include .h/$ihdr"
# Exact on the sets that are enumerable - four drivers, eleven tools. The mode, .obj and header
# counts are printed for the record to quote; the port links LoROM_FastROM, so those two objects
# every link takes are required by name.
[ "$bin" = 4 ] || fail "devkitsnes/bin has $bin binaries, expected 4 (816-tcc, wla-65816, wla-spc700, wlalink)"
[ "$tools" = 11 ] || fail "devkitsnes/tools has $tools binaries, expected 11"
for name in crt0_snes libc libm libtcc; do
    [ -f "$SDK/pvsneslib/lib/LoROM_FastROM/$name.obj" ] ||
        fail "pvsneslib/lib/LoROM_FastROM/$name.obj is missing: the port's links need it"
done
# The driver is the one file in that set the mode changes, so "all four modes built" is only true if
# the four crt0 objects differ. The -j8 spelling of the stage above measures four identical hashes;
# the shipped zip measures four distinct ones. Distinctness is the observable form of "every mode's
# driver was assembled with its own comp_defs.asm".
crt0=$(sha256sum "$SDK"/pvsneslib/lib/*/crt0_snes.obj | awk '{print $1}' | sort -u | wc -l)
[ "$crt0" = "$modes" ] ||
    fail "pvsneslib/lib has $modes modes and only $crt0 distinct crt0_snes.obj: a mode is running another mode's driver"
echo "    crt0_snes.obj distinct across the $modes modes"

# The check that decides whether this SDK is usable here: every binary the ROM build execs runs.
# Measured 2026-12-10 against the shipped SDK on this CPU: `devkitsnes/bin/*` exit 127 with
# `CPU ISA level is lower than required` (the loader enforcing the binary's x86-64-v3 note) and
# `devkitsnes/tools/*` exit 132, SIGILL. A binary that works here prints usage and exits 1 or 255.
printf 'int main(void) { return 0; }\n' >/tmp/probe.c
for f in $contract; do
    case "$f" in devkitsnes/include/*) continue ;; esac
    rm -f /tmp/probe.ps
    if [ "$(basename "$f")" = 816-tcc ]; then
        # A real compile: 65816 codegen, not a version banner.
        "$SDK/$f" -c /tmp/probe.c -o /tmp/probe.ps
        status=$?
        [ "$status" = 0 ] ||
            fail "816-tcc did not compile a 65816 .ps (exit $status): $("$SDK/$f" -c /tmp/probe.c -o /tmp/probe.ps 2>&1 | head -1)"
        [ -s /tmp/probe.ps ] || fail "816-tcc produced an empty /tmp/probe.ps"
    else
        # No arguments: the binary prints usage and exits non-zero. That counts as a run.
        "$SDK/$f" >/dev/null 2>&1
        status=$?
    fi
    [ "$status" = 132 ] && fail "$(basename "$f") died of SIGILL: march $MARCH is wider than this CPU"
    [ "$status" = 127 ] &&
        fail "$(basename "$f") was refused by the loader (exit 127: CPU ISA level is lower than required) - its ISA note is above this CPU"
    [ "$status" -gt 128 ] && fail "$(basename "$f") was killed (status $status)"
done
rm -f /tmp/probe.c /tmp/probe.ps
echo "    all $((want - 1)) binaries snes_rules calls ran on this CPU, and 816-tcc compiled a 65816 .ps"

# The end-to-end claim: this SDK builds this port's cartridge on this CPU. It is the check that
# catches a tool the probes only ran with no arguments, and it is the ROM of record's byte claim: the
# hash it prints is what `snes/README.md` and `SNES_TASKS.md` quote.
port=${PORT_DIR:-/src/snes}
if [ -f "$port/Makefile" ]; then
    echo "==> the port's cartridge, with this SDK"
    make -C "$port" clean >/dev/null
    make -C "$port" >/dev/null || fail "the port's ROM build failed with this SDK"
    ls -l "$port/scoundrel.sfc" | sed 's|^|    |'
    sha256sum "$port/scoundrel.sfc" | sed 's|^|    |'
fi

# Provenance, not a gate. The `x86 ISA needed` note is the claim the loader enforces. Measured
# 2026-12-10: the shipped SDK's drivers declare `x86-64-baseline, x86-64-v2, x86-64-v3` (this CPU is
# v2, so the loader exits 127 on them); the build this script makes declares
# `x86-64-baseline, x86-64-v2` at the default `SNES_SDK_MARCH`.
echo "==> the ISA level each driver requires"
for f in "$SDK"/devkitsnes/bin/*; do
    isa=$(readelf -nW "$f" 2>/dev/null | sed -n 's/.*x86 ISA needed: //p')
    printf '    %-12s %s\n' "$(basename "$f")" "${isa:-none}"
done

echo "==> sha256 of the drivers, and of the objects the ROM links"
sha256sum "$SDK"/devkitsnes/bin/* | sed "s|$SDK/|    |"
sha256sum "$SDK"/pvsneslib/lib/LoROM_FastROM/*.obj | sed "s|$SDK/|    |"
echo "    the driver, per mode (four modes, four distinct drivers is the contract):"
sha256sum "$SDK"/pvsneslib/lib/*/crt0_snes.obj | sed "s|$SDK/pvsneslib/lib/|    |"

echo "==> PVSNESLIB_HOME is $SDK"
du -sh "$SDK"
