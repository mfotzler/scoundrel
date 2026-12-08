# Host-side tests for the Game Boy port. No sm83 toolchain is involved: the rules are pure C, and
# the screens and the input mapping compile against the mock hardware in mock/.
#
#   make test          # everything: the rules, the screens, the shared scenarios, the sync
#   make gate          # the three suites, which is the gate the mutants run through
#   make rules-test    # the rules alone
#   make ui-test       # the screens and what a button does, against the mock
#   make fixture-test  # the shared scenarios, against these rules
#   make sync-test     # gb/src/game is snes/src/game, byte for byte
#   make mutation      # every wrong rule in tools/mutants.tsv, through this gate
#   make clean
#
# Three layers, the same three the SNES port tests, on the same engine: the rules, the screens, and
# the scenarios both ports are measured against. `sync-test` is what makes "one rules module, two
# cartridges" a fact and not a hope.
#
# On SteamOS this runs in the container toolchain, like the SNES port's:
#   ./gb/tools/gb.sh test

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

# -I.. is the gb/ directory, so the sources name their own headers from the project root
# ("src/game/game.h", "assets/art.h"), which is how the cartridge build resolves them too.
INCLUDES := -I.. -I../src/game -Imock
ENGINE := ../src/game/cards.c ../src/game/deck.c ../src/game/game.c ../src/game/rng.c
SCREENS := ../src/ui/gb/screen.c ../src/ui/gb/play.c
HEADERS := $(wildcard ../src/game/*.h) ../src/ui/gb/screen.h ../src/ui/gb/play.h \
           ../src/ui/gb/gb_shim.h ../assets/art.h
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
rules-test: $(OUT)/gb_rules_test
	@$(OUT)/gb_rules_test

# The screens and the input mapping, against the mock: the same screen.c and play.c the cartridge
# compiles, driven through the shim's recorder.
ui-test: $(OUT)/gb_ui_test
	@$(OUT)/gb_ui_test

# The scenarios are data, not a binary: one file, read by the TypeScript test, by the SNES runner
# and by this one, with a checksum in the file that proves all three read the same bytes.
fixture-test: $(OUT)/gb_fixtures $(FIXTURES)
	@$(OUT)/gb_fixtures $(FIXTURES)

# One rules module, two cartridges.
sync-test:
	@node ../tools/engine_sync.mjs

$(OUT)/gb_rules_test: test_rules.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) test_rules.c $(ENGINE) -o $@

$(OUT)/gb_ui_test: test_ui.c mock/gb_runtime.c mock/mock.h $(SCREENS) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) test_ui.c mock/gb_runtime.c $(SCREENS) $(ENGINE) -o $@

$(OUT)/gb_fixtures: fixtures.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) fixtures.c $(ENGINE) -o $@

# Every wrong rule in tools/mutants.tsv, applied one at a time to a copy of the tree, has to fail
# the gate. MUTATE_GATE names one layer when the point is to find out which layer sees what.
mutation:
	@node ../tools/mutate.mjs $(MUTATE_ARGS)

$(OUT):
	@mkdir -p $(OUT)

clean:
	@rm -f $(OUT)/gb_rules_test $(OUT)/gb_ui_test $(OUT)/gb_fixtures
