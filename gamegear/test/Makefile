# Host-side tests for the Game Gear port. No z80 toolchain is involved: the rules are pure C, and
# the screens and the input mapping compile against the mock hardware in mock/.
#
#   make test          # everything: the rules, the screens, the shared scenarios, the sync
#   make gate          # the three suites, which is the gate the mutants run through
#   make rules-test    # the rules alone
#   make ui-test       # the screens and what a button does, against the mock
#   make fixture-test  # the shared scenarios, against these rules
#   make sync-test     # no port owns a copy of the rules: one engine, three cartridges
#   make mutation      # every wrong rule in snes/tools/mutants.tsv, through this gate
#   make clean
#
# Three layers, the same three the SNES and Game Boy ports test, on the same engine: the rules, the
# screens, and the scenarios all three are measured against. The rules and the scenarios are one
# module - `common/src/game` and `common/test`, compiled by every port (research/common-library/) -
# so a rule fixed once is fixed on every cartridge, and there is no copy to keep in step. `sync-test`
# is the ban that keeps it true: no port owns an engine file, and every port's build names the shared
# tree.
#
# On SteamOS this runs in the container toolchain, like the other ports':
#   ./gamegear/tools/gg.sh test

CC ?= cc
PYTHON ?= python3
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

# -I.. is the gamegear/ directory, so the sources name their own headers from the project root
# ("src/ui/gg/screen.h", "assets/art.h"), and -I../../common is where "src/game/game.h" resolves now:
# the shared engine. The sources name the engine exactly as they always did; only its home moved.
# -I../../common/test is the shared suite's harness, which the port's own UI suite includes.
COMMON := ../../common
INCLUDES := -I.. -I../../common -I../../common/test -Imock
ENGINE := $(COMMON)/src/game/cards.c $(COMMON)/src/game/deck.c $(COMMON)/src/game/game.c \
          $(COMMON)/src/game/rng.c
RULES := $(COMMON)/test/test_rules.c
FIXTURE_RUNNER := $(COMMON)/test/fixtures.c
TEST_H := $(COMMON)/test/test.h
SCREENS := ../src/ui/gg/screen.c ../src/ui/gg/play.c
# The tile set has one definition, in the cartridge too: art.h declares it, art.c defines it, because
# a `static const` array in a header is a copy per translation unit and the SMS/GG address space has
# no room for three copies of 8 192 bytes. See the note in tools/make_art.py.
ART := ../assets/art.c
HEADERS := $(wildcard $(COMMON)/src/game/*.h) $(wildcard ../src/ui/gg/*.h) $(wildcard ../assets/art.h)
FIXTURES := ../../snes/fixtures/cases.txt
OUT := ../../build

.PHONY: test gate rules-test ui-test fixture-test sync-test mutation clean

test: rules-test ui-test fixture-test sync-test

# The suites a mutant has to fail. `test` includes the sync check, which is a copy of the SNES
# engine, not a rule about the game: a mutated tree fails that every time, which would make the
# mutation gate say nothing. This is the gate the mutation runner runs.
gate: rules-test ui-test fixture-test

# The rules, unit tested: the deck and its order, the register and the shuffle, the room's three
# actions, every effect of every kind of card, the win, the loss, the score. They are the SNES
# port's suite, run here against the engine copy.
rules-test: $(OUT)/gg_rules_test
	@$(OUT)/gg_rules_test

# The screens and the input mapping, against the mock: the same screen.c and play.c the cartridge
# compiles, driven through the shim's recorder.
ui-test: $(OUT)/gg_ui_test
	@$(OUT)/gg_ui_test

# The scenarios are data, not a binary: one file, read by the TypeScript test, by the SNES runner,
# by the Game Boy runner and by this one, with a checksum in the file that proves they all read the
# same bytes.
fixture-test: $(OUT)/gg_fixtures $(FIXTURES)
	@$(OUT)/gg_fixtures $(FIXTURES)

# One rules module, three cartridges.
sync-test:
	@$(PYTHON) ../../common/tools/engine_sync.py

$(OUT)/gg_rules_test: $(RULES) $(TEST_H) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) $(RULES) $(ENGINE) -o $@

$(OUT)/gg_ui_test: test_ui.c mock/gg_runtime.c mock/mock.h $(SCREENS) $(ART) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) test_ui.c mock/gg_runtime.c $(SCREENS) $(ART) $(ENGINE) -o $@

$(OUT)/gg_fixtures: $(FIXTURE_RUNNER) $(TEST_H) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) $(FIXTURE_RUNNER) $(ENGINE) -o $@

# Every wrong rule in snes/tools/mutants.tsv, applied one at a time to a copy of the tree, has to
# fail the gate. MUTATE_GATE names one layer when the point is to find out which layer sees what.
mutation:
	@node ../tools/mutate.mjs $(MUTATE_ARGS)

$(OUT):
	@mkdir -p $(OUT)

clean:
	@rm -f $(OUT)/gg_rules_test $(OUT)/gg_ui_test $(OUT)/gg_fixtures
