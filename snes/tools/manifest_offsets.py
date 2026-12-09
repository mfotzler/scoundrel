#!/usr/bin/env python3
"""The SNES emulator gate's offsets, checked against the one list that states them.

   `snes/tests/*.toml` are luna manifests: they drive the cartridge and assert on its RAM. They read
   the rules engine's state as `ui_game+65` - a symbol and a byte offset - because the state is a
   global and luna has no C. Those numbers are an ABI in exactly the sense the handhelds' `OFF_*`
   macros are one, and they live in files no C compiler ever sees: 37 mentions of `ui_game+N`, 33 of
   them asserted keys, across five manifests, with the field named in a comment beside each.

   So the offsets have three homes, and phase 0 of `research/common-library/` gave all three one
   source: `common/src/game/scoundrel_abi.h` publishes `SC_OFF_*` for the handhelds (a 75-byte state
   with a one-byte `enum`) and `SC_SNES_OFF_*` for this port (a 76-byte state with a **two**-byte
   `enum`, which is why `score` is +68 here and +67 there), asserts both lists on the compiler that
   owns them, and this file is the manifest end - every offset a manifest types is named from the
   published list, and an offset that is not on it is a defect.

   Naming needs the fields' extents, and the extents come out of the list itself: a field runs to the
   next published offset, and the last runs to the state's size. That is the whole layout, derived
   from fourteen numbers, and it is why an indexed read is legitimate here: `ui_game+73` is
   `engaged[1]` and `ui_game+69` is the high byte of `score`, both named, neither a defect.

   Measured teeth. `ui_game+76` fails as outside the state, 0..75. A key whose comment leads with a
   published field the offset is not - `ui_game+65 # engaged_count` - fails too, naming both numbers. A
   **copied handheld number** is not a defect, and is not silent either: `ui_game+67`, the handhelds'
   `score`, is printed as `status.high (the handhelds' score here)`, and `ui_game+74`, their
   `engaged_count`, as `engaged[2] (the handhelds' engaged_count here)` - the byte this cart keeps at 0,
   named from the list. The refusal of the value is the manifest's own, in luna, which is this port's
   real gate for a byte; what this gate adds is that the **offset** in a file no compiler opens is
   checked against the layout the compiler asserts.

   Run by `snes/test/Makefile` as `manifest-test`, part of `make test`, so it runs in the port's own
   container: the image has python3 and no node, which is why this port's gates are Python
   (`research/common-library/02-constraints.md` §2.5).
"""

import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ABI = os.path.join(ROOT, "common", "src", "game", "scoundrel_abi.h")
MANIFESTS = os.path.join(ROOT, "snes", "tests", "*.toml")

KEY = re.compile(r'"ui_game\+(\d+)"')
TOKEN = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def published(prefix):
    """`SC_SNES_OFF_score 68u` and friends, as {field: offset}."""
    with open(ABI) as handle:
        text = handle.read()
    return {name: int(off) for name, off in re.findall(rf"^#define {prefix}_(\w+) (\d+)u$", text, re.M)}


def size_of(name):
    """The state's size, from the header - the end of the last field's extent."""
    with open(ABI) as handle:
        return int(re.search(rf"^#define {name} (\d+)u$", handle.read(), re.M) [1])


snes = published("SC_SNES_OFF")
handheld = published("SC_OFF")
if len(snes) != 14 or len(handheld) != 14:
    sys.exit(f"scoundrel_abi.h: expected 14 and 14 offsets, got {len(snes)} and {len(handheld)}")

# The extents, derived: a field runs from its offset to the next one, and the last to the size. The
# multi-byte scalars are `game_status_t` (2 on this target) and `int16_t score`; the arrays are
# `attached`, `room`, `deck`, `engaged`. Nothing here is typed by hand beyond the fourteen numbers.
order = sorted(snes.items(), key=lambda kv: kv[1])
extent = {}
for i, (name, at) in enumerate(order):
    end = order[i + 1][1] if i + 1 < len(order) else size_of("SC_SNES_STATE_SIZE")
    extent[name] = (at, end - at)

base = {at: name for name, at in snes.items()}


def name_at(at):
    """What the manifest's offset reads, in the engine's own words."""
    if at < 0 or at >= size_of("SC_SNES_STATE_SIZE"):
        return None
    for name, (start, width) in extent.items():
        if start <= at < start + width:
            if width == 1:
                return name
            index = at - start
            single = name in ("status", "score")  # the two 2-byte scalars in the state
            return f"{name}.{['low', 'high'][index]}" if single else f"{name}[{index}]"
    return None


uses, mentions, defects = {}, 0, []
for path in sorted(glob.glob(MANIFESTS)):
    with open(path) as handle:
        for line in handle:
            mentions += len(re.findall(r"ui_game\+\d+", line))
            key = KEY.search(line)
            if not key:
                continue
            at = int(key.group(1))
            field = name_at(at)
            where = os.path.basename(path)
            if field is None:
                guess = [n for n, o in handheld.items() if o == at]
                defects.append(
                    f"{where}: ui_game+{at} is outside the SNES state "
                    f"(0..{size_of('SC_SNES_STATE_SIZE') - 1})"
                    + (f"; it is the handhelds' `{guess[0]}`" if guess else "")
                )
                continue
            base_name = base.get(at)
            uses.setdefault((at, field), []).append(where)
            # The comment names the field, in the manifests' own convention: the field first, then the
            # sentence. So read the leading words - `deck length` is `deck_length`, `potion_used_...` is
            # itself - and flag a comment whose leading word is a published field that this offset is
            # not. Prose that only mentions `room` (`# no potion drunk this room`) makes no claim about
            # the offset, so it is not read as one. Reading a field's second byte with the field's name
            # in the comment is fine, and is what `score.high` is: the rule is about the **offset**.
            comment = line.split("#", 1)[1] if "#" in line else ""
            words = [w.lower() for w in TOKEN.findall(comment)][:2]
            said = set(words) | {"_".join(words)}
            if words and words[0] in snes and at != snes[words[0]] and field not in said:
                defects.append(
                    f"{where}: its comment leads with `{words[0]}`, published at +{snes[words[0]]}, "
                    f"and this key reads `{field}`"
                )

print(
    f"manifest offsets: {sum(len(v) for v in uses.values())} asserted keys, {len(uses)} distinct reads, "
    f"in {len(glob.glob(MANIFESTS))} manifests ({mentions} mentions of `ui_game+N`, comments included)"
)
for (at, field), where in sorted(uses.items()):
    # A read that is a base offset **on the other cartridge** is worth naming: +67 is the handhelds'
    # `score` and this cart's `status.high`, and a reader who sees only `status.high` cannot tell that
    # somebody copied a number across a toolchain boundary. Reported, not failed: reading a field's
    # second byte is legal, and the manifest's own assertion is what refuses a byte that is always 0.
    twin = [n for n, o in handheld.items() if o == at and base.get(at) is None]
    note = f"  (the handhelds' `{twin[0]}` here)" if twin else ""
    print(f"  ui_game+{at:<3d} {field:<22s} {len(where)} use(s): {', '.join(sorted(set(where)))}{note}")

split = [n for n in snes if handheld[n] != snes[n]]
print(
    "the layouts split at "
    + ", ".join(f"`{n}` (+{snes[n]} here, +{handheld[n]} on the handhelds)" for n in sorted(split, key=snes.get))
)

if defects:
    print("DEFECTS:")
    for d in defects:
        print(f"  {d}")
    sys.exit(1)
print(f"the published list names every offset the manifests read: {len(uses)} of {len(uses)}")
