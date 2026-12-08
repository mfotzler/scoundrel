#!/usr/bin/env python3
"""wlalink's .sym -> the WLA-DX sectioned .sym that luna's reader wants.

`scoundrel.symfull` is wlalink's default spelling: one `%08X label` line per
symbol, the 24-bit address zero-padded to eight digits (so `0081a8b1` is bank
$81, offset $a8b1 - LoROM code sits in bank $81, work RAM in bank $7E).

Luna reads the sectioned form:

    [labels]
    81:a8b1 card_make
    7e:2001 ui_game

and a label name may hold letters, digits, `_` and `@`. 816-tcc names its
file-scope statics after the file, so the UI's own variables arrive spelled
`tccs_src/ui/snes/ui.asm_game`; those slashes are not in the accepted charset.
They are flattened to `_` (luna's own ca65 `.dbg` reader does the same to a name
it cannot hold) and the ones a manifest or a debug script wants to name are
shortened through ALIASES below. Both maps are written out beside the output so
nothing is lost.

Usage: sym2luna.py <in.sym> <out.sym>
"""
import json
import re
import sys

LINE = re.compile(r"^([0-9a-fA-F]{8}) (\S+)$")
COMMENT = re.compile(r"^;")
# Names the compiler emits as scaffolding and nobody looks up.
GENERATED = re.compile(r"^(__local_\d+|SECTION(START|END)_|RAM_USAGE_SLOT_)")

# 816-tcc spells a file-scope static after the file that holds it, so the UI's
# own variables arrive named `tccs_src/ui/snes/ui.asm_game`. Those names are
# awkward to write in a luna manifest or a debug script (and luna's own ca65
# reader flattens them the same way), so they are given short names here. The
# map of what was renamed is written beside the output, so nothing is lost.
# Keys are the names as they read after the path separators are flattened.
ALIASES = {
    "tccs_src_ui_snes_ui.asm_drift_y": "ui_drift_y",
    "tccs_src_ui_snes_ui.asm_game": "ui_game",
    "tccs_src_ui_snes_ui.asm_screen": "ui_screen",
    "tccs_src_ui_snes_ui.asm_cursor": "ui_cursor",
    # Not `ui_frame`: ui.c's frame handler is already the subroutine that name.
    "tccs_src_ui_snes_ui.asm_frame": "ui_frame_counter",
    "tccs_src_ui_snes_ui.asm_showcase": "ui_showcase",
    "tccs_src_ui_snes_ui.asm_message": "ui_message",
    "tccs_src_ui_snes_ui.asm_weapon_line": "ui_weapon_line",
    "tccs_src_ui_snes_ui.asm_text": "ui_text",
    "tccs_src_ui_snes_ui.asm_view": "ui_view",
    "tccs_src_ui_snes_ui.asm_shown": "ui_shown",
}


def convert(src, dst):
    labels, mapping, seen, clashes = [], {}, {}, []
    with open(src, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.strip()
            if not line or COMMENT.match(line):
                continue
            m = LINE.match(line)
            if not m:
                continue  # wlalink footers (RAM_USAGE_SLOT_...) use other shapes
            value, name = int(m.group(1), 16), m.group(2)
            bank, off = (value >> 16) & 0xFF, value & 0xFFFF
            # The alias table is keyed the way the names look once their path
            # separators are flattened, which is how they read in a manifest.
            clean = ALIASES.get(name.replace("/", "_"), name)
            # luna accepts letters, digits, `_`, `@` and `.` (the WLA-DX spelling
            # of a C static); anything else a compiler produced becomes `_`.
            flat = re.sub(r"[^A-Za-z0-9_.@]", "_", clean)
            flat = re.sub(r"^[0-9]", lambda m2: "_" + m2.group(0), flat)
            if flat in seen and seen[flat] != (bank, off) and not GENERATED.match(flat):
                # Two labels of one name are a lookup nobody can answer. The
                # compiler's own placeholders (`__local_12`, the section
                # markers) share names across compilation units by design.
                clashes.append("%s -> %s (also at %02x:%04x)"
                               % (name, flat, seen[flat][0], seen[flat][1]))
            labels.append("%02x:%04x %s" % (bank, off, flat))
            seen.setdefault(flat, (bank, off))
            if flat != name:
                mapping[flat] = name
    with open(dst, "w", encoding="utf-8") as f:
        f.write("[labels]\n" + "".join(l + "\n" for l in labels))
    return len(labels), mapping, clashes


if __name__ == "__main__":
    n, mapping, clashes = convert(sys.argv[1], sys.argv[2])
    sys.stderr.write("%d labels -> %s\n" % (n, sys.argv[2]))
    with open(sys.argv[2] + ".map.json", "w", encoding="utf-8") as f:
        json.dump(mapping, f, indent=1, sort_keys=True)
    sys.stderr.write("%d renamed, %d name collisions\n" % (len(mapping), len(clashes)))
    for c in clashes:
        sys.stderr.write("  %s\n" % c)
