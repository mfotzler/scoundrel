#!/usr/bin/env python3
"""Draws every tile Scoundrel shows on a Game Boy and writes gb/assets/art.h.

Nothing here is art in the designer's sense: it is 8x8 bitmaps computed from
text, which is what makes the result checkable. `check_art.py` decodes the
header back and compares it against these specs, so the tile numbers the C
uses, the bytes the ROM ships and the patterns this file describes cannot
drift apart - and on GB a tile index that runs off the end of the block is
silent, so a check is the only gate that exists.

Layout, and the one rule that shapes it:

  The DMG has ONE 4 KB block of tile data (0x8000..0x8FFF, 256 tiles) shared by
  the background and the sprites. The BG map stores an index into it; a sprite's
  tile number addresses the same array, so **every tile a sprite draws must have
  an index below 128** (0x8000..0x87FF is the sprite half, and 0x8800..0x8FFF is
  the half the BG's 128..255 range reaches). The cursor is a sprite, so it sits
  at 12..15; the 96 glyphs, which only the BG draws, sit at 96..191 and reach
  into the upper half. art.h states this and check_art.py asserts it.

  A tile is 16 bytes: for row N, byte 2N is the LOW colour bit and byte 2N+1 the
  HIGH, MSB first. Four greys: 0 paper, 3 ink.
"""

import os

TILES = 256
INK = 3
PAPER = 0
FRAME = 1          # the card's border: dark grey, not black, so ink text stays darkest
BRICK = 2
MORTAR = 3
HILITE = 1

# Tile numbers. art.h re-exports these as #defines; the C never writes a number.
BLANK, WALL = 0, 1
FRAME_TL, FRAME_TR, FRAME_ML, FRAME_MR, FRAME_BL, FRAME_BR = 2, 3, 4, 5, 6, 7
SPADE, HEART, DIAMOND, CLUB = 8, 9, 10, 11
CURSOR_TL, CURSOR_TR, CURSOR_BL, CURSOR_BR = 12, 13, 14, 15
WEAPON, POTION = 16, 17
SLOT = 18                       # an empty weapon slot: a dashed box
MARK = 19                       # an engaged card: an ink ring, so a card the
                                # player has hit reads as hit
# The card's centre icon, as 16x16: four tiles, in this order - top-left, top-right,
# bottom-left, bottom-right. A card's whole identity is its rank and its kind, and the
# kind is the centre: a suit, a weapon, a potion. At 8x8 it is one blob in a 40x40 card
# and a player cannot tell a club from a spade, so each is the same silhouette at 2x.
BIG_SPAN = 4                    # tiles per big icon, in the order above
BIG_SPAD, BIG_HEAR, BIG_DIAM, BIG_CLUB = 20, 24, 28, 32
BIG_WEAPON, BIG_POTION = 36, 40
FRAME_MT, FRAME_MB = 44, 45     # the card frame's top and bottom middle edge
GLYPH_BASE = 96                 # ASCII 32..127 -> 96..191

# The 5x7 cell. Seven rows of five, drawn into an 8x8 tile at columns 1..5 and
# rows 0..6, leaving row 7 clear so lines of text do not touch. Lowercase maps
# to the same shapes: every string this port draws is upper case (the SNES port
# uppercases text the same way, for its 5x8 font).
SHAPES = {
    ' ': "00000 00000 00000 00000 00000 00000 00000".split(),
    '!': "00100 00100 00100 00100 00100 00000 00100".split(),
    '"': "01010 01010 00000 00000 00000 00000 00000".split(),
    '#': "01010 01010 11111 01010 11111 01010 01010".split(),
    '$': "00100 01111 10100 00100 00101 11110 00100".split(),
    '%': "11000 11001 00010 00100 01000 10011 00011".split(),
    '&': "01100 10001 10010 01100 10001 10001 01111".split(),
    "'": "00100 00100 00000 00000 00000 00000 00000".split(),
    '(': "00010 00100 01000 01000 01000 00100 00010".split(),
    ')': "01000 00100 00010 00010 00010 00100 01000".split(),
    '*': "00000 10101 01110 11111 01110 10101 00000".split(),
    '+': "00000 00100 00100 11111 00100 00100 00000".split(),
    ',': "00000 00000 00000 00000 00000 00100 01000".split(),
    '-': "00000 00000 00000 11111 00000 00000 00000".split(),
    '.': "00000 00000 00000 00000 00000 01100 01100".split(),
    '/': "00001 00001 00010 00100 01000 10000 10000".split(),
    '0': "01110 10001 10011 10101 11001 10001 01110".split(),
    '1': "00100 01100 00100 00100 00100 00100 01110".split(),
    '2': "01110 10001 00001 00010 00100 01000 11111".split(),
    '3': "11111 00010 00100 00010 00001 10001 01110".split(),
    '4': "00010 00110 01010 10010 11111 00010 00010".split(),
    '5': "11111 10000 11110 00001 00001 10001 01110".split(),
    '6': "00110 01000 10000 11110 10001 10001 01110".split(),
    '7': "11111 00001 00010 00100 01000 01000 01000".split(),
    '8': "01110 10001 10001 01110 10001 10001 01110".split(),
    '9': "01110 10001 10001 01111 00001 00010 01100".split(),
    ':': "00000 01100 01100 00000 01100 01100 00000".split(),
    ';': "00000 01100 01100 00000 01100 01000 10000".split(),
    '<': "00010 00100 01000 10000 01000 00100 00010".split(),
    '=': "00000 00000 11111 00000 11111 00000 00000".split(),
    '>': "01000 00100 00100 00010 00100 00100 01000".split(),
    '?': "01110 10001 00001 00010 00100 00000 00100".split(),
    '@': "01110 10001 10111 10101 10111 10000 01110".split(),
    'A': "01110 10001 10001 11111 10001 10001 10001".split(),
    'B': "11110 10001 10001 11110 10001 10001 11110".split(),
    'C': "01110 10001 10000 10000 10000 10001 01110".split(),
    'D': "11110 10001 10001 10001 10001 10001 11110".split(),
    'E': "11111 10000 10000 11110 10000 10000 11111".split(),
    'F': "11111 10000 10000 11110 10000 10000 10000".split(),
    'G': "01110 10001 10000 10111 10001 10001 01111".split(),
    'H': "10001 10001 10001 11111 10001 10001 10001".split(),
    'I': "01110 00100 00100 00100 00100 00100 01110".split(),
    'J': "00111 00010 00010 00010 00010 10010 01100".split(),
    'K': "10001 10010 10100 11000 10100 10010 10001".split(),
    'L': "10000 10000 10000 10000 10000 10000 11111".split(),
    'M': "10001 11011 10101 10101 10001 10001 10001".split(),
    'N': "10001 11001 10101 10011 10001 10001 10001".split(),
    'O': "01110 10001 10001 10001 10001 10001 01110".split(),
    'P': "11110 10001 10001 11110 10000 10000 10000".split(),
    'Q': "01110 10001 10001 10001 10101 10010 01101".split(),
    'R': "11110 10001 10001 11110 10100 10010 10001".split(),
    'S': "01111 10000 10000 01110 00001 00001 11110".split(),
    'T': "11111 00100 00100 00100 00100 00100 00100".split(),
    'U': "10001 10001 10001 10001 10001 10001 01110".split(),
    'V': "10001 10001 10001 10001 10001 01010 00100".split(),
    'W': "10001 10001 10001 10101 10101 11011 10001".split(),
    'X': "10001 10001 01010 00100 01010 10001 10001".split(),
    'Y': "10001 10001 01010 00100 00100 00100 00100".split(),
    'Z': "11111 00001 00010 00100 01000 10000 11111".split(),
    '[': "01110 01000 01000 01000 01000 01000 01110".split(),
    '\\': "10000 10000 01000 00100 00010 00001 00001".split(),
    ']': "01110 00010 00010 00010 00010 00010 01110".split(),
    '^': "00100 01010 10001 00000 00000 00000 00000".split(),
    '_': "00000 00000 00000 00000 00000 00000 11111".split(),
    '`': "01000 00100 00000 00000 00000 00000 00000".split(),
    '{': "00010 00100 00100 01000 00100 00100 00010".split(),
    '|': "00100 00100 00100 00100 00100 00100 00100".split(),
    '}': "01000 00100 00100 00010 00100 00100 01000".split(),
    '~': "00000 01000 10101 00010 00000 00000 00000".split(),
}
BOX = "11111 10001 10001 10001 10001 10001 11111".split()  # a glyph with no shape


def rows_of(ch):
    """The seven rows of a glyph, upper case, falling back to a box."""
    up = ch.upper()
    return SHAPES.get(up, SHAPES.get(ch, BOX))


# ── the pixel canvas ────────────────────────────────────────────────────────

def blank():
    return [[PAPER] * 8 for _ in range(8)]


def fill(canvas, colour):
    for y in range(8):
        for x in range(8):
            canvas[y][x] = colour
    return canvas


def rect(canvas, x0, y0, x1, y1, colour):
    for y in range(max(0, y0), min(8, y1 + 1)):
        for x in range(max(0, x0), min(8, x1 + 1)):
            canvas[y][x] = colour
    return canvas


def px(canvas, x, y, colour):
    if 0 <= x < 8 and 0 <= y < 8:
        canvas[y][x] = colour


def encode(canvas):
    """8x8 colour grid -> 16 GB 2bpp bytes (low plane, high plane, per row)."""
    out = []
    for y in range(8):
        lo = hi = 0
        for x in range(8):
            c = canvas[y][x]
            lo |= (c & 1) << (7 - x)
            hi |= ((c >> 1) & 1) << (7 - x)
        out += [lo, hi]
    return out


# ── the tiles ───────────────────────────────────────────────────────────────

def glyph_tile(ch):
    """A 5x7 glyph, ink 3 on paper 0, at columns 1..5, rows 0..6."""
    c = blank()
    for y, row in enumerate(rows_of(ch)):
        for x, bit in enumerate(row):
            if bit == '1':
                px(c, x + 1, y, INK)
    return c


# The four suits, as 8x8 silhouettes. Monochrome means the shape is the only
# thing that tells a heart from a diamond, so each is a distinct outline: spade
# pointed at the top, heart two-lobed at the top, diamond symmetric, club a
# trefoil over a stem. '#' is ink.
SUIT_ART = {
    'spade': ("...#....", "..###...", ".#####..", "#######.",
              "#######.", ".#####..", "..###...", "..#.#..."),
    'heart': (".##.##..", "#######.", "#######.", "#######.",
              ".#####..", "..###...", "...#....", "........"),
    'diamond': ("...#....", "..###...", ".#####..", "#######.",
                ".#####..", "..###...", "...#....", "........"),
    'club': ("..###...", ".#####..", ".#####..", "#######.",
             "#######.", "..###...", "..###...", "..###..."),
}


def suit_tile(shape):
    c = blank()
    for y, row in enumerate(SUIT_ART[shape]):
        for x, bit in enumerate(row):
            if bit == '#':
                px(c, x, y, INK)
    return c


def scale2(grid):
    """An 8x8 truth grid as a 16x16 icon: the four tiles (tl, tr, bl, br).

    Every pixel becomes a 2x2 block, so the shape is the same shape, only twice
    the size, and the gate proves that by decoding the four tiles back and
    comparing the ink with the small tile's, scaled. The suit silhouettes use
    columns 0..6 of their cell, so the scaled icon is 14 wide by 16 tall and
    fills its 2x2 block edge to edge."""
    out = []
    for qy in (0, 1):
        for qx in (0, 1):
            c = blank()
            for y in range(8):
                for x in range(8):
                    if grid[y][x]:
                        for dy in (0, 1):
                            for dx in (0, 1):
                                px(c, 2 * x - 8 * qx + dx, 2 * y - 8 * qy + dy, INK)
            out.append(c)
    return tuple(out)


def shape_grid(shape):
    """A SUIT_ART pattern ('#' is ink) as a truth grid."""
    return [[1 if bit == '#' else 0 for bit in row] for row in shape]


def canvas_grid(canvas):
    """A drawn canvas as a truth grid: its ink cells are the shape."""
    return [[1 if v == INK else 0 for v in row] for row in canvas]


def frame_side_tile(side):
    """The middle of the card frame's top or bottom edge: the border, 2 px thick, and
    paper below it. The corner tiles carry their own edge, so a face without these two
    has its rank row and its bottom row open in the middle - four brackets, which is
    what a card looked like: the eye read the rank floating in the dungeon."""
    c = fill(blank(), PAPER)
    if side == 'top':
        rect(c, 0, 0, 7, 1, FRAME)
    else:
        rect(c, 0, 6, 7, 7, FRAME)
    return c


def frame_tile(corner, side):
    """The card face: paper white inside a 2 px dark-grey border, corners cut.

    A card is 4x5 of these (32x40 px). The border is FRAME (dark grey), not
    ink, so the black suit and rank stay the darkest thing on the card."""
    c = fill(blank(), PAPER)
    if side == 'top':
        rect(c, 0, 0, 7, 1, FRAME)
    elif side == 'bottom':
        rect(c, 0, 6, 7, 7, FRAME)
    if corner == 'left':
        rect(c, 0, 0, 1, 7, FRAME)
    else:
        rect(c, 6, 0, 7, 7, FRAME)
    # cut the corner so a card reads as a card, not as a rectangle of pixels
    cuts = {('left', 'top'): ((0, 0), (1, 0), (0, 1)),
            ('right', 'top'): ((7, 0), (6, 0), (7, 1)),
            ('left', 'bottom'): ((0, 7), (1, 7), (0, 6)),
            ('right', 'bottom'): ((7, 7), (6, 7), (7, 6))}
    for (x, y) in cuts.get((corner, side), ()):
        px(c, x, y, PAPER)
    return c


def wall_tile():
    """The dungeon: brick in colour 2, mortar 3, one highlight row so the wall
    has a face. Dark, because the cards on it are white."""
    c = fill(blank(), BRICK)
    rect(c, 0, 0, 7, 3, BRICK)
    rect(c, 0, 3, 7, 3, MORTAR)           # horizontal mortar
    rect(c, 0, 4, 7, 7, BRICK)
    rect(c, 3, 0, 3, 2, MORTAR)           # upper course, vertical joint
    rect(c, 0, 4, 0, 7, MORTAR)           # lower course, offset joint
    rect(c, 7, 4, 7, 7, MORTAR)
    rect(c, 0, 4, 7, 4, HILITE)
    rect(c, 0, 0, 7, 0, HILITE)
    return c


def slot_tile():
    """An empty weapon slot: a dashed outline on paper, so an empty room reads
    as empty space and not as a black hole."""
    c = fill(blank(), PAPER)
    for i in (0, 2, 4, 6):
        rect(c, i, 0, i, 0, FRAME)
        rect(c, i + 1, 7, i + 1, 7, FRAME)
    for j in (1, 3, 5):
        rect(c, 0, j, 0, j, FRAME)
        rect(c, 7, j + 1, 7, j + 1, FRAME)
    return c


def mark_tile():
    """An engaged card: an ink ring on paper. The room keeps its cards when the
    player hits one, so the band has to show which ones are already engaged."""
    c = fill(blank(), PAPER)
    rect(c, 0, 0, 7, 1, INK)
    rect(c, 0, 6, 7, 7, INK)
    rect(c, 0, 0, 1, 7, INK)
    rect(c, 6, 0, 7, 7, INK)
    return c


def weapon_tile():
    """A dagger, point up-left: the weapon the player carries."""
    c = blank()
    for i in range(5):
        px(c, 1 + i, 4 - i, INK)          # blade
    px(c, 1, 4, INK)
    rect(c, 2, 4, 5, 5, INK)              # guard
    rect(c, 4, 5, 6, 7, INK)              # grip
    return c


def potion_tile():
    c = blank()
    rect(c, 3, 0, 4, 1, INK)              # neck
    rect(c, 2, 2, 5, 2, INK)              # shoulder
    rect(c, 1, 3, 6, 7, INK)              # body
    rect(c, 3, 4, 5, 6, PAPER)            # glass
    px(c, 3, 5, INK)
    return c


def cursor_tile(qx, qy):
    """The 16x16 cursor as 2x2 tiles: a 2 px ink box, interior transparent
    (colour 0) so it draws over a card instead of erasing it.

    Sprites on DMG index the same tile array the background uses, and only the
    first 128 entries are reachable, so these four numbers are pinned low."""
    c = blank()
    if qy == 0:
        rect(c, 0, 0, 7, 1, INK)          # top edge
    else:
        rect(c, 0, 6, 7, 7, INK)          # bottom edge
    if qx == 0:
        rect(c, 0, 0, 1, 7, INK)          # left edge
    else:
        rect(c, 6, 0, 7, 7, INK)          # right edge
    return c


def build_canvases():
    """tile number -> the 8x8 colour grid drawn for it, index order."""
    canvases = [fill(blank(), PAPER) for _ in range(TILES)]

    def put(index, canvas):
        canvases[index] = canvas

    put(WALL, wall_tile())
    put(FRAME_TL, frame_tile('left', 'top'))
    put(FRAME_TR, frame_tile('right', 'top'))
    put(FRAME_ML, frame_tile('left', 'middle'))
    put(FRAME_MR, frame_tile('right', 'middle'))
    put(FRAME_BL, frame_tile('left', 'bottom'))
    put(FRAME_BR, frame_tile('right', 'bottom'))
    put(SPADE, suit_tile('spade'))
    put(HEART, suit_tile('heart'))
    put(DIAMOND, suit_tile('diamond'))
    put(CLUB, suit_tile('club'))
    put(CURSOR_TL, cursor_tile(0, 0))
    put(CURSOR_TR, cursor_tile(1, 0))
    put(CURSOR_BL, cursor_tile(0, 1))
    put(CURSOR_BR, cursor_tile(1, 1))
    put(WEAPON, weapon_tile())
    put(POTION, potion_tile())
    put(SLOT, slot_tile())
    put(MARK, mark_tile())
    for base, shape in ((BIG_SPAD, 'spade'), (BIG_HEAR, 'heart'),
                        (BIG_DIAM, 'diamond'), (BIG_CLUB, 'club')):
        for i, tile in enumerate(scale2(shape_grid(SUIT_ART[shape]))):
            put(base + i, tile)
    for base, canvas in ((BIG_WEAPON, weapon_tile()), (BIG_POTION, potion_tile())):
        for i, tile in enumerate(scale2(canvas_grid(canvas))):
            put(base + i, tile)
    put(FRAME_MT, frame_side_tile('top'))
    put(FRAME_MB, frame_side_tile('bottom'))
    for code in range(32, 128):
        put(GLYPH_BASE + code - 32, glyph_tile(chr(code)))
    return canvases


def build_tiles():
    """tile number -> the 16 GB 2bpp bytes, for all 256."""
    return [encode(canvas) for canvas in build_canvases()]


OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'art.h')


def emit(tiles):
    lines = []
    add = lines.append
    add('/* art.h - the Game Boy tile set, GENERATED by gb/tools/make_art.py. Do not edit. */')
    add('')
    add('/* One 4 KB block of 2bpp tile data, indexed 0..255, shared by the background and the')
    add(' * sprites. A BG map entry indexes it directly from 0x8000; a sprite\'s tile number')
    add(' * indexes the same array and reaches only 0..127, so every tile a sprite draws is low')
    add(' * (the cursor: CURSOR_*) and the glyphs, which only the BG draws, may sit above 128.')
    add(' * 16 bytes per tile: row N is bytes 2N (low colour bit) and 2N+1 (high), MSB first.')
    add(' * The four greys: 0 paper, 1 frame/dark grey, 2 brick, 3 ink.')
    add(' */')
    add('')
    add('#ifndef GB_ART_H')
    add('#define GB_ART_H')
    add('')
    add('#include <stdint.h>')
    add('')
    add('#define TILE_BLANK        0')
    add('#define TILE_WALL         1')
    add('#define TILE_FRAME_TL     2')
    add('#define TILE_FRAME_TR     3')
    add('#define TILE_FRAME_ML     4')
    add('#define TILE_FRAME_MR     5')
    add('#define TILE_FRAME_BL     6')
    add('#define TILE_FRAME_BR     7')
    add('#define TILE_SPADE        8')
    add('#define TILE_HEART        9')
    add('#define TILE_DIAMOND     10')
    add('#define TILE_CLUB        11')
    add('#define TILE_CURSOR_TL   12')
    add('#define TILE_CURSOR_TR   13')
    add('#define TILE_CURSOR_BL   14')
    add('#define TILE_CURSOR_BR   15')
    add('#define TILE_WEAPON      16')
    add('#define TILE_POTION      17')
    add('#define TILE_SLOT        18')
    add('#define TILE_MARK        19')
    add('')
    add('/* A card\'s centre icon, 16x16: the four tiles at BASE, BASE+1, BASE+2, BASE+3, in')
    add(' * the order top-left, top-right, bottom-left, bottom-right. The centre is where a')
    add(' * card\'s kind is read - a suit, a weapon, a potion - and at 8x8 it is one blob in a')
    add(' * 40x40 face, so each is the same silhouette at 2x. The small suit stays where a')
    add(' * playing card puts it, beside the rank. These are BG-only and sit below the glyph')
    add(' * block, so they cost no glyph slot; the cursor is still the only tile a sprite draws. */')
    for name, base, span in (('TILE_BIG_SPADE', BIG_SPAD, BIG_SPAN),
                             ('TILE_BIG_HEART', BIG_HEAR, BIG_SPAN),
                             ('TILE_BIG_DIAMOND', BIG_DIAM, BIG_SPAN),
                             ('TILE_BIG_CLUB', BIG_CLUB, BIG_SPAN),
                             ('TILE_BIG_WEAPON', BIG_WEAPON, BIG_SPAN),
                             ('TILE_BIG_POTION', BIG_POTION, BIG_SPAN)):
        add('#define %-17s%2d   /* tiles %d..%d: tl, tr, bl, br */'
            % (name, base, base, base + span - 1))
    add('#define TILE_FRAME_MT    %2d   /* the frame\'s top middle edge */' % FRAME_MT)
    add('#define TILE_FRAME_MB    %2d   /* and its bottom: corners alone are brackets */' % FRAME_MB)
    add('#define GLYPH_BASE       96   /* ASCII 32..127 -> 96..191; 256 entries in all */')
    add('')
    add('/* The DMG palettes: four greys, chosen so paper is white and ink is black. BGP indexes')
    add(' * the background tiles by colour; OBP0 the cursor. 0xE4 is (0,1,2,3) -> white to black.')
    add(' */')
    add('#define PAL_GREYS       0xE4u  /* 0 white, 1 dark grey, 2 mid grey, 3 black */')
    add('#define PAL_CURSOR      0xE4u')
    add('')
    add('/* ASCII -> tile index. A character with no glyph becomes a box, by the generator. */')
    add('#define GLYPH(c) (uint8_t)(GLYPH_BASE + ((unsigned char)(c) - 32u))')
    add('')
    add('#define TILES_BYTES (256u * 16u)')
    add('')
    add('/* clang-format off */')
    add('static const uint8_t art_tiles[256u * 16u] = {')
    for index, tile in enumerate(tiles):
        body = ', '.join('%3u' % b for b in tile)
        add('    /* %3d */ %s,' % (index, body))
    add('};')
    add('/* clang-format on */')
    add('')
    add('#endif /* GB_ART_H */')
    return '\n'.join(lines) + '\n'


def main():
    tiles = build_tiles()
    text = emit(tiles)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w') as handle:
        handle.write(text)
    used = sum(1 for i, t in enumerate(tiles) if any(t))
    print('wrote %s: %d tiles, %d with ink, %d bytes'
          % (os.path.relpath(OUT), len(tiles), used, len(tiles) * 16))


if __name__ == '__main__':
    main()
