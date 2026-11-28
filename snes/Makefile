# Scoundrel SNES port. Two builds, one rules module:
#
#   make            host build: logic unit tests, plus the shared scenarios in fixtures/cases.txt
#   make test       same as the default
#   make mutation   prove the tests fail when a rule is wrong (tools/mutants.tsv)
#   make rom        the cartridge ROM, needs PVSNESLIB_HOME
#   make fmt        format the C sources in place, needs clang-format
#   make clean      remove build outputs
#
# The host build is the one that matters day to day: it compiles src/*.c and tests/*.c with the
# host compiler, so the rules can be changed and proven without a 65816 toolchain.

CC ?= cc
CLANG_FORMAT ?= clang-format
CFLAGS ?= -std=c17 -Wall -Wextra -Werror -pedantic -Isrc

BUILD := build
FIXTURES := fixtures/cases.txt
SOURCES := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h) tests/test.h
UNIT_TEST := tests/unit_tests.c
FIXTURE_RUNNER := tests/fixture_runner.c
CART_SOURCES := $(wildcard cart/*.c)
CART_HEADERS := $(wildcard cart/*.h)
# The name the toolchain gives the ROM, which snes.mk is what sets.
ROM := $(BUILD)/rom/scoundrel.sfc

.PHONY: default test unit-test fixture-test mutation rom clean fmt fmt-check

default: test

test: unit-test $(if $(and $(wildcard $(FIXTURE_RUNNER)),$(wildcard $(FIXTURES))),fixture-test)

unit-test: $(BUILD)/scoundrel-tests
	./$(BUILD)/scoundrel-tests

# The rules scenarios are shared with the TypeScript tests, so both implementations have to agree
# on the same fixtures. Both files have to be present for the scenario run to mean anything.
fixture-test: $(BUILD)/scoundrel-fixtures
	./$(BUILD)/scoundrel-fixtures $(FIXTURES)

# Stryker stops at the port: there is no 65816 mutant generator, so wrong rules are checked in by
# hand in tools/mutants.tsv and the suite has to fail when one of them is built.
mutation:
	./tools/mutate.sh

# The tests compile the logic for the host. The rules must never depend on the cartridge.
$(BUILD)/scoundrel-tests: $(SOURCES) $(HEADERS) $(UNIT_TEST)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DSCOUNDREL_HOST $(SOURCES) $(UNIT_TEST) -o $@

$(BUILD)/scoundrel-fixtures: $(SOURCES) $(HEADERS) $(FIXTURE_RUNNER)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -DSCOUNDREL_HOST $(SOURCES) $(FIXTURE_RUNNER) -o $@

# Formatting. The rules module is read more than it is written, so it stays formatted for real.
fmt:
	@if command -v $(CLANG_FORMAT) >/dev/null; then $(CLANG_FORMAT) -i $(SOURCES) $(HEADERS) \
	  $(UNIT_TEST) $(CART_SOURCES); else echo "clang-format is required: make fmt" >&2; exit 1; fi

fmt-check:
	@if command -v $(CLANG_FORMAT) >/dev/null; then $(CLANG_FORMAT) --dry-run --Werror $(SOURCES) $(HEADERS) \
	  $(UNIT_TEST) $(CART_SOURCES); else echo "clang-format is required: make fmt-check" >&2; exit 1; fi

# ROM build. Requires a PVSnesLib release: https://github.com/alekmaul/pvsneslib/releases/latest
ifneq ($(PVSNESLIB_HOME),)
rom: $(ROM)
	@sha256sum $(ROM) || shasum -a 256 $(ROM)

# The toolchain compiles next to the sources and links in the directory it is run from, so the
# cartridge is staged into build/rom in the layout of a PVSnesLib project: Makefile, src, and
# src/cart. The toolchain runs a nested plain make, which is why the makefile is staged as Makefile.
$(ROM): $(SOURCES) $(HEADERS) $(CART_SOURCES) $(CART_HEADERS) snes.mk
	@rm -rf $(BUILD)/rom
	@mkdir -p $(BUILD)/rom/src/cart
	cp $(SOURCES) $(HEADERS) $(BUILD)/rom/src/
	cp $(CART_SOURCES) $(CART_HEADERS) $(BUILD)/rom/src/cart/
	cp snes.mk $(BUILD)/rom/Makefile
	$(MAKE) -C $(BUILD)/rom
else
rom:
	@echo "PVSNESLIB_HOME is not set. Install a PVSnesLib release and export PVSNESLIB_HOME."
endif

clean:
	rm -rf $(BUILD)
