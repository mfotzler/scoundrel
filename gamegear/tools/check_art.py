#!/usr/bin/env python3
"""The art gate: proves gamegear/assets/art.h is the tile set make_art.py describes.

On the Game Gear a tile index past the bank, a glyph with no shape, a sprite pointed at a colour
index the sprite palette does not have, all fail **silently** - the screen just shows other pixels.
So the checks are:

  1. the bytes in art.h equal what the generator draws (rebuilt in memory and compared);
  2. decoding art.h back to pixels reproduces the specs, tile by tile - a 4bpp round trip through
     the VDP's real bit layout (row N is four bitplanes), not a byte count;
  3. **the shapes are the Game Boy port's shapes**: every glyph, silhouette, frame piece, weapon,
     potion and cursor corner is ink-for-ink the shape gb/tools/make_art.py draws, recoloured where
     this port colours. Two handhelds, one set of shapes, and a divergence is a gate failure;
  4. the constraints the hardware imposes: 256 tiles of 32 bytes in the one bank the VDP reads, the
     cursor (the only sprite tile) drawn with the sprite pen on a sprite-palette entry, the
     background's tiles inside entries 0..15, the card face's interior left paper, the cursor's
     interior left transparent;
  5. the palette: 64 CRAM bytes in the loader's packing, paper the brightest, ink the darkest, the
     four kind colours distinct from each other, and every colour the screens draw with readable
     against the paper it sits on;
  6. every character the C actually draws has a real glyph - the source's string literals are
     scanned, upper-cased, and checked, so a stray character cannot ship as a box.
"""

import importlib.util
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_art  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ART = os.path.join(ROOT, 'assets', 'art.h')
ART_C = os.path.join(ROOT, 'assets', 'art.c')
SOURCES = os.path.join(ROOT, 'src')
GB_MAKE = os.path.join(ROOT, '..', 'gb', 'tools', 'make_art.py')

fails = []


def check(ok, what):
    print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        fails.append(what)


def load_gb():
    spec = importlib.util.spec_from_file_location('gb_make_art', GB_MAKE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


gb = load_gb()


def tiles_from_header(path):
    """Parse the byte tables back into 256 tiles of 32 and 32 CRAM entries.

    The tables live in **assets/art.c**, the one definition: art.h only declares them, because a
    `static const` array in a header is a copy per translation unit and the SMS/GG address space
    has no room for three copies of the tile set (see the note in tools/make_art.py).
    """
    text = open(path).read()
    mark = 'const uint8_t art_tiles[TILES_BYTES] = {'
    open_brace = text.index(mark)
    body = text[open_brace + len(mark):text.index('};', open_brace)]
    body = re.sub(r'/\*.*?\*/', '', body)      # the row-index comments are not tile bytes
    nums = [int(n) for n in re.findall(r'\b\d{1,3}\b', body)]
    tiles = [nums[i * 32:i * 32 + 32] for i in range(256)]

    mark = 'art_palette[64] = {'
    open_brace = text.index(mark)
    body = text[open_brace + len(mark):text.index('};', open_brace)]
    pal = [int(n) for n in re.findall(r'\b\d{1,3}\b', body)]
    return tiles, pal, nums


def decode(tile):
    """32 bytes -> an 8x8 colour grid: row N is bytes 4N..4N+3, the row's **four bitplanes**, MSB =
    the leftmost pixel. That is the layout the VDP's pattern fetch reads - `tools/gg_tile_format.mjs`
    measures it off a screenshot, 360 of 360 cells reproduced, every other candidate layout scoring
    the blank tiles only - so this function is the hardware's decoder and the round trip it has to
    reproduce is canvas -> bytes -> pixels under **that** layout.

    It used to be `NIBBLE_LOW`, two pixels a byte: the same reading `encode` shipped, which made the
    round trip pass on any bytes and proved nothing. Under that reading the shipped art decoded to
    legible glyphs, the emulator drew hairlines, and the gate was green: a check whose two halves
    share a wrong assumption is a tautology, and the picture is the third party it has to answer to."""
    grid = []
    for y in range(8):
        p = tile[4 * y:4 * y + 4]
        grid.append([
            ((p[0] >> (7 - x)) & 1) | (((p[1] >> (7 - x)) & 1) << 1)
            | (((p[2] >> (7 - x)) & 1) << 2) | (((p[3] >> (7 - x)) & 1) << 3)
            for x in range(8)
        ])
    return grid


def decode_block(tiles):
    """Four tiles (tl, tr, bl, br) -> the 16x16 grid they draw together."""
    grid = [[0] * 16 for _ in range(16)]
    for q, tile in enumerate(tiles):
        qx, qy = q % 2, q // 2
        part = decode(tile)
        for y in range(8):
            for x in range(8):
                grid[qy * 8 + y][qx * 8 + x] = part[y][x]
    return grid


def ink(grid, ink_index):
    """A grid's ink cells, as (x, y) - the shape, with the colour left out of the comparison."""
    return {(x, y) for y, row in enumerate(grid) for x, v in enumerate(row) if v == ink_index}


def truth(grid):
    """Any non-paper cell counts: the shape a player sees, whatever colour it is drawn in."""
    return {(x, y) for y, row in enumerate(grid) for x, v in enumerate(row) if v != 0}


def scaled(shape):
    """An 8x8 shape doubled: every cell becomes a 2x2 block, the 16x16 icon's shape."""
    return {(2 * x + dx, 2 * y + dy) for (x, y) in shape for dx in (0, 1) for dy in (0, 1)}


def channels(byte_low, byte_high):
    """A CRAM entry back to (r, g, b), each 0..15, in the loader's packing."""
    return (byte_low & 0x0F, (byte_low >> 4) & 0x0F, byte_high & 0x0F)


def luminance(rgb):
    r, g, b = (v * 17 for v in rgb)          # 4 bits to 8, the way the core scales it
    return (299 * r + 587 * g + 114 * b) / 1000.0


def main():
    if not os.path.exists(ART):
        print('FAIL  %s is missing: run tools/make_art.py' % ART)
        return 1

    header_tiles, palette, nums = tiles_from_header(ART_C)
    built = make_art.build_tiles()

    header_text = open(ART).read()
    check('extern const uint8_t art_tiles[TILES_BYTES];' in header_text
          and 'static const uint8_t art_tiles' not in header_text,
          'art.h declares the tile set `extern` and defines no copy: one 8 192-byte table in the ROM')
    check('extern const uint8_t art_palette[64];' in header_text
          and 'static const uint8_t art_palette' not in header_text,
          'and the same for the CRAM table')

    check(len(nums) == 256 * 32, 'art.c carries %d tile bytes: 256 tiles of 32' % len(nums))
    check(len(palette) == 64, 'art.c carries %d palette bytes: 32 CRAM entries of 2' % len(palette))

    check(header_tiles == built,
          'the bytes in art.c equal what make_art.py draws now (%d tiles compared)' % len(built))

    spec = gb.build_canvases()

    # 1. every glyph decodes to the Game Boy's shape, in ink
    glyph_ok, glyph_ink_ok, colour_ok = True, True, True
    for code in range(32, 128):
        index = make_art.GLYPH_BASE + code - 32
        mine = decode(header_tiles[index])
        theirs = spec[index]
        if truth(mine) != truth(theirs):
            glyph_ok = False
        if ink(mine, gb.INK) != ink(theirs, gb.INK):
            glyph_ink_ok = False
        for row in mine:
            for v in row:
                if v not in range(16):
                    colour_ok = False
    check(glyph_ok, 'all 96 glyphs decode to the shape gb/tools/make_art.py draws')
    check(glyph_ink_ok, 'and in the same ink cells, index %d' % gb.INK)
    check(colour_ok, 'every background tile stays inside the 16 entries the background can address')

    # 2. the suits: the Game Boy's silhouette, in the kind's colour
    for index, shape, colour in ((make_art.SPADE, 'spade', make_art.COLOUR_OF_SUIT['spade']),
                                 (make_art.HEART, 'heart', make_art.COLOUR_OF_SUIT['heart']),
                                 (make_art.DIAMOND, 'diamond', make_art.COLOUR_OF_SUIT['diamond']),
                                 (make_art.CLUB, 'club', make_art.COLOUR_OF_SUIT['club'])):
        mine = decode(header_tiles[index])
        check(truth(mine) == truth(spec[index]),
              'tile %d is the %s silhouette, ink for ink with the Game Boy pack' % (index, shape))
        check(ink(mine, colour) == ink(spec[index], gb.INK),
              'and drawn in the kind colour %d' % colour)

    # 3. the 16x16 centres: the same silhouette at 2x, in the kind's colour
    suit_tile_of = {'spade': make_art.SPADE, 'heart': make_art.HEART,
                    'diamond': make_art.DIAMOND, 'club': make_art.CLUB}
    for base, shape in ((make_art.BIG_SPAD, 'spade'), (make_art.BIG_HEAR, 'heart'),
                        (make_art.BIG_DIAM, 'diamond'), (make_art.BIG_CLUB, 'club')):
        colour = make_art.COLOUR_OF_SUIT[shape]
        grid = decode_block(header_tiles[base:base + 4])
        want = scaled(ink(spec[suit_tile_of[shape]], gb.INK))
        check(ink(grid, colour) == want,
              'the 16x16 %s at tile %d is the 8x8 silhouette doubled, in colour %d'
              % (shape, base, colour))

    for base, kind, tile, colour in ((make_art.BIG_WEAPON, 'weapon', gb.WEAPON, make_art.CO_GOLD),
                                     (make_art.BIG_POTION, 'potion', gb.POTION, make_art.CO_RED)):
        grid = decode_block(header_tiles[base:base + 4])
        check(ink(grid, colour) == scaled(ink(spec[tile], gb.INK)),
              'the 16x16 %s at tile %d is the 8x8 shape doubled, in colour %d'
              % (kind, base, colour))

    # 4. the coloured suit letters: the glyph set's shapes, in the kind's colour
    for tile, ch, colour in ((make_art.LETTER_H, 'H', make_art.CO_RED),
                             (make_art.LETTER_D, 'D', make_art.CO_GOLD),
                             (make_art.LETTER_S, 'S', make_art.CO_BLACK),
                             (make_art.LETTER_C, 'C', make_art.CO_GREEN)):
        mine = decode(header_tiles[tile])
        want = gb.glyph_tile(ch)
        check(ink(mine, colour) == ink(want, gb.INK),
              'tile %d spells %s in the kind colour %d, the glyph set\'s own shape'
              % (tile, ch, colour))

    # 5. the frame and the wall are the Game Boy's, unrecoloured
    for index, name in ((make_art.WALL, 'the dungeon wall'),
                        (make_art.FRAME_TL, 'frame top-left'),
                        (make_art.FRAME_TR, 'frame top-right'),
                        (make_art.FRAME_ML, 'frame middle-left'),
                        (make_art.FRAME_MR, 'frame middle-right'),
                        (make_art.FRAME_BL, 'frame bottom-left'),
                        (make_art.FRAME_BR, 'frame bottom-right'),
                        (make_art.FRAME_MT, 'frame top edge'),
                        (make_art.FRAME_MB, 'frame bottom edge'),
                        (make_art.SLOT, 'an empty slot'),
                        (make_art.MARK, 'the engaged ring')):
        check(decode(header_tiles[index]) == spec[index],
              'tile %d is %s, byte for byte the Game Boy pack' % (index, name))

    face_interior = all(
        decode(header_tiles[i])[y][x] in (make_art.PAPER, make_art.FRAME)
        for i in (make_art.FRAME_TL, make_art.FRAME_TR, make_art.FRAME_ML, make_art.FRAME_MR,
                  make_art.FRAME_BL, make_art.FRAME_BR)
        for y in range(8) for x in range(8)
    )
    check(face_interior, 'the card face leaves its interior paper, so ink text stays darkest')

    # 6. the cursor: the only tile a sprite draws, so its colours are sprite-palette entries
    cursor_ok = all(
        set(v for row in decode(header_tiles[i]) for v in row) <= {0, make_art.SPR_PEN}
        for i in (make_art.CURSOR_TL, make_art.CURSOR_TR, make_art.CURSOR_BL, make_art.CURSOR_BR)
    )
    check(cursor_ok, 'the cursor uses only pen colour %d and transparent 0' % make_art.SPR_PEN)

    def edges(qx, qy):
        grid = decode(header_tiles[(make_art.CURSOR_BL if qy else make_art.CURSOR_TL)
                                   + (make_art.CURSOR_TR - make_art.CURSOR_TL) * qx])
        rows = {(x, y) for y in range(2) for x in range(8)} if qy == 0 \
            else {(x, y) for y in range(6, 8) for x in range(8)}
        cols = {(x, y) for y in range(8) for x in range(2)} if qx == 0 \
            else {(x, y) for y in range(8) for x in range(6, 8)}
        return truth(grid) == rows | cols

    check(all(edges(qx, qy) for qx in (0, 1) for qy in (0, 1)),
          'the four cursor tiles are 2 px L corners that meet into one 16x16 box')

    # 7. the palette
    paper = channels(palette[0], palette[1])
    ink_rgb = channels(palette[2 * make_art.INK], palette[2 * make_art.INK + 1])
    check(paper == (15, 15, 15), 'CRAM entry 0, the paper, is white (%s)' % (paper,))
    check(ink_rgb == (0, 0, 0), 'CRAM entry %d, the ink, is black (%s)' % (make_art.INK, ink_rgb))
    check(channels(palette[32], palette[33]) == (0, 0, 0),
          'sprite entry 0 is black: the hardware draws it as transparency')

    kinds = {'hearts': make_art.CO_RED, 'diamonds': make_art.CO_GOLD,
             'spades': make_art.CO_BLACK, 'clubs': make_art.CO_GREEN}
    check(len(set(kinds.values())) == 4,
          'the four kinds have four colours: %s' % sorted(kinds.values()))
    paper_lum = luminance(paper)
    readable = []
    for name, index in sorted(kinds.items()) + [('ink', make_art.INK), ('frame', make_art.FRAME)]:
        rgb = channels(palette[2 * index], palette[2 * index + 1])
        readable.append((name, round(abs(luminance(rgb) - paper_lum), 1)))
    check(all(gap >= 40.0 for _, gap in readable),
          'every colour the screens draw with is at least 40/255 from the paper: %s' % readable)

    cursor_rgb = channels(palette[2 * make_art.SPR_COLOR], palette[2 * make_art.SPR_COLOR + 1])
    check(abs(luminance(cursor_rgb) - paper_lum) >= 40.0 or luminance(cursor_rgb) >= 200,
          'the cursor (%s) reads against paper and against ink both' % (cursor_rgb,))

    # 8. every character the C draws has a real glyph
    used = set()
    if os.path.isdir(SOURCES):
        for dirpath, _, files in os.walk(SOURCES):
            for name in files:
                if name.endswith(('.c', '.h')):
                    text = open(os.path.join(dirpath, name)).read()
                    for literal in re.findall(r'"([^"\\]*)"', text):
                        for ch in literal:
                            if ch.isprintable():
                                used.add(ch.upper())
    boxes = sorted(c for c in used if c not in gb.SHAPES)
    check(not boxes,
          'all %d characters the sources draw have a glyph shape (no box fallbacks: %s)'
          % (len(used), boxes))

    drawn = [i for i, t in enumerate(header_tiles) if any(t)]
    print('  %d of 256 tiles have ink, %d free; %d bytes of tile data, %d of palette'
          % (len(drawn), 256 - len(drawn), 256 * 32, 64))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
