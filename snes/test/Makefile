# Host-side tests for the SNES port. No SNES toolchain is involved: the rules are pure C and the UI
# is compiled against the mock SDK in mock/.
#
#   make test          # everything: the rules, the UI, and the shared scenarios
#   make unit-test     # the rules, and the UI against the mock SDK
#   make rules-test    # the rules alone
#   make ui-test       # the UI alone
#   make fixture-test  # the shared scenarios, against the rules
#   make sync-test     # no port owns a copy of the rules: one engine, three cartridges
#   make mutation      # every wrong rule in tools/mutants.tsv, through this gate
#   make clean
#
# On SteamOS this runs inside the container toolchain:
#   ./snes/tools/snes.sh test

CC ?= cc
PYTHON ?= python3
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

# One engine and one rules suite for all three cartridges: `common/` (research/common-library/). The
# suite includes the engine as `"../src/game/cards.h"`, which resolves against the *suite's* own
# directory - `common/test/../src/game` - so the same file compiles for every port, and `-I../../common`
# is where the port UI's `"src/game/game.h"` resolves.
COMMON := ../../common
ENGINE := $(COMMON)/src/game/cards.c $(COMMON)/src/game/deck.c $(COMMON)/src/game/game.c \
          $(COMMON)/src/game/rng.c
RULES := $(COMMON)/test/test_rules.c
FIXTURE_RUNNER := $(COMMON)/test/fixtures.c
TEST_H := $(COMMON)/test/test.h
HEADERS := $(wildcard $(COMMON)/src/game/*.h) ../src/ui/snes/ui.h ../assets/art.h ../assets/wall.h
FIXTURES := ../fixtures/cases.txt
OUT := ../../build

.PHONY: test unit-test rules-test ui-test fixture-test sync-test mutation clean

test: rules-test ui-test fixture-test sync-test

unit-test: rules-test ui-test

# Three layers, and each one a target of its own: the mutation gate runs them one at a time to say
# which layer is the one that sees a wrong rule.
rules-test: $(OUT)/test_rules
	@$(OUT)/test_rules

ui-test: $(OUT)/test_ui
	@$(OUT)/test_ui

# The scenarios are data, not a binary: one file, read by this runner and by the TypeScript test,
# with a checksum that proves both read the same bytes.
fixture-test: $(OUT)/fixtures $(FIXTURES)
	@$(OUT)/fixtures $(FIXTURES)

# The rules, unit tested: the deck and its order, the register and the shuffle, the room's three
# actions, every effect of every kind of card, the win, the loss, the score. One file, in common/test,
# compiled by every port against the one engine - a rule fixed here is fixed on three cartridges.
$(OUT)/test_rules: $(RULES) $(TEST_H) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -I$(COMMON) -I$(COMMON)/test $(RULES) $(ENGINE) -o $@

# The UI compiles against the mock SDK so screens and input mapping are
# testable without an emulator. -I.. is the snes/ directory, where the
# generated art header (assets/art.h) lives.
$(OUT)/test_ui: test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Imock -I.. -I$(COMMON) -I$(COMMON)/test \
		test_ui.c mock/mock.c ../src/ui/snes/ui.c $(ENGINE) -o $@

$(OUT)/fixtures: $(FIXTURE_RUNNER) $(TEST_H) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -I$(COMMON) -I$(COMMON)/test $(FIXTURE_RUNNER) $(ENGINE) -o $@

# One rules module, three cartridges, and the gate that keeps it: no port tree may own an engine
# file or a suite file, and every port's build has to name `common/src/game`. This is the port that
# used to own the canonical copy, so the gate runs here too.
sync-test:
	@$(PYTHON) ../../common/tools/engine_sync.py

# Every wrong rule in tools/mutants.tsv, applied one at a time to a copy of the tree, has to fail the
# gate. MUTATE_GATE names one layer when the point is to find out which layer sees what.
mutation:
	@node ../tools/mutate.mjs $(MUTATE_ARGS)

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -f $(OUT)/test_rules $(OUT)/test_ui $(OUT)/fixtures
