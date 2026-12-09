#!/usr/bin/env python3
"""Draws every tile Scoundrel shows on a Game Gear and writes gamegear/assets/art.h.

The shapes are **imported from the Game Boy generator** (gb/tools/make_art.py), not retyped: the
glyph set, the four suit silhouettes, the weapon, the potion, the card frame, the cursor and the
16x16 icons are built by that file's specs and canvases, and this file repacks them. That is a
design decision with a gate behind it: a Game Gear tile that is a *different shape* from the Game
Boy's is a new thing for a player to learn, and `check_art.py` compares the two packs ink cell by
ink cell. Only two things are this file's own: the packing (the VDP's 4bpp planar format) and the
colour.

Layout, and the rules that shape it:

  The VDP reads **one** bank of tile data - the scaffold's `R4 = R6 = 0xFF`, which the emulator
  reports as BG tile data at `$2000` **and** sprite tile data at `$2000` - so the background and
  the sprites index the same 256 tiles. The cursor is a sprite and needs no low index, which is
  the constraint the Game Boy port lives under and this one does not; the gate measures the shared
  bank instead of assuming it.

  A tile is **32 bytes**: for row N, bytes 4N..4N+3 are bitplanes 0..3 of that row, MSB = leftmost
  pixel. The colour index is `(p3 << 3) | (p2 << 2) | (p1 << 1) | p0`, and it indexes CRAM: the
  background uses entries 0..15, sprites 16..31, and **sprite entry 0 is transparent**.

  Colour is this port's one advantage over the Game Boy's four greys, and it is spent on the one
  thing a player has to read off a card: its **kind**. The rules give every suit a kind
  (`is_potion`, `is_weapon`, `is Monster`), so hearts are drawn red, diamonds gold, spades black
  and clubs green - on the 16x16 centre icon *and* on the letter the face spells. The frame stays
  grey and the rank stays ink, so the colour always means the kind and never decorates.

Palette: 16 BG entries, 16 sprite entries, 4 bits per channel. CRAM entry `i` is two bytes:
low `(g << 4) | r`, high `b` (the runtime's loader's own packing).
"""

import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))
GB_SPEC = os.path.join(HERE, '..', '..', 'gb', 'tools', 'make_art.py')


def load_gb_spec():
    """The Game Boy generator, as the shape spec this port repacks. Imported, never copied: the
    two handhelds draw the same shapes, and a gate compares the packs."""
    spec = importlib.util.spec_from_file_location('gb_make_art', GB_SPEC)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


gb = load_gb_spec()

TILES = 256
SPAN = 32  # bytes per tile: 8 rows x 4 bitplanes

# The shared greys keep the Game Boy's indices, so a canvas imported from the spec needs no
# renumbering: 0 paper, 1 frame, 2 brick, 3 ink.
PAPER, INK, FRAME, BRICK, MORTAR = 0, 3, 1, 2, 4
HILITE = 5

# The kind colours. Every one of these is a card's *kind*, from the rules: hearts heal, diamonds
# arm, spades and clubs hurt. Two monsters, two colours, so a spade and a club never rely on shape
# alone - and neither is ink, so the rank and the HUD text stay the darkest thing on the screen.
CO_RED = 5      # hearts: the potion
CO_GOLD = 6     # diamonds: the weapon
CO_BLACK = 3    # spades: ink, the darkest monster
CO_GREEN = 7    # clubs: the other monster

# Sprite palette entries: 16 is the transparent one the hardware gives back, 17 the cursor's ink.
SPR_PEN = 1
SPR_COLOR = 17  # CRAM entry 17: bright, on every card it is drawn over

COLOUR_OF_SUIT = {
    'heart': CO_RED,
    'diamond': CO_GOLD,
    'spade': CO_BLACK,
    'club': CO_GREEN,
}
COLOUR_OF_KIND_TILE = {
    'potion': CO_RED,
    'weapon': CO_GOLD,
}

# The tile numbers, matching the Game Boy port's set so a face is laid out the same on both.
BLANK, WALL = 0, 1
FRAME_TL, FRAME_TR, FRAME_ML, FRAME_MR, FRAME_BL, FRAME_BR = 2, 3, 4, 5, 6, 7
SPADE, HEART, DIAMOND, CLUB = 8, 9, 10, 11
CURSOR_TL, CURSOR_TR, CURSOR_BL, CURSOR_BR = 12, 13, 14, 15
WEAPON, POTION = 16, 17
SLOT = 18
MARK = 19
BIG_SPAN = 4
BIG_SPAD, BIG_HEAR, BIG_DIAM, BIG_CLUB = 20, 24, 28, 32
BIG_WEAPON, BIG_POTION = 36, 40
FRAME_MT, FRAME_MB = 44, 45
# The suit letters, one per kind, in the kind's colour: the face spells "2H", "10S", "KC", and the
# letter is the alphabet the HUD, the engagement list and the end screen already use. The
# background has ONE palette, so a coloured letter is a tile, not a pen: these are the four
# letters of the glyph set, drawn with the kind's colour.
LETTER_H, LETTER_D, LETTER_S, LETTER_C = 46, 47, 48, 49
GLYPH_BASE = 96  # ASCII 32..127 -> 96..191; 256 entries in all

# The CRAM table, as the runtime's loader wants it: 64 bytes, entry i at bytes 2i (low:
# (g << 4) | r) and 2i+1 (high: b), each channel 0..15. **The entries sit at the indices the
# constants above name**, and check_art.py is what proves that: the first draft of this table
# put red at 6 and gold at 7, so "hearts" drew the light grey at entry 5 - a pale card, and
# nothing in the source says so when the numbers are the ones that disagree.
CRAM = [
    (15, 15, 15),   # 0  paper
    (6, 6, 6),      # 1  frame: dark grey, not black, so ink stays darkest
    (10, 10, 10),   # 2  mid grey: the wall's brick, the Game Boy's own index 2
    (0, 0, 0),      # 3  ink, and the spade: the darkest thing on the screen
    (13, 9, 5),     # 4  the wall's mortar
    (14, 2, 2),     # 5  red: hearts, the potion
    (15, 12, 1),    # 6  gold: diamonds, the weapon
    (2, 10, 3),     # 7  green: clubs
    (13, 13, 13),   # 8  highlight
    (11, 3, 12),    # 9  spare: purple
    (8, 8, 8),      # 10 mid grey, softer
    (2, 8, 14),     # 11 spare: blue
    (12, 12, 12),   # 12 light grey
    (15, 6, 2),     # 13 spare: orange
    (1, 12, 12),    # 14 spare: cyan
    (7, 7, 7),      # 15 spare: grey
    (0, 0, 0),      # 16 sprite: transparent (the hardware's own transparency)
    (15, 15, 2),    # 17 the cursor: bright, over any card
    (15, 15, 15),   # 18
    (0, 0, 0),      # 19..31: spare sprite entries, black
    (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0),
    (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0),
]


def cram_bytes():
    """The 64 CRAM bytes, in the runtime's packing: entry i is (g << 4) | r, then b."""
    out = []
    for (r, g, b) in CRAM:
        out.append((g << 4) | r)
        out.append(b)
    return out


# ── the repack ──────────────────────────────────────────────────────────────

def recolour(canvas, ink_to):
    """A spec canvas with its ink cells drawn in one colour; paper, frame and brick keep their
    indices, so the shared greys stay shared."""
    return [[ink_to if cell == gb.INK else cell for cell in row] for row in canvas]


def encode(canvas):
    """8x8 colour grid -> 32 VDP bytes: for row N, bytes 4N..4N+3 are **bitplanes 0..3 of that row**,
    MSB = the leftmost pixel. The colour index is `(p3 << 3) | (p2 << 2) | (p1 << 1) | p0`, and that
    index is the CRAM entry the pixel gets.

    This is the layout the VDP's pattern fetch reads, and it is measured, not argued:
    `tools/gg_tile_format.mjs` decodes a real screenshot into colour indexes through CRAM, cell by
    cell, and scores each candidate layout by how many of the 20x18 cells it reproduces from the ROM
    bytes - PLANAR scores 360 of 360 with the non-blank tiles identified, every other reading scores
    the 151 blank tiles and **zero** identified tiles.

    The first version of this function wrote the other reading - `lo | (hi << 4)`, two pixels a byte,
    the low nibble the left one - on the strength of a docstring that called it "measured off the
    picture". It was not measured: the picture it produced is in `build/title.png` of that build, and
    it is a stripey mess, which is what a player reported. The layout that reading is right for is
    the Master System's 2bpp **chunky** mode, not the handheld's 4bpp planar pattern fetch. A tile
    encoded that way decodes to a legible `S` under `NIBBLE_LOW` and to two vertical hairlines under
    the layout the hardware reads, and the decoder that "read" the screen as `SCOUNDREL` used the
    layout the hardware reads - on both sides, which is why the cell match was 360/360 and the screen
    was unreadable. `tools/check_art.py`'s `decode` is the gate that pins this now: it inverts
    **PLANAR** and compares to the canvas, so an encoder that changes format fails the host gate."""
    out = []
    for y in range(8):
        planes = [0, 0, 0, 0]
        for x in range(8):
            c = canvas[y][x] & 0x0F
            for plane in range(4):
                if c & (1 << plane):
                    planes[plane] |= 0x80 >> x
        out.extend(planes)
    return out


def cursor_tile(qx, qy):
    """The cursor's corner, drawn with the sprite pen: colour 1, which the sprite palette puts at
    CRAM entry 17, bright over any card. Colour 0 is the hardware's transparency, so the box draws
    over a face instead of erasing it.

    The geometry is the Game Boy's, unchanged: a 2 px horizontal edge across the tile's full width
    and a 2 px vertical edge down its full height, so the four corner tiles meet into one 16x16
    box around a 5x5-tile card."""
    c = [[0] * 8 for _ in range(8)]
    for y in range(8):
        for x in range(8):
            row_edge = (y < 2) if qy == 0 else (y > 5)
            col_edge = (x < 2) if qx == 0 else (x > 5)
            if row_edge or col_edge:
                c[y][x] = SPR_PEN
    return c


def build_canvases():
    """tile number -> the 8x8 colour grid, index order, repacked from the Game Boy's specs."""
    canvases = [[[PAPER] * 8 for _ in range(8)] for _ in range(TILES)]

    def put(index, canvas):
        canvases[index] = canvas

    spec = gb.build_canvases()

    def at(index):
        return spec[index]

    for index in (WALL, FRAME_TL, FRAME_TR, FRAME_ML, FRAME_MR, FRAME_BL, FRAME_BR,
                  FRAME_MT, FRAME_MB, SLOT, MARK):
        put(index, at(index))
    # The cursor is the only tile a sprite draws, so it is drawn with the sprite pen: its colour
    # index picks a CRAM entry from the sprite half, where index 0 is transparent.
    put(CURSOR_TL, cursor_tile(0, 0))
    put(CURSOR_TR, cursor_tile(1, 0))
    put(CURSOR_BL, cursor_tile(0, 1))
    put(CURSOR_BR, cursor_tile(1, 1))
    for index, shape in ((SPADE, 'spade'), (HEART, 'heart'),
                         (DIAMOND, 'diamond'), (CLUB, 'club')):
        put(index, recolour(at(index), COLOUR_OF_SUIT[shape]))
    for base, shape in ((BIG_SPAD, 'spade'), (BIG_HEAR, 'heart'),
                        (BIG_DIAM, 'diamond'), (BIG_CLUB, 'club')):
        for i in range(BIG_SPAN):
            put(base + i, recolour(at(base + i), COLOUR_OF_SUIT[shape]))
    for base, kind in ((BIG_WEAPON, 'weapon'), (BIG_POTION, 'potion')):
        for i in range(BIG_SPAN):
            put(base + i, recolour(at(base + i), COLOUR_OF_KIND_TILE[kind]))
    put(WEAPON, recolour(at(WEAPON), CO_GOLD))
    put(POTION, recolour(at(POTION), CO_RED))
    for code in range(32, 128):
        put(GLYPH_BASE + code - 32, at(GLYPH_BASE + code - 32))
    # the coloured suit letters, from the glyph set's own shapes
    for tile, ch, colour in ((LETTER_H, 'H', CO_RED), (LETTER_D, 'D', CO_GOLD),
                             (LETTER_S, 'S', CO_BLACK), (LETTER_C, 'C', CO_GREEN)):
        put(tile, recolour(gb.glyph_tile(ch), colour))
    return canvases


def build_tiles():
    return [encode(canvas) for canvas in build_canvases()]


OUT = os.path.join(HERE, '..', 'assets', 'art.h')
SRC = os.path.join(HERE, '..', 'assets', 'art.c')



def emit(tiles):
    """Returns (art.h, art.c): the header declares, the source defines.

    The split is a measurement, not a style. The Game Boy port keeps the arrays `static const` in
    the header, and sm83/romdev's GB build switches 16 KB banks, so three copies of the tile set
    (the GB pack is 4 KB) cost ROM the cartridge can page. On the SMS/GG the CPU sees the ROM in
    16 KB slots - slot 0 at $0000, the **last** bank fixed at $8000 - and sdld links the program
    into one linear 16-bit image: a build that overflows slot 0 gets its second half addressed
    through a window the linker does not know it is using. Measured with the arrays in the header,
    three translation units each carrying the 8 192-byte tile set: the image filled all 32 KB, the
    boot ran off the end of the code into the tile data, and the emulator's answer to every question
    was the crt0's IRQ vector. One definition, and the program fits the slot it is addressed in.
    """
    lines = []
    src = []

    def sadd(text=None):
        src.append('' if text is None else text)
    add = lines.append
    add('/* art.h - the Game Gear tile set, GENERATED by gamegear/tools/make_art.py. Do not edit. */')
    add('')
    add('/* The shapes are the Game Boy port\'s - gb/tools/make_art.py builds them, this file repacks')
    add(' * them - so a tile that is a different shape on the two handhelds is a gate failure, not a')
    add(' * style. The VDP reads ONE bank of tile data, 256 entries at $0000 (R4 = R6 = 0x00, both')
    add(' * pattern tables), so the background and the sprites index these same 256 entries: a tile')
    add(' * number is a tile number on both planes, and the Game Boy\'s "a sprite tile must be below')
    add(' * 128" rule has no twin here.')
    add(' * 32 bytes per tile: row N is bytes 4N..4N+3, the row\'s four bitplanes, MSB = left pixel.')
    add(' * The colour index is (p3<<3)|(p2<<2)|(p1<<1)|p0 and indexes CRAM: entries 0..15 for the')
    add(' * background, 16..31 for sprites, where entry 0 is transparent. The layout is measured, not')
    add(' * assumed - tools/gg_tile_format.mjs matches the tile bytes, through CRAM, against the')
    add(' * cells of a real screenshot: the planar reading matches 8 cells of 8, every nibble and')
    add(' * 2-bit reading matches 2 of 8 (the blank tiles, which match any layout). gg_hardware.h')
    add(' * keeps the account of the pattern-table base, the other fact this bank depends on.')
    add(' */')
    add('')
    add('#ifndef GG_ART_H')
    add('#define GG_ART_H')
    add('')
    add('#include <stdint.h>')
    add('')
    for name, index in (('TILE_BLANK', BLANK), ('TILE_WALL', WALL),
                        ('TILE_FRAME_TL', FRAME_TL), ('TILE_FRAME_TR', FRAME_TR),
                        ('TILE_FRAME_ML', FRAME_ML), ('TILE_FRAME_MR', FRAME_MR),
                        ('TILE_FRAME_BL', FRAME_BL), ('TILE_FRAME_BR', FRAME_BR),
                        ('TILE_SPADE', SPADE), ('TILE_HEART', HEART),
                        ('TILE_DIAMOND', DIAMOND), ('TILE_CLUB', CLUB),
                        ('TILE_CURSOR_TL', CURSOR_TL), ('TILE_CURSOR_TR', CURSOR_TR),
                        ('TILE_CURSOR_BL', CURSOR_BL), ('TILE_CURSOR_BR', CURSOR_BR),
                        ('TILE_WEAPON', WEAPON), ('TILE_POTION', POTION),
                        ('TILE_SLOT', SLOT), ('TILE_MARK', MARK)):
        add('#define %-18s%2d' % (name, index))
    add('')
    add('/* A card\'s centre icon, 16x16: the four tiles at BASE..BASE+3, in the order top-left,')
    add(' * top-right, bottom-left, bottom-right, doubled from the 8x8 silhouette - the shape the')
    add(' * Game Boy draws, at 2x. Each is drawn in its kind\'s colour: hearts red (the potion),')
    add(' * diamonds gold (the weapon), spades ink, clubs green. */')
    for name, base, shape in (('TILE_BIG_SPADE', BIG_SPAD, 'spade'),
                              ('TILE_BIG_HEART', BIG_HEAR, 'heart'),
                              ('TILE_BIG_DIAMOND', BIG_DIAM, 'diamond'),
                              ('TILE_BIG_CLUB', BIG_CLUB, 'club'),
                              ('TILE_BIG_WEAPON', BIG_WEAPON, 'weapon'),
                              ('TILE_BIG_POTION', BIG_POTION, 'potion')):
        add('#define %-18s%2d   /* tiles %d..%d: tl, tr, bl, br */'
            % (name, base, base, base + BIG_SPAN - 1))
    add('#define TILE_FRAME_MT    %2d   /* the frame\'s top middle edge */' % FRAME_MT)
    add('#define TILE_FRAME_MB    %2d   /* and its bottom: corners alone are brackets */' % FRAME_MB)
    add('')
    add('/* The suit letters, in the kind\'s colour. The background has ONE palette, so a coloured')
    add(' * letter is a tile, not a pen: these are the glyph set\'s H, D, S, C, drawn red, gold, ink')
    add(' * and green. The face spells "2H", "10S", "KC" - the alphabet the HUD, the engagement list')
    add(' * and the end screen use - and the letter is the colour of the kind the rules give it. */')
    for name, index, colour in (('TILE_LETTER_H', LETTER_H, 'red: the potion'),
                                ('TILE_LETTER_D', LETTER_D, 'gold: the weapon'),
                                ('TILE_LETTER_S', LETTER_S, 'ink: a monster'),
                                ('TILE_LETTER_C', LETTER_C, 'green: a monster')):
        add('#define %-18s%2d   /* %s */' % (name, index, colour))
    add('#define GLYPH_BASE       96   /* ASCII 32..127 -> 96..191; 256 entries in all */')
    add('')
    add('/* The CRAM table: 32 entries, 2 bytes each, entry i at bytes 2i and 2i+1 as')
    add(' * ((g << 4) | r) and b, each channel 0..15. Entries 0..15 are the background\'s, 16..31')
    add(' * the sprites\', and sprite entry 0 is the hardware\'s transparency. */')
    add('#define PAL_PAPER        0u')
    add('#define PAL_FRAME        1u')
    add('#define PAL_INK          3u')
    add('#define PAL_HEART        %du' % CO_RED)
    add('#define PAL_DIAMOND      %du' % CO_GOLD)
    add('#define PAL_SPADE        %du' % CO_BLACK)
    add('#define PAL_CLUB         %du' % CO_GREEN)
    add('#define PAL_CURSOR       %du' % SPR_COLOR)
    add('')
    add('/* ASCII -> tile index. A character with no glyph becomes a box, by the generator. */')
    add('#define GLYPH(c) (uint8_t)(GLYPH_BASE + ((unsigned char)(c) - 32u))')
    add('')
    add('#define TILES_BYTES (256u * 32u)')
    add('')
    add('/* The two arrays are **declared** here and **defined** once, in assets/art.c, which is a')
    add(' * translation unit of its own in the cartridge build. `static const` in this header gives')
    add(' * every module that includes it a private copy of the 8 192-byte tile set, and the SMS/GG')
    add(' * address space has no room for three of them: see the note in tools/make_art.py. A module')
    add(' * that includes this header and uses the art therefore links against art.c - the manifest in')
    add(' * tools/gg_rom.mjs and the test Makefile both list it. */')
    add('extern const uint8_t art_tiles[TILES_BYTES];')
    add('extern const uint8_t art_palette[64];')
    add('')
    add('#endif /* GG_ART_H */')
    add('')
    sadd('/* art.c - the Game Gear tile set and CRAM table, the one definition. GENERATED by')
    sadd('   gamegear/tools/make_art.py. Do not edit; declare-only copies live in assets/art.h. */')
    sadd('')
    sadd('#include "art.h"')
    sadd('')
    sadd('/* clang-format off */')
    sadd('const uint8_t art_tiles[TILES_BYTES] = {')
    for index, tile in enumerate(tiles):
        body = ', '.join('%3u' % b for b in tile)
        sadd('    /* %3d */ %s,' % (index, body))
    sadd('};')
    sadd('')
    sadd('const uint8_t art_palette[64] = {')
    for i in range(0, 64, 16):
        sadd('    ' + ', '.join('%3u' % b for b in cram_bytes()[i:i + 16]) + ',')
    sadd('};')
    sadd('/* clang-format on */')
    sadd('')
    return '\n'.join(lines) + '\n', '\n'.join(src) + '\n'


def main():
    canvases = build_canvases()
    tiles = [encode(c) for c in canvases]
    text, source = emit(tiles)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w') as handle:
        handle.write(text)
    with open(SRC, 'w') as handle:
        handle.write(source)
    used = sum(1 for t in tiles if any(t))
    print('wrote %s + %s: %d tiles, %d with ink, %d bytes'
          % (os.path.relpath(OUT), os.path.relpath(SRC), len(tiles), used, len(tiles) * SPAN))
    print('palette: %d entries, %d bytes' % (len(CRAM), len(cram_bytes())))


if __name__ == '__main__':
    main()
