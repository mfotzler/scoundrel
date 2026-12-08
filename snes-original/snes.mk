# The ROM build, driven by the PVSnesLib release in PVSNESLIB_HOME.
#
# The toolchain compiles the sources next to themselves and links the ROM in the directory it is run
# from, and it runs a nested plain make for the build, so the Makefile next to this one stages this
# file as build/rom/Makefile next to a copy of the cartridge in the layout of a PVSnesLib project:
# Makefile, src, and src/cart. Run it from there:
#
#   make -C build/rom
#
# and the ROM is build/rom/scoundrel.sfc. Nothing here is Scoundrel's own build logic beyond these
# few lines: snes_rules is the toolchain's own makefile, and it owns the compiler, the assembler, the
# graphics converters, the header (hdr.asm) and the link.
export ROMNAME := scoundrel
export ROMTITLE := SCOUNDREL

# HiROM and FastROM: what the toolchain's examples assume, and the community default for a project
# this small. TOOLCHAIN.md records that they are what we picked, not what the ROM needs.
export HIROM := 1
export FASTROM := 1

# The staged copy of the cartridge: build/rom/src, and build/rom/src/cart.
SRC := src

include $(PVSNESLIB_HOME)/devkitsnes/snes_rules

# snes_rules wants this project to name the build, and to clean after itself.
.PHONY: all cleanLogs
all: buildWithSummary
buildActual: $(ROMNAME).sfc
clean: cleanBuildRes cleanRom cleanGfx cleanLogs
