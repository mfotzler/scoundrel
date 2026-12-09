# Host-side tests for the Game Gear port. No z80 toolchain is involved: the rules are pure C, and
# the screens and the input mapping compile against the mock hardware in mock/.
#
#   make test          # everything: the rules, the screens, the shared scenarios, the sync
#   make gate          # the three suites, which is the gate the mutants run through
#   make rules-test    # the rules alone
#   make ui-test       # the screens and what a button does, against the mock
#   make fixture-test  # the shared scenarios, against these rules
#   make sync-test     # gamegear/src/game is snes/src/game, byte for byte
#   make mutation      # every wrong rule in snes/tools/mutants.tsv, through this gate
#   make clean
#
# Three layers, the same three the SNES and Game Boy ports test, on the same engine: the rules, the
# screens, and the scenarios all three are measured against. `sync-test` is what makes "one rules
# module, three cartridges" a fact and not a hope.
#
# On SteamOS this runs in the container toolchain, like the other ports':
#   ./gamegear/tools/gg.sh test

CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1

# -I.. is the gamegear/ directory, so the sources name their own headers from the project root
# ("src/game/game.h", "src/ui/gg/screen.h", "assets/art.h"), which is how the cartridge build
# resolves them too.
INCLUDES := -I.. -I../src/game -Imock
ENGINE := ../src/game/cards.c ../src/game/deck.c ../src/game/game.c ../src/game/rng.c
SCREENS := ../src/ui/gg/screen.c ../src/ui/gg/play.c
# The tile set has one definition, in the cartridge too: art.h declares it, art.c defines it, because
# a `static const` array in a header is a copy per translation unit and the SMS/GG address space has
# no room for three copies of 8 192 bytes. See the note in tools/make_art.py.
ART := ../assets/art.c
HEADERS := $(wildcard ../src/game/*.h) $(wildcard ../src/ui/gg/*.h) $(wildcard ../assets/art.h)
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
	@node ../tools/engine_sync.mjs

$(OUT)/gg_rules_test: test_rules.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) test_rules.c $(ENGINE) -o $@

$(OUT)/gg_ui_test: test_ui.c mock/gg_runtime.c mock/mock.h $(SCREENS) $(ART) $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) test_ui.c mock/gg_runtime.c $(SCREENS) $(ART) $(ENGINE) -o $@

$(OUT)/gg_fixtures: fixtures.c test.h $(ENGINE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(INCLUDES) fixtures.c $(ENGINE) -o $@

# Every wrong rule in snes/tools/mutants.tsv, applied one at a time to a copy of the tree, has to
# fail the gate. MUTATE_GATE names one layer when the point is to find out which layer sees what.
mutation:
	@node ../tools/mutate.mjs $(MUTATE_ARGS)

$(OUT):
	@mkdir -p $(OUT)

clean:
	@rm -f $(OUT)/gg_rules_test $(OUT)/gg_ui_test $(OUT)/gg_fixtures
