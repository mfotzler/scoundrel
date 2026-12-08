# Host-side tests for the SNES port. No SNES toolchain is involved: the rules are pure C and the UI
# is compiled against the mock SDK in mock/.
#
#   make test          # everything
#   make unit-test     # the rules, and the UI against the mock SDK
#   make fixture-test  # the shared scenarios, against the rules
#   make clean
#
# On SteamOS this runs inside the container toolchain:
#   ./snes/tools/snes.sh test

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

ENGINE := ../src/game/cards.c ../src/game/deck.c ../src/game/game.c ../src/game/rng.c
HEADERS := $(wildcard ../src/game/*.h) ../src/ui/snes/ui.h ../assets/art.h ../assets/wall.h
FIXTURES := ../fixtures/cases.txt
OUT := ../../build

.PHONY: test unit-test fixture-test clean

test: unit-test fixture-test

unit-test: $(OUT)/test_rules $(OUT)/test_ui
	@$(OUT)/test_rules
	@$(OUT)/test_ui

# The scenarios are data, not a binary: one file, read by this runner and by the TypeScript test,
# with a checksum that proves both read the same bytes.
fixture-test: $(OUT)/fixtures $(FIXTURES)
	@$(OUT)/fixtures $(FIXTURES)

$(OUT)/test_rules: test_rules.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -I../src/game test_rules.c $(ENGINE) -o $@

# The UI compiles against the mock SDK so screens and input mapping are
# testable without an emulator. -I.. is the snes/ directory, where the
# generated art header (assets/art.h) lives.
$(OUT)/test_ui: test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Imock -I.. -I../src/game test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) -o $@

$(OUT)/fixtures: fixtures.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -I../src/game fixtures.c $(ENGINE) -o $@

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -f $(OUT)/test_rules $(OUT)/test_ui $(OUT)/fixtures
