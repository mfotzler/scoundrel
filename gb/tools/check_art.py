#!/usr/bin/env python3
"""The art gate: proves gb/assets/art.h is the tile set make_art.py describes.

On the Game Boy a tile index past the end of the block, a glyph with no shape,
or a sprite pointed at the upper half of the array all fail **silently** - the
screen just shows the wrong pixels. So the checks are:

  1. the bytes in art.h equal what the generator draws (regenerated and diffed);
  2. decoding art.h back to pixels reproduces the specs, tile by tile - a
     2bpp round trip through the real bit layout, not a byte-count;
  3. the constraints the hardware imposes: 256 tiles of 16 bytes, the cursor
     (a sprite) below 128, the glyph block inside the array, the card face's
     interior left paper, the cursor's interior left transparent;
  4. every character the C actually draws has a real glyph - the source's
     string literals are scanned, upper-cased, and checked, so a stray
     character cannot ship as a box.
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_art  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ART = os.path.join(ROOT, 'assets', 'art.h')
SOURCES = os.path.join(ROOT, 'src')

fails = []


def check(ok, what):
    print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        fails.append(what)


def tiles_from_header(path):
    """Parse art.h's byte table back into 256 tiles of 16."""
    text = open(path).read()
    open_brace = text.index('art_tiles[256u * 16u] = {')
    body = text[open_brace + len('art_tiles[256u * 16u] = {'):text.index('};', open_brace)]
    body = re.sub(r'/\*.*?\*/', '', body)      # the row-index comments are not tile bytes
    nums = [int(n) for n in re.findall(r'\b\d{1,3}\b', body)]
    return [nums[i * 16:i * 16 + 16] for i in range(256)], nums


def decode_block(tiles):
    """Four tiles (tl, tr, bl, br) -> the 16x16 colour grid they draw together."""
    grid = [[0] * 16 for _ in range(16)]
    for q, tile in enumerate(tiles):
        qx, qy = q % 2, q // 2
        part = decode(tile)
        for y in range(8):
            for x in range(8):
                grid[qy * 8 + y][qx * 8 + x] = part[y][x]
    return grid


def decode(tile):
    """16 bytes -> 8x8 colour grid, the inverse of the 2bpp layout."""
    grid = []
    for y in range(8):
        lo, hi = tile[2 * y], tile[2 * y + 1]
        grid.append([((lo >> (7 - x)) & 1) | (((hi >> (7 - x)) & 1) << 1) for x in range(8)])
    return grid


def main():
    print('art: %s' % os.path.relpath(ART))
    expected = make_art.build_tiles()
    canvases = make_art.build_canvases()
    got, flat = tiles_from_header(ART)

    check(len(flat) == 256 * 16, 'the table is 256 tiles x 16 bytes (%d bytes)' % len(flat))
    check(all(b < 256 for b in flat), 'every byte is a byte')
    check(got == expected, 'every byte matches what the generator draws')

    check(got[make_art.CURSOR_TL] and all(i < 128 for i in
          (make_art.CURSOR_TL, make_art.CURSOR_TR, make_art.CURSOR_BL, make_art.CURSOR_BR)),
          'the cursor tiles are sprite-reachable (index < 128): %d %d %d %d'
          % (make_art.CURSOR_TL, make_art.CURSOR_TR, make_art.CURSOR_BL, make_art.CURSOR_BR))
    check(make_art.GLYPH_BASE + (127 - 32) < 256,
          'the 96 glyphs fit in the array (last index %d)' % (make_art.GLYPH_BASE + 95))

    # a 2bpp round trip through the real bit layout: the decoded tile must be
    # the pattern that was drawn, for one glyph, one suit and the frame
    for name, index in (('A', make_art.GLYPH_BASE + ord('A') - 32),
                        ('spade', make_art.SPADE), ('heart', make_art.HEART),
                        ('diamond', make_art.DIAMOND), ('club', make_art.CLUB),
                        ('wall', make_art.WALL), ('weapon', make_art.WEAPON)):
        check(decode(got[index]) == canvases[index],
              'tile %d (%s) decodes from its bytes back to the pattern drawn' % (index, name))

    a = decode(got[make_art.GLYPH_BASE + ord('A') - 32])
    check(any(v == make_art.INK for row in a for v in row), 'the letter A has ink')
    check(all(v == make_art.PAPER for row in decode(got[make_art.BLANK]) for v in row),
          'tile 0 is blank (a sprite at Y=0 must not draw)')
    check(a[7] == [make_art.PAPER] * 8, 'a glyph leaves row 7 clear, so lines do not touch')

    face = decode(got[make_art.FRAME_ML])
    check(face[3][7] == make_art.PAPER, 'a card face is paper inside its frame')
    check(face[3][0] == make_art.FRAME, 'and the frame is dark grey, not ink (text stays darkest)')
    corner = decode(got[make_art.FRAME_TL])
    check(corner[0][0] == make_art.PAPER, 'the card corner is cut')

    cursor = decode(got[make_art.CURSOR_TL])
    check(cursor[7][7] == make_art.PAPER, 'the cursor interior is transparent (colour 0)')
    check(cursor[0][0] == make_art.INK, 'the cursor edge is ink')

    suits = [decode(got[i]) for i in (make_art.SPADE, make_art.HEART, make_art.DIAMOND, make_art.CLUB)]
    inked = [frozenset((x, y) for y in range(8) for x in range(8) if g[y][x] == make_art.INK)
             for g in suits]
    check(len(set(inked)) == 4, 'the four suits are four distinct silhouettes - DMG has no colour')
    check(all(len(s) > 12 for s in inked), 'each suit fills its cell: %s' % [len(s) for s in inked])

    # The card's centre icon, 16x16, is the same silhouette at 2x - proved by decoding the
    # four tiles back into one grid and comparing the ink with the small tile's, doubled. A
    # "bigger icon" that is a different shape is a new silhouette to learn, and on a DMG
    # screen the shape is the only thing that tells a club from a spade.
    bigs = {}
    for name, small_index, base in (('spade', make_art.SPADE, make_art.BIG_SPAD),
                                    ('heart', make_art.HEART, make_art.BIG_HEAR),
                                    ('diamond', make_art.DIAMOND, make_art.BIG_DIAM),
                                    ('club', make_art.CLUB, make_art.BIG_CLUB)):
        block = decode_block(got[base:base + make_art.BIG_SPAN])
        bigs[name] = frozenset((x, y) for y in range(16) for x in range(16)
                               if block[y][x] == make_art.INK)
        doubled = frozenset((2 * x + dx, 2 * y + dy)
                            for (x, y) in inked[[make_art.SPADE, make_art.HEART,
                                                 make_art.DIAMOND, make_art.CLUB].index(small_index)]
                            for dx in (0, 1) for dy in (0, 1))
        check(bigs[name] == doubled,
              'the 16x16 %s is the 8x8 %s at 2x, tile for tile (%d ink cells)'
              % (name, name, len(bigs[name])))
    check(len(set(bigs.values())) == 4, 'the four 16x16 suits are four distinct silhouettes')
    check(all(len(s) >= 4 * 12 for s in bigs.values()),
          'each 16x16 suit fills its 2x2 block: %s' % sorted(len(s) for s in bigs.values()))
    for name, canvas, base in (('weapon', make_art.weapon_tile(), make_art.BIG_WEAPON),
                              ('potion', make_art.potion_tile(), make_art.BIG_POTION)):
        block = decode_block(got[base:base + make_art.BIG_SPAN])
        doubled = frozenset((2 * x + dx, 2 * y + dy)
                            for y in range(8) for x in range(8) if canvas[y][x] == make_art.INK
                            for dx in (0, 1) for dy in (0, 1))
        check(frozenset((x, y) for y in range(16) for x in range(16)
                        if block[y][x] == make_art.INK) == doubled,
              'the 16x16 %s is the 8x8 %s at 2x, tile for tile' % (name, name))
    check(make_art.BIG_POTION + make_art.BIG_SPAN - 1 < make_art.GLYPH_BASE,
          'the 16x16 icons sit below the glyph block, so they cost no glyph (last index %d)'
          % (make_art.BIG_POTION + 3))
    check(decode(got[make_art.BIG_CLUB + 3]) == make_art.build_canvases()[make_art.BIG_CLUB + 3],
          'a 16x16 icon tile decodes from its bytes back to the pattern drawn')

    # The card frame's top and bottom middle: a face whose middle rows are open reads as
    # four brackets with a rank floating in the dungeon.
    top = decode(got[make_art.FRAME_MT])
    bottom = decode(got[make_art.FRAME_MB])
    check(all(v == make_art.FRAME for v in top[1]) and all(v == make_art.PAPER for v in top[3]),
          'the frame\'s top middle is a 2 px edge over paper')
    check(all(v == make_art.FRAME for v in bottom[6]) and all(v == make_art.PAPER for v in bottom[2]),
          'and the bottom middle closes the face')

    # every character the screens draw needs a real glyph, not the fallback box
    drawn = set()
    for dirpath, _, files in os.walk(SOURCES):
        for name in files:
            if not name.endswith(('.c', '.h')):
                continue
            text = open(os.path.join(dirpath, name)).read()
            for literal in re.findall(r'"((?:[^"\\\n]|\\.)*)"', text):
                for ch in literal.replace('\\n', ' ').replace('\\t', ' '):
                    if ch not in '"\\' and not re.match(r'\\[0-7x]', ch):
                        drawn.add(ch)
    missing = sorted(c for c in drawn if c != ' ' and c.upper() not in make_art.SHAPES)
    check(not missing, 'every character in every string literal has a glyph (missing: %s)'
          % (''.join(missing) if missing else 'none'))
    check(all(c in make_art.SHAPES for c in ' ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'),
          'the alphabet, digits and space are all drawable')

    print('%s: %d/%d tiles with ink' % ('ART OK' if not fails else 'ART FAILED',
                                        sum(1 for t in got if any(t)), len(got)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
