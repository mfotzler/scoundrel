#!/usr/bin/env python3
"""One rules module, three cartridges - and the gate that keeps it that way.

   The engine is `common/src/game` and the rules suite is `common/test`: every port compiles those
   bytes, so a rule fixed once is fixed on the SNES, the Game Boy and the Game Gear. That is the end
   of a three-way copy, and `research/common-library/` is the study that measured the copies
   (5 272 redundant lines) and chose this. A copy is a promise that rots the moment one tree is
   edited; the signed seed print that shipped on two handhelds is what that looks like.

   So this gate is not a comparison any more. It is the ban:

     - no port owns an engine copy, or a copy of the suite - the moment one appears, the sharing is
       a lie and the build of a port may be reading it;
     - every port's build names the shared tree, so "one engine" is a fact about the commands that
       produce the cartridges, not a comment.

   Run by each port's `make sync-test`, which is part of `make test`. It is Python, not node, for one
   reason: the SNES port's `make test` runs in the container toolchain (snes/tools/snes.sh), and that
   image has make, gcc, clang and python and no node. A gate that cannot run in the port's own test
   command is a gate that does not run. The mutation gates stay node, and are host-side by design.
"""

import hashlib
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PORTS = ("snes", "gb", "gamegear")

# The files that must never be copied into a port: the engine, and the suites that test it.
BANNED = [
    "src/game/cards.c",
    "src/game/deck.c",
    "src/game/game.c",
    "src/game/rng.c",
    "src/game/cards.h",
    "src/game/deck.h",
    "src/game/game.h",
    "src/game/rng.h",
    "test/test_rules.c",
    "test/fixtures.c",
    "test/test.h",
]

# Where each port says the engine lives. A port that names a local `src/game` for a rule is naming a
# copy that must not exist, so the shared path has to appear in what its build reads - spelled as a
# path, or as the `$(COMMON)` the test Makefiles expand.
NAMERS = {
    "snes": ("Makefile", "test/Makefile"),
    "gb": ("tools/gb_rom.mjs", "test/Makefile"),
    "gamegear": ("tools/gg_rom.mjs", "test/Makefile"),
}
SHARED_ENGINE = re.compile(r"(?:\.\./)*(?:common|\$\(COMMON\))/src/game")

failures = 0


def fail(line):
    global failures
    print(f"  {line}", file=sys.stderr)
    failures += 1


def digest(data):
    return hashlib.sha256(data).hexdigest()[:16]


def main():
    # The ban: a port tree may not carry the engine or the suites.
    for port in PORTS:
        for rel in BANNED:
            if os.path.exists(os.path.join(ROOT, port, rel)):
                fail(
                    f"{port}/{rel} exists: the engine is common/src/game and the suite is common/test. "
                    f"Delete the copy - a port that owns one can compile it, and then a rules fix is "
                    f"not one fix."
                )

    # The sharing is what the builds do, so read the builds. A file that is not in this tree is
    # skipped: the mutation gate copies one port plus the shared tree into a temp directory, and the
    # other ports' build files are not there. What the gate may not do is check nothing and say it
    # passed, so the count of build files read is the gate's own floor.
    namers_read = 0
    for port, files in NAMERS.items():
        for rel in files:
            path = os.path.join(ROOT, port, rel)
            if not os.path.exists(path):
                continue
            namers_read += 1
            with open(path, encoding="utf-8", errors="replace") as handle:
                if not SHARED_ENGINE.search(handle.read()):
                    fail(
                        f"{port}/{rel} never names common/src/game: that build is not compiling the "
                        f"shared engine, so a rule fixed in one place would not reach its cartridge"
                    )
    if not namers_read:
        fail("no port build file was read, so the gate proved nothing about where the engine comes from")

    # The engine, as one module: its files and one digest over all of them, which is the number a
    # port's build is measured against. A file added to the engine shows up here, and every port
    # compiles it. Only the sources: the SNES ROM build drops its .ps/.asm/.obj beside them, and a
    # gate that digested those would move with the state of a build, not with the code.
    engine = sorted(
        n
        for n in os.listdir(os.path.join(ROOT, "common/src/game"))
        if n.endswith(".c") or n.endswith(".h")
    )
    total, lines, sha = hashlib.sha256(), 0, None
    for name in engine:
        with open(os.path.join(ROOT, "common/src/game", name), "rb") as handle:
            data = handle.read()
        total.update(data)
        # `wc -l` counts newlines, and the census's 552 is that count; splitting on "\n" would report
        # 560 for the same bytes, and two numbers for one file is how a document starts lying.
        lines += data.count(b"\n")
        print(f"  {name}: {len(data)} bytes, {digest(data)}")
    for name in ("test_rules.c", "fixtures.c", "test.h"):
        with open(os.path.join(ROOT, "common/test", name), "rb") as handle:
            data = handle.read()
        print(f"  common/test/{name}: {len(data)} bytes, {digest(data)}")

    if failures:
        print(f"engine sync: {failures} problem(s)", file=sys.stderr)
        return 1
    print(
        f"engine sync: one engine ({len(engine)} files, {lines} lines, {total.hexdigest()}), "
        f"one suite, three cartridges - no port owns a copy"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
