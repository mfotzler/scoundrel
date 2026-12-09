ifeq ($(strip $(PVSNESLIB_HOME)),)
$(error "Please create an environment variable PVSNESLIB_HOME by following this guide: https://github.com/alekmaul/pvsneslib/wiki/Installation")
endif

# The rules are one copy for all three cartridges: `../common/src/game` (research/common-library/).
# PVSnesLib's snes_rules globs one `SRC` directory three levels deep, and the glob is a string
# concatenation: a list there expands to `src ../common/src/game/*.c`, whose first word is the bare
# `src` - it matches the directory, and the port's own `src/ui/snes/*.c` drops out of the build. (The
# link then failed on a `linkfile` containing the word `src`, which is the shape of the evidence.)
# So `SRC` stays one directory and the shared sources are appended below, where snes_rules has run.
export ROMNAME := scoundrel
export ROMTITLE := SCOUNDREL

# FastROM: the frame loop and the VBlank text flush run out of ROM, and the
# slow-ROM memory waits cost about half the VBlank budget.
export FASTROM := 1

include ${PVSNESLIB_HOME}/devkitsnes/snes_rules

# snes_rules' own `-I` is the port's directory, which is where `#include "assets/art.h"` resolves.
# The engine moved out of the port, so the shared tree gets the same treatment: the UI's
# `#include "src/game/game.h"` and the engine's own bare `#include "cards.h"` both resolve from there.
COMMON_SRC := ../common/src/game
CFLAGS += -I../common -DSC_TARGET_CART

# The shared engine, added where snes_rules has finished globbing. Two things have to be said, because
# the SDK's rules are read before ours:
#
#   `CFILES` is prepended, not appended. Its glob of `src/*/*.c` used to yield the four engine files
#   first and `src/*/*/*.c` the port's UI after, so the shared files go in front to keep `$(OFILES)` -
#   the order the linker reads, and so the byte layout of the cartridge - exactly as it was.
#
#   `OFILES` is recomputed, and the link is told about it. snes_rules' `%.sfc: $(OFILES)` was expanded
#   at the include, when the shared sources had no name yet, so the link's prerequisites were the
#   port's objects alone: the shared `.obj` files were in the generated `linkfile`, and make never
#   built them. That is the failure this closes - `LOAD_FILE_DATA: Could not open file
#   "../common/src/game/cards.obj"`, with the port's own objects linked from the last build.
#
# The `.ps`, the optimized `.asm` and the `.obj` land beside the shared sources, and `make clean`
# deletes them from there: they are in `$(OFILES)`, which is what `cleanBuildRes` removes.
CFILES := $(wildcard $(COMMON_SRC)/*.c) $(CFILES)
export OFILES := $(BINFILES:.bin=.obj) $(CFILES:.c=.obj) $(SFILES:.asm=.obj)
$(ROMNAME).sfc: $(OFILES)

.PHONY: all clean test fmt fmt-check bitmaps

all: bitmaps $(ROMNAME).sfc

# Formatting. The rules and the UI are read far more than they are written, so they stay formatted
# for real - and `fmt-check` is the version a gate runs. clang-format is a formatter, not a
# compiler, so it belongs in the toolchain image (tools/Containerfile); where it is absent the
# target says so and fails, which is the first port's shape for this rule.
CLANG_FORMAT ?= clang-format
C_SOURCES := $(wildcard ../common/src/game/*.c ../common/src/game/*.h) \
             $(wildcard src/ui/snes/*.c src/ui/snes/*.h) \
             $(wildcard ../common/test/*.c ../common/test/*.h) \
             $(wildcard test/*.c test/*.h test/mock/*.c test/mock/*.h)

fmt:
	@if command -v $(CLANG_FORMAT) >/dev/null; then $(CLANG_FORMAT) -i $(C_SOURCES); \
	else echo "clang-format is required: ./snes/tools/snes.sh fmt (add it to tools/Containerfile and rebuild the image)" >&2; exit 1; fi

fmt-check:
	@if command -v $(CLANG_FORMAT) >/dev/null; then $(CLANG_FORMAT) --dry-run -Werror $(C_SOURCES); \
	else echo "clang-format is required: ./snes/tools/snes.sh fmt-check" >&2; exit 1; fi

# The SDK's rules know only that one stage comes from the one before it: the
# .ps from its .c, the .asm from that, the .obj from that. None of them lists a
# header, so a header change (CARD_Y, MAX_ATTACHED, a tile number in art.h)
# leaves the old bytes in the ROM - luna caught that, and so does this. The
# chain starts at the .ps, so the headers are prerequisites there. (The depth
# matches the SDK's own source wildcards: our headers sit at one, two and three
# directories down - src/game/game.h and src/ui/snes/ui.h are not the same shape.)
HEADERS := $(wildcard src/*.h) $(wildcard src/*/*.h) $(wildcard src/*/*/*.h) assets/art.h assets/wall.h \
           $(wildcard ../common/src/game/*.h)
$(CFILES:.c=.ps): $(HEADERS)

# Card art: tools/make_art.py draws every tile in code and writes the SNES
# sprite data itself (assets/cards.pic: tile N at grid slot (N/8)*32 + (N%8)*2,
# its 8x8 sub-tiles at slot +0, +1, +16, +17) plus the palette in index order.
# gfx4snes is not used: it dedups identical 8x8 tiles and reorders the pool,
# which shifts every tile number out from under assets/art.h. tools/check_art.py
# proves the byte layout matches gfx4snes by comparing against .pic files from
# the SDK (one 8x8 sheet, one 16x16 sheet).
#
# The dungeon wall comes from the same tool and the same kind of care: its tiles
# are 8x8 background tiles in reading order (assets/dungeon.pic: tile N at byte
# N*32), its map, torches and palette are in assets/wall.h, and its tile ids are
# shared with the font, so it cannot be built with a palette of its own.
PYTHON ?= python3

bitmaps: assets/cards.pic assets/cards.pal assets/dungeon.pic

assets/cards.pic assets/cards.pal assets/cards.png assets/dungeon.pic \
		assets/dungeon.pal assets/dungeon.png assets/dungeon_wall.png \
		assets/art.h assets/wall.h: tools/make_art.py tools/artcore.py
	@echo generate card and wall art ...
	$(PYTHON) tools/make_art.py

# cards_data.asm only names the .pic/.pal, so make cannot see that the object
# embeds them: say it out loud or a regenerated sheet never reaches the ROM.
cards_data.obj: assets/cards.pic assets/cards.pal
dungeon_data.obj: assets/dungeon.pic

test: check-art
	$(MAKE) -C test test

# Verify the art pipeline before running the C tests: the .pic byte layout must
# match gfx4snes (proved against .pic files from the SDK) and tile N of the pool
# must be tile N of the sheet, which is what assets/art.h promises the C code -
# and the wall must be the same identity check in the background layout, with a
# map that only names tiles that exist and covers the screen with no holes.
check-art: bitmaps
	$(PYTHON) tools/check_art.py

# cleanBuildRes is what removes the .obj files: cleanRom only touches the .sfc,
# so without it a stale main.obj survives `snes.sh clean` and the ROM keeps
# building from C code that no longer exists.
clean: cleanBuildRes cleanRom cleanGfx
	$(MAKE) -C test clean
	rm -f assets/cards.pic assets/cards.pal assets/cards.inc assets/cards_data.as
	rm -f assets/dungeon.pic assets/dungeon.pal
