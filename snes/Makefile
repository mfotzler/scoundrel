# Scoundrel SNES port. Two builds, one rules module:
#
#   make            host build: logic unit tests plus the shared fixture run
#   make test       same as the default
#   make rom        the cartridge ROM, needs PVSNESLIB_HOME
#   make clean      remove build outputs
#
# The host build is the one that matters day to day: it compiles src/*.c and tests/*.c with the
# host compiler, so the rules can be changed and proven without a 65816 toolchain.

CC ?= cc
CFLAGS ?= -std=c17 -Wall -Wextra -Werror -pedantic -Isrc

BUILD := build
FIXTURES := fixtures/cases.txt
SOURCES := $(wildcard src/*.c)
TEST_SOURCES := $(wildcard tests/*.c)
SNES_SOURCES := $(wildcard snes_src/*.c)

.PHONY: default test unit-test fixture-test rom clean fmt fmt-check

default: test

test: unit-test fixture-test

unit-test: $(BUILD)/scoundrel-tests
	./$(BUILD)/scoundrel-tests

fixture-test: $(BUILD)/scoundrel-fixtures
	./$(BUILD)/scoundrel-fixtures $(FIXTURES)

# The tests compile the logic for the host. src/game's rules must never depend on the cartridge.
$(BUILD)/scoundrel-tests: $(SOURCES) tests/unit_tests.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DSCOUNDREL_HOST $(SOURCES) tests/unit_tests.c -o $@

$(BUILD)/scoundrel-fixtures: $(SOURCES) tests/fixture_runner.c
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DSCOUNDREL_HOST $(SOURCES) tests/fixture_runner.c -o $@

# ROM build. Requires a PVSnesLib release: https://github.com/alekmaul/pvsneslib/releases/latest
ifneq ($(PVSNESLIB_HOME),)
rom: $(BUILD)/scoundrel.sfc
	@sha256sum $@ || shasum -a 256 $@

$(BUILD)/scoundrel.sfc: $(SOURCES) $(SNES_SOURCES) snes_src/main.c snes.mk
	@mkdir -p $(BUILD)
	$(MAKE) -f snes.mk SNES_SOURCES="$(SNES_SOURCES)"
else
rom:
	@echo "PVSNESLIB_HOME is not set. Install a PVSnesLib release and export PVSNESLIB_HOME."
endif

clean:
	rm -rf $(BUILD)
