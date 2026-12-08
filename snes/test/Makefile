# Host-side tests for the SNES port.
#
#   make test    # rules engine tests + headless UI tests (mock SDK)
#
# On SteamOS this runs inside the container toolchain:
#   podman run --rm -v "$PWD/snes":/src -w /src/test scoundrel-toolchain make test

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

ENGINE := ../src/game/cards.c ../src/game/deck.c ../src/game/game.c ../src/game/rng.c
OUT := ../../build

.PHONY: test clean

test: $(OUT)/test_game $(OUT)/test_ui
	@$(OUT)/test_game
	@$(OUT)/test_ui

$(OUT)/test_game: test_game.c $(ENGINE) | $(OUT)
	$(CC) $(CFLAGS) -I../src/game test_game.c $(ENGINE) -o $@

# The UI compiles against the mock SDK so screens and input mapping are
# testable without an emulator. -I.. is the snes/ directory, where the
# generated art header (assets/art.h) lives.
$(OUT)/test_ui: test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) ../assets/art.h | $(OUT)
	$(CC) $(CFLAGS) -Imock -I.. -I../src/game test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) -o $@

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -f $(OUT)/test_game $(OUT)/test_ui
