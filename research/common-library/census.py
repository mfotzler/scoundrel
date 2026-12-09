#!/usr/bin/env python3
"""The census behind research/common-library/: every number in 01-census.md, re-runnable.

    python3 research/common-library/census.py

It walks the three port trees, hashes every source file, and reports:

  1. the lines each port carries;
  2. the files byte-identical across two or more ports, and the lines that redundancy costs;
  3. the two handheld UIs, function by function, bucketed by similarity - the kernel, and the
     hardware seam that the kernel stops above;
  4. the shared suites and tools, as line-sequence similarity;
  5. the hardware surface each port declares (the shim, and the SNES port's SDK mock).

Similarity is difflib over lines with autojunk off: the ratio of matching lines, which is what a
reader means by "these two files are the same code". Function bodies are found by brace matching
from a definition at column 0 - enough to bucket the ports' own code, not a parser.
"""

import difflib
import hashlib
import os
import re
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PORTS = ("snes", "gb", "gamegear")
EXTS = (".c", ".h", ".s", ".py", ".mjs", ".tsv", ".txt", ".sh", ".json", ".md")
SKIP_DIRS = {"vendor", "node_modules", "build", "dist", "__pycache__", ".git", "reports", "coverage"}

# The pairs worth naming, by hand: the shared suites, and the tools that look shared.
PAIRS = [
    ("snes/test/test_rules.c", "gb/test/test_rules.c"),
    ("gb/test/test_rules.c", "gamegear/test/test_rules.c"),
    ("snes/test/fixtures.c", "gb/test/fixtures.c"),
    ("gb/test/fixtures.c", "gamegear/test/fixtures.c"),
    ("snes/test/test.h", "gamegear/test/test.h"),
    ("gb/test/test_ui.c", "gamegear/test/test_ui.c"),
    ("snes/test/test_ui.c", "gb/test/test_ui.c"),
    ("snes/test/test_ui.c", "gamegear/test/test_ui.c"),
    ("gb/test/test.h", "gamegear/test/test.h"),
    ("gb/tools/mutate.mjs", "gamegear/tools/mutate.mjs"),
    ("snes/tools/mutate.mjs", "gb/tools/mutate.mjs"),
    ("gb/tools/engine_sync.mjs", "gamegear/tools/engine_sync.mjs"),
    ("snes/tools/seed_probe.c", "gb/tools/seed_probe.c"),
    ("gb/test/Makefile", "gamegear/test/Makefile"),
    ("snes/test/Makefile", "gb/test/Makefile"),
    ("gb/tools/gb_rom.mjs", "gamegear/tools/gg_rom.mjs"),
    ("gb/tools/screen_text.mjs", "gamegear/tools/gg_screen_text.mjs"),
    ("gb/tools/check_art.py", "gamegear/tools/check_art.py"),
    ("gb/tools/make_art.py", "gamegear/tools/make_art.py"),
    ("snes/tools/make_art.py", "gb/tools/make_art.py"),
    ("snes/tools/artcore.py", "gb/tools/make_art.py"),
]

# The handhelds' UI: the kernel and its seam live here.
UI_PAIRS = [
    ("gb/src/ui/gb/screen.c", "gamegear/src/ui/gg/screen.c"),
    ("gb/src/ui/gb/play.c", "gamegear/src/ui/gg/play.c"),
    ("gb/src/ui/gb/ui.c", "gamegear/src/ui/gg/ui.c"),
]

SIG = re.compile(r"^(?:static\s+)?(?:const\s+)?[A-Za-z_][\w \*]*\**\s+(\w+)\s*\(([^)]*)\)\s*\{?\s*$")
DECL = re.compile(r"\b(\w+)\s*\([^;{]*\)\s*;")


def read_lines(path):
    with open(os.path.join(REPO, path), encoding="utf-8", errors="replace") as f:
        return f.read().splitlines()


def similarity(a, b):
    """Matching lines, as a percentage. 100.0 means byte-identical text."""
    return 100.0 * difflib.SequenceMatcher(None, a, b, autojunk=False).ratio()


def port_files():
    for port in PORTS:
        root = os.path.join(REPO, port)
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
            for name in sorted(filenames):
                if name.endswith(EXTS):
                    yield os.path.relpath(os.path.join(dirpath, name), REPO)


def section_census():
    totals, hashes = {}, {}
    for path in port_files():
        port = path.split(os.sep)[0]
        data = open(os.path.join(REPO, path), "rb").read()
        totals[port] = totals.get(port, 0) + len(data.decode("utf-8", "replace").splitlines())
        hashes.setdefault(hashlib.sha256(data).hexdigest(), []).append(path)
    print("lines per port:")
    for port in PORTS:
        print(f"  {port:9s} {totals[port]:6d}")
    print(f"  {'total':9s} {sum(totals.values()):6d}")

    redundant = 0
    rows = []
    for digest, paths in hashes.items():
        ports = {p.split(os.sep)[0] for p in paths}
        if len(ports) < 2:
            continue
        lines = len(read_lines(paths[0]))
        redundant += lines * (len(paths) - 1)
        rows.append((lines, len(paths), paths))
    print("\nbyte-identical across ports (lines x ports):")
    for lines, count, paths in sorted(rows, key=lambda r: -r[0]):
        print(f"  {lines:5d} x{count}  {' | '.join(paths)}")
    total = sum(totals.values())
    print(f"\nredundant lines: {redundant}  ({100.0 * redundant / total:.1f}% of {total})")


def functions(path):
    """name -> body lines, for definitions that open a brace at column 0."""
    lines, out, i = read_lines(path), {}, 0
    while i < len(lines):
        match = SIG.match(lines[i])
        opens = lines[i].rstrip().endswith("{") or (i + 1 < len(lines) and lines[i + 1].strip().startswith("{"))
        if match and opens:
            depth, body, j = 0, [], i
            while j < len(lines):
                depth += lines[j].count("{") - lines[j].count("}")
                body.append(lines[j])
                if depth <= 0 and j > i and "{" in "\n".join(body):
                    break
                j += 1
            out[match.group(1)] = body
            i = j + 1
        else:
            i += 1
    return out


def section_ui():
    buckets = {"identical": [], "ge90": [], "ge70": [], "lt70": []}
    for a, b in UI_PAIRS:
        fa, fb = functions(a), functions(b)
        for name in sorted(set(fa) & set(fb)):
            ratio = similarity(fa[name], fb[name])
            lines = max(len(fa[name]), len(fb[name]))
            key = "identical" if ratio == 100.0 else "ge90" if ratio >= 90 else "ge70" if ratio >= 70 else "lt70"
            buckets[key].append((name, ratio, lines, a.split("/")[-1]))
    for key in ("identical", "ge90", "ge70", "lt70"):
        rows = buckets[key]
        print(f"{key:10s} {len(rows):3d} functions {sum(r[2] for r in rows):5d} lines")
    shared = sum(len(v) for v in buckets.values())
    print(f"{'all':10s} {shared:3d} functions {sum(r[2] for v in buckets.values() for r in v):5d} lines")
    for key, label in (("identical", "byte-identical (the kernel, written twice)"), ("lt70", "below 70% (the hardware seam)")):
        print(f"\n{label}:")
        for name, ratio, lines, base in sorted(buckets[key], key=lambda r: -r[2]):
            print(f"  {name:20s} {ratio:5.1f}% {lines:4d}  {base}")
    print("\nfile-level:")
    for a, b in UI_PAIRS:
        print(f"  {similarity(read_lines(a), read_lines(b)):5.1f}%  {a} vs {b}")


def section_tools():
    print("pair                                              sim%    lines")
    for a, b in PAIRS:
        try:
            la, lb = read_lines(a), read_lines(b)
        except FileNotFoundError:
            print(f"  {a} vs {b}: missing")
            continue
        print(f"  {a + ' <-> ' + b:50s} {similarity(la, lb):5.1f}  {len(la):5d}/{len(lb):5d}")


def section_surface():
    def decls(path):
        return set(DECL.findall("".join(read_lines(path))))

    gb, gg = decls("gb/src/ui/gb/gb_shim.h"), decls("gamegear/src/ui/gg/gg_shim.h")
    snes = decls("snes/test/mock/snes.h")
    print(f"gb shim declares {len(gb)}, gg shim declares {len(gg)}, shared names {len(gb & gg)}: "
          f"{', '.join(sorted(gb & gg))}")
    print(f"gb only: {', '.join(sorted(gb - gg))}")
    print(f"gg only: {', '.join(sorted(gg - gb))}")
    print(f"SNES SDK mock declares {len(snes)}; names shared with the handheld shims: {len(snes & (gb | gg))}")


def main():
    for title, fn in (("1. The trees and the byte-identical files", section_census),
                      ("2. The handheld UIs, function by function", section_ui),
                      ("3. The suites and the tools", section_tools),
                      ("4. The hardware surface each port declares", section_surface)):
        print(f"\n== {title} " + "=" * max(0, 66 - len(title)))
        fn()
    return 0


if __name__ == "__main__":
    sys.exit(main())
