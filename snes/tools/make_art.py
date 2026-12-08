#!/usr/bin/env python3
"""Scoundrel SNES card art: 16x16 tiles drawn in code, exported as a PNG sheet.

    python3 snes/tools/make_art.py                  # assets/cards.png + assets/art.h
    python3 snes/tools/make_art.py --preview 20     # ASCII previews of the first 20

Tile numbers are fixed and written to snes/assets/art.h so the C side and the
sheet can never drift apart. The tile data is exported straight to the SNES
sprite layout (assets/cards.pic: tile N at grid slot (N/8)*32 + (N%8)*2, its
8x8 sub-tiles at slot +0, +1, +16, +17) by this tool rather than by gfx4snes:
gfx4snes dedups identical 8x8 tiles and reorders the pool, which shifts every
tile number out from under art.h. The byte layout it uses is the SDK's own
(tools/check_art.py proves the encoder reproduces shipped .pic files byte for
byte, for both 8x8 tiles and the 16x16 sprite grid).

assets/cards.png is the same art as a plain raster sheet, for looking at in an
image viewer and for the checks in tools/check_art.py.

    0..31   potions   (hearts,   rank 2..9)   - 4 tiles per face
    32..67  weapons   (diamonds, rank 2..10)  - 4 tiles per face
    68..119 monsters  (rank 2..14)            - 4 tiles per face
    120..122 card frame (corner, top, left: the hardware flips them)
    123     blank slot
    124     cursor

A face is 32x32 px: the 16x16 art is doubled nearest-neighbour into 4 tiles, so
the critters stay readable at the larger size without redrawing them.

The sprite layer addresses 16 KB of tile data, i.e. 128 tiles of 16x16, so the
44 cards of the deck share 30 faces: the clubs are the monster tiles through
sprite palette 1 (violet) and the rank 10 potion is the rank 9 bottle through
sprite palette 2 (radiant gold). tools/check_art.py enforces the budget.

The palette is exported too (assets/cards.pal) in PNG index order, because
index 0 must stay the transparent color and gfx4snes sorts its palette by
color frequency. It holds all three sprite palettes back to back.

Monsters share one template (round body, cream belly, big eyes, auto-outline)
plus a list of parts, so the 13 of them read as one family that gets meaner
with the rank.

The dungeon the game happens in is exported by the same tool, because it is the
same kind of artifact: tiles drawn in code, with their numbers published in a
generated header. It is not sprites, though - the wall is drawn on the same
background layer as the text, so its tiles are 8x8 (tile N at byte N*32), it
shares the font's tile block and the palette the text prints in, and its map is
the map the text is printed into. Bricks are 24x16 px with 1 px mortar joints on
a 3x2 tile grid, so which piece of a brick a tile is is decided by where it sits
in that grid, and a torch (one tile, in a row no screen prints text on) lights
the five tiles around it warm. Its map, torches and palette go to assets/wall.h,
its tile ids, sizes and addresses to assets/art.h.
"""

import argparse
import os
import re

from artcore import (
    BLUE,
    BG_TILE,
    BG_TILE_BYTES,
    CORE,
    DBLUE,
    DRED,
    FLAME,
    FONT_BYTES,
    GLYPH_FREE,
    GREEN,
    HI,
    INK,
    LBLUE,
    MAX_GLYPH_TILES,
    MAX_SPRITE_TILES,
    MORTAR,
    OBJ_TILE_BYTES,
    OUTLINE,
    ORANGE,
    PALETTE_STONE,
    PARCH,
    PINK,
    PIT,
    PURPLE,
    RED,
    SHADOW,
    SPRITE_PALETTES,
    STEEL,
    STONE_LEVELS,
    TILE,
    VRAM_FONT_BYTES,
    WSHADE,
    YELLOW,
    draw,
    encode8,
    ell,
    line,
    new_tile,
    new_tile8,
    on_background,
    outline,
    preview,
    px,
    rect,
    sheet_pixels,
    snes_color,
    write_bg_palette,
    write_bg_pic,
    write_palette,
    write_pic,
    write_png,
)

EYE_XS = {1: (7,), 2: (6, 9), 3: (5, 9), 4: (4, 9)}


def critter(color, rx, ry, extra=(), cy=9, eye_size=3, eye_white=HI, eye_pupil=OUTLINE):
    """The shared monster template: body + belly + highlight + eyes."""
    specs = [
        ("body", (8, cy, rx, ry, color)),
        ("eyes", (EYE_XS[eye_size], cy - 2, eye_size, eye_white, eye_pupil)),
    ]
    specs.extend(extra)
    return draw(specs)


# --------------------------------------------------------------- potions --
def potion(rank):
    """Hearts = potions: the bottle grows and the brew gets richer with the heal."""
    body = PINK if rank <= 4 else (RED if rank <= 7 else YELLOW)
    rx = 3 + (rank - 2) // 3
    ry = 3 + (rank - 2) // 4
    specs = [
        ("body", (8, 10, rx, ry, body)),
        ("sparkle", (((8 - rx + 2, 8), (8 - rx + 3, 9)), HI)),
    ]
    t = draw(specs)
    rect(t, 6, 2, 9, 3, ORANGE)  # cork
    rect(t, 7, 4, 8, 6, STEEL)  # neck
    px(t, 8 - rx + 2, 10 - 2, HI)  # glass glint
    if rank >= 8:
        for x, y in ((3, 3), (12, 4), (13, 11)):
            px(t, x, y, HI)
    outline(t)
    return t


# --------------------------------------------------------------- weapons --
def weapon(rank):
    """Diamonds = weapons: steel gets longer and meaner with absorption."""
    t = new_tile()
    if rank == 2:  # dagger
        line(t, 4, 11, 10, 5, STEEL, 2)
        rect(t, 3, 11, 6, 12, YELLOW)
        rect(t, 2, 13, 4, 15, ORANGE)
    elif rank == 3:  # short sword
        line(t, 3, 12, 11, 4, STEEL, 2)
        rect(t, 2, 12, 6, 13, YELLOW)
        rect(t, 1, 14, 3, 15, ORANGE)
    elif rank == 4:  # sword
        line(t, 3, 13, 12, 4, STEEL, 2)
        rect(t, 2, 13, 7, 14, YELLOW)
        rect(t, 1, 15, 3, 15, ORANGE)
    elif rank == 5:  # spear
        line(t, 8, 2, 8, 14, ORANGE)
        ell(t, 8, 2, 2, 2, STEEL)
        px(t, 8, 1, HI)
    elif rank == 6:  # axe
        rect(t, 11, 3, 12, 14, ORANGE)
        for i in range(5):
            rect(t, 4 + i, 3 + i // 2, 10, 8 + i, STEEL)
        rect(t, 4, 3, 5, 8, HI)
    elif rank == 7:  # mace
        rect(t, 7, 6, 8, 15, ORANGE)
        ell(t, 8, 4, 4, 4, SHADOW)
        for x, y in ((8, 0), (3, 4), (13, 4), (4, 1), (12, 1)):
            px(t, x, y, STEEL)
        px(t, 6, 2, HI)
    elif rank == 8:  # war hammer
        rect(t, 7, 5, 8, 15, ORANGE)
        rect(t, 3, 1, 12, 5, SHADOW)
        rect(t, 3, 1, 12, 2, STEEL)
        rect(t, 4, 3, 6, 5, STEEL)
    elif rank == 9:  # scythe
        rect(t, 11, 4, 12, 15, ORANGE)
        for i in range(6):
            rect(t, 3 + i, 2 + i // 2, 4 + i, 3 + i // 2, STEEL)
        rect(t, 2, 2, 4, 3, HI)
    else:  # 10: magic sword
        line(t, 3, 13, 12, 4, LBLUE, 2)
        line(t, 4, 13, 11, 6, HI, 1)
        rect(t, 2, 13, 7, 14, PURPLE)
        rect(t, 1, 15, 3, 15, YELLOW)
        for x, y in ((13, 3), (14, 6), (2, 3)):
            px(t, x, y, HI)
    outline(t)
    return t


# ------------------------------------------------------------- monsters --
# One critter per rank, 2..14. Spades and clubs share these tiles: the clubs
# are the same drawing through sprite palette 1, so a violet spider is the club
# spider. The pool is 16 KB of 4bpp sprite tiles = 128 tiles of 16x16, and 13
# monster faces x 4 tiles is 52 of them, so the two black suits cannot each
# have their own bestiary. These are the 13 designs that survived the cut,
# picked from the two lists the first art pass drew.
MONSTERS = [
    # rank 2: slime
    critter(GREEN, 5, 4, [("legs", ((5, 10), 14, 1, OUTLINE))], cy=10),
    # rank 3: bee
    critter(
        YELLOW,
        4,
        3,
        [
            ("stripes", (8, 9, 4, 2, OUTLINE)),
            ("wings", (8, 5, 3, LBLUE)),
            ("antennae", (8, 6, 3, OUTLINE)),
        ],
        cy=10,
        eye_size=2,
    ),
    # rank 4: frog
    critter(
        GREEN,
        5,
        3,
        [("legs", ((2, 12), 13, 2, OUTLINE))],
        cy=11,
        eye_size=4,
    ),
    # rank 5: bat
    critter(
        PURPLE,
        4,
        4,
        [("wings", (8, 6, 4, DBLUE)), ("fangs", ((7, 9), 11, HI))],
        eye_size=2,
    ),
    # rank 6: spider
    critter(
        DBLUE,
        4,
        3,
        [
            ("legs", ((1, 3, 12, 14), 11, 3, OUTLINE)),
            ("antennae", (8, 6, 3, OUTLINE)),
        ],
        cy=10,
        eye_size=2,
        eye_white=RED,
    ),
    # rank 7: snake
    critter(
        GREEN,
        4,
        4,
        [("tail", (6, 12, -4, 3, GREEN)), ("fangs", ((12,), 11, HI))],
        eye_size=2,
    ),
    # rank 8: scorpion
    critter(
        RED,
        4,
        3,
        [
            ("tail", (12, 8, 3, -5, RED)),
            ("legs", ((3, 5, 9), 14, 2, OUTLINE)),
        ],
        cy=11,
        eye_size=2,
    ),
    # rank 9: goblin
    critter(
        GREEN,
        4,
        4,
        [("horns", (8, 6, 3, 2, OUTLINE)), ("fangs", ((7, 9), 12, HI))],
    ),
    # rank 10: skeleton
    critter(
        PARCH,
        4,
        4,
        [("stripes", (8, 13, 4, 2, OUTLINE)), ("legs", ((5, 10), 14, 2, OUTLINE))],
        eye_white=OUTLINE,
    ),
    # rank 11: orc
    critter(
        GREEN,
        5,
        5,
        [("horns", (8, 5, 4, 3, OUTLINE)), ("fangs", ((6, 9), 12, HI))],
    ),
    # rank 12: wolf
    critter(
        SHADOW,
        5,
        4,
        [("spikes", (8, 5, 4, SHADOW)), ("fangs", ((7, 9), 12, HI))],
        cy=10,
        eye_white=YELLOW,
    ),
    # rank 13: wyvern
    critter(
        PURPLE,
        4,
        4,
        [
            ("wings", (6, 5, 4, DBLUE)),
            ("tail", (12, 11, 3, 3, PURPLE)),
            ("fangs", ((11,), 11, HI)),
        ],
        eye_white=YELLOW,
    ),
    # rank 14: dragon
    critter(
        RED,
        5,
        5,
        [
            ("wings", (5, 4, 4, DRED)),
            ("horns", (11, 4, 2, 3, OUTLINE)),
            ("tail", (2, 12, -1, 2, RED)),
            ("fangs", ((12,), 11, HI)),
        ],
        eye_white=YELLOW,
    ),
]


# ------------------------------------------------------------- card frame --
# A 4x4-tile (64x64 px) card needs three border tiles, not eight: the hardware
# flips sprites, so the right edge is the left edge with hflip, the bottom edge
# is the top edge with vflip, and the three other corners are the top-left
# corner with hflip, vflip and both. Tile budget is tight (see artcore), so
# every tile saved is a critter kept.
def frame_tile(kind):
    t = new_tile()
    rect(t, 0, 0, 15, 15, PARCH)
    if kind in ("corner", "top"):
        rect(t, 0, 0, 15, 1, OUTLINE)  # border along the top edge
        rect(t, 0, 3, 15, 3, YELLOW)  # inner gilt line
    if kind in ("corner", "left"):
        rect(t, 0, 0, 1, 15, OUTLINE)  # border along the left edge
        rect(t, 3, 0, 3, 15, YELLOW)
    return t


def blank_tile():
    """The middle of an empty slot: parchment with a faint weave."""
    t = new_tile()
    rect(t, 0, 0, 15, 15, PARCH)
    for y in range(0, 16, 4):
        for x in range(0, 16, 4):
            px(t, x, y, STEEL)
    return t


def cursor_tile():
    """Chunky gold arrow that sits under the selected card."""
    t = new_tile()
    for i in range(8):
        rect(t, 7 - i, 8 - i, 8 + i, 8 - i, YELLOW)
    rect(t, 6, 9, 9, 14, YELLOW)
    rect(t, 7, 9, 8, 13, OUTLINE)
    outline(t)
    return t


# ------------------------------------------------------------------ sheet --
# 30 card faces, 4 tiles each, plus 3 frame tiles, a blank and the cursor.
#
# The sprite layer addresses 16 KB of 4bpp tile data, which is 128 tiles of
# 16x16: 30 faces x 4 = 120 tiles leaves room for the rest. Two tricks make the
# 44 cards of the deck fit in 30 faces, and both are invisible in play:
#   - the clubs are the monster tiles redrawn with sprite palette 1 (violet),
#     so one critter drawing is both a spade and a club;
#   - the rank 10 potion is the rank 9 bottle with sprite palette 2 (radiant
#     gold), which is what a best potion should look like anyway.
POTION_FACES = 8
WEAPON_FACES = 9
MONSTER_FACES = 13
ART_TILE_COUNT = (POTION_FACES + WEAPON_FACES + MONSTER_FACES) * 4 + 3 + 1 + 1
# Upload sizes published in art.h. The tile file is the whole 16 KB block the
# sprite layer can address (tiles sit at grid slots, so the pool is padded to
# the block); a palette is 16 colors x 2 B. The header spells them out as
# literals (see HEADER) and the generated files are checked against them below.
ART_TILE_BYTES = OBJ_TILE_BYTES
ART_PALETTE_BYTES = len(SPRITE_PALETTES) * len(SPRITE_PALETTES[0]) * 2


def upscale2(tile):
    """Double a 16x16 tile into 32x32 by repeating every pixel.

    Card faces are drawn at 16x16 and shown at 32x32, which keeps the art
    readable at the larger size without redrawing every critter: nearest
    neighbour doubling is exactly what a chunky SNES sprite looks like.
    """
    return [[tile[y // 2][x // 2] for x in range(32)] for y in range(32)]


def face_group(tile):
    """One 16x16 face -> the 4 tiles of a 32x32 face, in reading order.

    The face sits on parchment, so the critter reads as a card, not as a
    sprite floating on the background.
    """
    big = upscale2(on_background(tile, PARCH))
    return [
        [row[sx * 16 : sx * 16 + 16] for row in big[sy * 16 : sy * 16 + 16]]
        for sy, sx in ((0, 0), (0, 1), (1, 0), (1, 1))
    ]


def build_tiles():
    """The tile pool: every face is 4 consecutive tiles, so a face id is a base.

    Order must stay in step with the header below: 4 tiles per face, faces in
    rank order, then the frame, the blank and the cursor.
    """
    tiles = []
    for rank in range(2, 2 + POTION_FACES):
        tiles.extend(face_group(potion(rank)))
    for rank in range(2, 2 + WEAPON_FACES):
        tiles.extend(face_group(weapon(rank)))
    for face in MONSTERS:
        tiles.extend(face_group(face))
    for kind in ("corner", "top", "left"):
        tiles.append(frame_tile(kind))
    tiles.append(blank_tile())
    tiles.append(cursor_tile())
    return tiles


# ---------------------------------------------------------------- dungeon --
# The dungeon the game happens in. It is drawn on the *same* background layer as
# the text: the font's 256 glyphs and the wall tiles share BG1's one 16 KB tile
# block (a BG's tile numbers wrap inside it, so the wall tiles follow the font
# and their ids start at 256), they share the one 16-color palette that the text
# prints in, and they share the 32x32 map cell by cell - a cell either prints a
# glyph or shows a piece of wall, and the map is what ui.c paints.
#
# Bricks are 24x16 px with 1 px mortar joints, so the wall repeats on a 3x2 tile
# grid: a tile's own position in that grid says which piece of a brick it is, so
# the joints line up across tiles and the wall has no seams in it. A tile in
# column class 2 carries the vertical joint in its last column, a tile in row
# parity 1 the horizontal joint in its last row, and the face of a brick is
# bevelled - brightest along its top and left, shadowed along its right and
# bottom.
#
# Torches are one tile each and sit in rows no screen ever prints text on (18 and
# 24 - the title prints rows 1,2,15,21,22,26, a room rows 1..3,14,15,17,19,21,23,
# 25,26 and a result screen rows 1,15..17,19), and they light the wall around them
# at two levels: the hot stone right beside the flame and cold stone from the edge
# of its reach out. That is the whole of the lighting model, and it is also all
# the wall can afford: see the tile budget above.
BRICK_COLS = 3      # 24 px of brick plus its joint = 3 tiles
BRICK_ROWS = 2      # 16 px of brick plus its joint = 2 tiles
BRICK_W = BRICK_COLS * 8  # px from one joint to the next, horizontally
BRICK_H = BRICK_ROWS * 8  # px from one joint to the next, vertically
MAP_COLS = 32       # the map the text console uses: 32 columns of 8 px
MAP_ROWS = 32       # ... and 32 rows, of which the 224 px screen shows 28
ART_MAP_SIZE = MAP_COLS * MAP_ROWS  # cells, i.e. half of the 2 KB the flush sends
HOT_STONE = 2       # the wall's hottest light level: right beside a flame
TORCHES = ((6, 18), (21, 18), (3, 24), (27, 24))
# Every row any screen prints text on, spelled out from ui.c: the title writes
# rows 1, 2, 15, 21, 22, 26, a room rows 1..3, 14, 15, 17, 19, 21, 23, 25, 26
# and a result screen rows 1, 15..17, 19. Rows 4..13 belong to the card sprites
# (ui.h's CARD_Y/CARD_BAND_ROWS). A torch must sit outside all of them, because
# text over a torch would move the torch, and a torch under text is the wall
# showing through where a letter should be.
PRINTED_ROWS = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 19, 21, 22,
                23, 25, 26}
TORCH_NEAR = 1      # tiles at this many away from a flame get the hot stone
TORCH_LIGHT = 2     # ... and this many away is the edge of its light's reach
TORCH_TILES = 2     # the same torch, burning at two heights
BG_TILE_BASE = 128  # the font's never-printed half: a map cell names its tile
# ... with eight bits and the text console only ever prints ASCII 32..126, i.e.
# tiles 0..94, so the wall's tiles are the font's from this one up
STONE_IDS = BRICK_COLS * BRICK_ROWS * 2 * (HOT_STONE + 1)  # 36: column classes x
# ... row parities x whole and chipped bricks x the light levels worth drawing
ART_BG_TILE_TORCH_TALL = BG_TILE_BASE + STONE_IDS  # the flame, high
ART_BG_TILE_TORCH_LOW = ART_BG_TILE_TORCH_TALL + 1  # ... and the same one lower
BG_TILE_TORCH_IDS = (ART_BG_TILE_TORCH_TALL, ART_BG_TILE_TORCH_LOW)
# The four torches alternate the two heights, so no two read as one stamp.
ART_BG_TILE_COUNT = STONE_IDS + TORCH_TILES
ART_BG_TILE_BYTES = ART_BG_TILE_COUNT * BG_TILE_BYTES
ART_BG_PAL_BYTES = 16 * 2  # the palette the text prints in too: 16 colors x 2 B
TORCH_ART = {
    # `C` is the flame's core, `F` the flame, `#` the iron socket driven into the
    # wall, `a` the scorch the flame left on the stone (a torch lights the wall,
    # so it is drawn in the warm tones - but dark, so the flame reads against
    # it). The short torch is the same one burning lower. `.` is plain wall.
    "tall": [
        "..aCa...",
        ".aCCCCa.",
        "aFFCCFFa",
        "aFFFFFFa",
        ".aFF#a..",
        ".#######",
        "..#####.",
        "...##...",
    ],
    "low": [
        "........",
        "..aCa...",
        ".aCCCCa.",
        "aFFCCFFa",
        "aFFFFFFa",
        ".aFF#a..",
        ".#######",
        "..####..",
    ],
}
TORCH_CHARS = {"C": CORE, "F": FLAME, "#": PIT, "a": WSHADE}
CHIP_PITS = ((1, 4), (4, 2), (3, 5))    # where a chipped brick is pitted
CHIP_FLASH = ((2, 2), (5, 4))           # ... and where the grit in it catches light


def joint_at(x, y):
    """Does the brick grid put its mortar joint at wall pixel (x, y)?"""
    return x % BRICK_W == BRICK_W - 1 or y % BRICK_H == BRICK_H - 1


def torch_at(x, y):
    """Is there a torch at wall *tile* (x, y)? Torches are one tile."""
    return (x, y) in TORCHES


def torch_light(x, y):
    """How strongly wall tile (x, y) is lit: the hot stone (HOT_STONE) right
       beside a flame, one level down at the edge of its reach, cold beyond.
       The hot stone stops at TORCH_NEAR tiles out, which is what stops the
       light being a square of paint pasted on the wall."""
    level = 0
    for tx, ty in TORCHES:
        distance = max(abs(x - tx), abs(y - ty))
        if distance <= TORCH_LIGHT:
            level = max(level, HOT_STONE if distance <= TORCH_NEAR else HOT_STONE - 1)
    return level


def chipped(x, y):
    """Is the brick this wall tile belongs to chipped? Keyed on the tile's own
       grid position, so the same cell of the same wall always cracks the same."""
    return ((x * 0x1F1F + y * 0x7777 + 0x5A5A) & 0xFF) < 0x40


def bg_tile_id(col, row, chip, light):
    """The tile id of a wall tile: column class, row parity, chipped, lit.

    Same formula as the pool build_bg_tiles writes them in, which is the formula
    ART_BG_TILE in art.h spells out for the C side, and the same numbers the map
    carries: eight bits, so the whole pool must fit the font's never-printed
    half (BG_TILE_BASE..255).
    """
    return BG_TILE_BASE + (((light * 2 + chip) * 2 + row) * BRICK_COLS + col)


def stone_tile(col, row, chip, light):
    """One 8x8 tile of the wall: column class `col` (out of 3), row parity
       `row` (out of 2), chipped when `chip`, `light` levels away from a flame.

       The joint is this tile's own to carry - class 2 draws the vertical one in
       its last column, parity 1 the horizontal one in its last row - and the
       bevel follows the brick it belongs to: brightest along its top and left,
       shadowed along its right and bottom, flat stone in between. All four tones
       come from one row of STONE_LEVELS, so a lit cell is the same drawing in
       the colors torchlight actually throws on stone.
    """
    t = new_tile8()
    stone = STONE_LEVELS[light]
    carries_x = col == BRICK_COLS - 1
    carries_y = row == BRICK_ROWS - 1
    joint = BG_TILE - 1
    shadowed = BG_TILE - 2
    for y in range(BG_TILE):
        for x in range(BG_TILE):
            if (carries_x and x == joint) or (carries_y and y == joint):
                c = stone["joint"]
            elif (col == 0 and x == 0) or (row == 0 and y == 0):
                c = stone["bright"]
            elif (carries_x and x == shadowed) or (carries_y and y == shadowed):
                c = stone["shadow"]
            else:
                c = stone["mid"]
            t[y][x] = c
    if chip:
        for x, y in CHIP_PITS:
            t[y][x] = stone["pit"]
        for x, y in CHIP_FLASH:
            t[y][x] = INK  # the grit in the stone, in the color of the ink
    return t


def torch_tile(low):
    """A wall torch: an iron socket with the flame above it, on its own patch of
       hot stone. `low` is the same torch burning lower."""
    t = stone_tile(0, 0, False, HOT_STONE)
    art = TORCH_ART["low" if low else "tall"]
    assert len(art) == BG_TILE, "torch art is %d rows, a tile is %d" % (len(art), BG_TILE)
    for y, row in enumerate(art):
        assert len(row) == BG_TILE, "torch art row %r is not %d px wide" % (row, BG_TILE)
        for x, ch in enumerate(row):
            if ch in TORCH_CHARS:
                t[y][x] = TORCH_CHARS[ch]
    return t


def build_bg_tiles():
    """The wall's tile pool, in the order its ids number them: 36 stone tiles
       (3 column classes, 2 row parities, chipped and not, at the light levels
       worth drawing) and the two torches."""
    tiles = []
    for light in range(HOT_STONE + 1):
        for chip in (False, True):
            for row in range(BRICK_ROWS):
                for col in range(BRICK_COLS):
                    assert bg_tile_id(col, row, chip, light) == BG_TILE_BASE + len(tiles)
                    tiles.append(stone_tile(col, row, chip, light))
    tiles.append(torch_tile(False))  # the flame high in its tile: id TALL, ids[0]
    tiles.append(torch_tile(True))   # ... and the same torch burning lower: LOW
    return tiles


def build_wall_map():
    """The 32x32 map, as tile ids: every cell of it is a piece of the wall (or a
       torch), because the wall is what the text is printed on.

       A cell's tile says where it sits in the brick grid, whether a torch lights
       it and whether its brick is chipped; a torch cell is the torch itself.
    """
    grid = []
    for y in range(MAP_ROWS):
        for x in range(MAP_COLS):
            if torch_at(x, y):
                grid.append(bg_torch_tile_id(x, y))
            else:
                grid.append(
                    bg_tile_id(
                        x % BRICK_COLS,
                        y % BRICK_ROWS,
                        chipped(x, y),
                        torch_light(x, y),
                    )
                )
    return grid


def bg_torch_tile_id(x, y):
    """Which torch is at wall tile (x, y)? The two are the same torch burning at
       different heights, which keeps a row of them from being copies, so they
       alternate."""
    return BG_TILE_TORCH_IDS[TORCHES.index((x, y)) % 2]


def bg_sheet_pixels(tiles):
    """The wall tiles as a plain raster sheet, for looking at in an image viewer."""
    cols = 16
    height = ((len(tiles) + cols - 1) // cols) * BG_TILE
    px_map = [[0] * (cols * BG_TILE) for _ in range(height)]
    for idx, tile in enumerate(tiles):
        sy, sx = divmod(idx, cols)
        for y in range(BG_TILE):
            for x in range(BG_TILE):
                px_map[sy * BG_TILE + y][sx * BG_TILE + x] = tile[y][x]
    return px_map


def wall_pixels(bg_tiles, wall):
    """The map as it will render: the wall tiles the map names, tile by tile."""
    px_map = [[0] * (MAP_COLS * BG_TILE) for _ in range(MAP_ROWS * BG_TILE)]
    for y in range(MAP_ROWS):
        for x in range(MAP_COLS):
            tile = bg_tiles[wall[y * MAP_COLS + x] - BG_TILE_BASE]
            for dy in range(BG_TILE):
                for dx in range(BG_TILE):
                    px_map[y * BG_TILE + dy][x * BG_TILE + dx] = tile[dy][dx]
    return px_map


def wall_header(wall):
    """assets/wall.h: the map, the torches and the palette, as C arrays.

    The map is published as tile ids, one per cell in map order. Which attribute
    a wall cell carries is ui.c's business (ART_WALL_ATTR in art.h), so it is
    said there and not baked into this table."""
    rows = []
    for r in range(MAP_ROWS):
        cells = wall[r * MAP_COLS : r * MAP_COLS + MAP_COLS]
        for i in range(0, MAP_COLS, 16):
            rows.append("    " + ", ".join("0x%02x" % c for c in cells[i : i + 16]))
    return (
        WALL_HEADER.replace("@MAP@", ",\n".join(rows))
        .replace("@TORCHES@", ", ".join("{%d, %d}" % t for t in TORCHES))
        .replace(
            "@PALETTE@",
            ", ".join("0x%04x" % snes_color(c) for c in PALETTE_STONE),
        )
    )


HEADER = """/* Generated by snes/tools/make_art.py - do not edit. */
#ifndef SCOUNDREL_ART_H
#define SCOUNDREL_ART_H
/* A card face is 32x32 px = 4 tiles, stored as 4 consecutive tiles in reading
   order (top-left, top-right, bottom-left, bottom-right). A face id is
   therefore a base: tile base + k for k in 0..3. */
#define ART_FACE_STRIDE 4

#define ART_POTION_FACES 8
#define ART_WEAPON_FACES 9
#define ART_MONSTER_FACES 13

#define ART_TILE_POTION 0 /* 8 faces x 4 tiles: hearts, rank 2..9 */
#define ART_TILE_WEAPON 32 /* 9 faces x 4 tiles: diamonds, rank 2..10 */
#define ART_TILE_MONSTER 68 /* 13 faces x 4 tiles: rank 2..14 */
#define ART_TILE_FRAME_CORNER 120 /* flipped for the other 3 corners */
#define ART_TILE_FRAME_TOP 121 /* vflipped for the bottom edge */
#define ART_TILE_FRAME_LEFT 122 /* hflipped for the right edge */
#define ART_TILE_BLANK 123
#define ART_TILE_CURSOR 124
#define ART_TILE_COUNT 125

/* Sprite palettes, uploaded in this order at CGRAM entry 128. A 4bpp tile has
   no colors of its own: the OAM palette offset selects one of these, so the
   same drawing serves two suits. */
#define ART_PAL_MAIN 0 /* hearts, diamonds, spades, frame, cursor */
#define ART_PAL_CLUB 1 /* clubs: the monster tiles in violet */
#define ART_PAL_RADIANT 2 /* the rank 10 potion: the rank 9 bottle in gold */
#define ART_PAL_COUNT 3
#define ART_PALETTE_COLORS 16
#define ART_PAL_CGRAM 0x80    /* the CGRAM entry the first palette lands at; the
                                 rest of the sprite palettes follow it in order */

/* Upload sizes in bytes, for oamInitGfxSet. Pass these and NOT the SDK's
   `&end - &start` idiom: 816-tcc computes a far-pointer difference through a
   byte-sized temporary (`lda.w #cards_tilend; sec; sbc.w #cards_til;
   sta.b tcc__r0`), so 16384 truncates to 0 and the caller then pushes the
   neighbouring byte as the high half - the tile DMA copies 24 KB of ROM
   garbage over the sprite tiles and the font. The SDK's own demos are safe
   only because their art is under 256 bytes. */
#define ART_TILE_BYTES 16384 /* the whole 16 KB sprite tile block, cards.pic */
#define ART_PALETTE_BYTES 96 /* ART_PAL_COUNT x 16 colors x 2 B */

/* The card backgrounds are a single palette color: the frame tiles and the blank
   slot are filled with pale gold parchment, at palette index ART_PARCH_COLOR.
   Fading that entry fades the parchment on every card at once, which is what
   ui.c does to keep a CRT tube from burning it in - and a fade needs the color
   it fades from, which is what the palettes hold at that index, packed the way
   the PPU wants it. */
#define ART_PARCH_COLOR 10
#define ART_PARCH_MAIN 0x57df   /* PALETTE[ART_PARCH_COLOR] */
#define ART_PARCH_CLUB 0x639e   /* PALETTE_CLUB[ART_PARCH_COLOR] */
#define ART_PARCH_RADIANT 0x67ff /* PALETTE_RADIANT[ART_PARCH_COLOR] */

/* The dungeon wall, drawn on the same background layer as the text. A map cell
   names its tile with EIGHT bits, and the font owns all 256 of a BG block's
   tile numbers, so the wall does not follow the font in the block - it takes
   over the font's never-printed half: the text prints ASCII 32..126 (its glyph
   32 is tile 0), so tiles 128..255, i.e. the font's ASCII 160..255, are the
   wall's. They share the map the text is printed into, and they share the
   palette the text is printed in - palette 0, where index 0 is the color a text
   space is drawn in, i.e. the mortar between the bricks, and index 1 is the
   ink, i.e. the brightest chip in the stone.
   See assets/wall.h for the map itself, the torches and the 16 colors. */
#define ART_BG_TILE_BASE 128    /* tile 128: the first glyph the console cannot
                                   print, i.e. the first tile the wall may own */
#define ART_BG_TILE_STONE 128   /* the 36 stone tiles start here: 3 column
                                   classes x 2 row parities x (whole, chipped) x
                                   (cold, the edge of a torch's light, right
                                   beside the flame) */
#define ART_BG_TILE(col, row, chip, light) \
    (ART_BG_TILE_BASE + (((light) * 2 + (chip)) * 2 + (row)) * 3 + (col))
#define ART_BG_TILE_TORCH_TALL (ART_BG_TILE_BASE + 36) /* a wall torch, and the */
#define ART_BG_TILE_TORCH_LOW (ART_BG_TILE_BASE + 37)  /* same one burning lower */
#define ART_BG_TILE_COUNT 38      /* the wall's tile pool: 36 stone + 2 torches */
#define ART_BG_TILE_BYTES 1216  /* ART_BG_TILE_COUNT x 32 B. Pass this literal,
                                   not `&end - &start`: see the note above at
                                   ART_TILE_BYTES. */
#define ART_BG_TILE_VRAM 0x4800 /* where the wall tiles are uploaded: the font's
                                   base (VRAM_FONT 0x4000 in main.c) plus 128
                                   tiles. VRAM addresses are *word* addresses,
                                   so this is really byte $09000 - the font
                                   block's 4 KB mark. ui_init uploads this AFTER
                                   the console uploaded the font, overwriting the
                                   font's own unprintable glyphs, which is the
                                   point: see the ART_BG_TILE_BASE note above. */
#define ART_BG_PAL_MORTAR 0     /* the palette indices the tests pin colors at:
                                   index 0 is what a text space is drawn in, and
                                   index 1 is the ink */
#define ART_BG_PAL_INK 1
#define ART_BG_PAL_FLAME 14
#define ART_BG_PAL_CORE 15
#define ART_BG_PAL_BYTES 32     /* 16 colors x 2 B: assets/dungeon.pal */
#define ART_BG_PAL_CGRAM 0x00   /* BG palette 0 - the palette the text uses too */
#define ART_BG_LIGHT 2          /* how far a torch's light reaches, in tiles */
#define ART_BG_LIGHT_NEAR 1     /* ... and how far out its hot stone stops */
#define ART_MAP_COLS 32         /* the map the text console paints */
#define ART_MAP_ROWS 32         /* 32 rows of 8 px, 28 of them on screen */
#define ART_MAP_SIZE 1024       /* ART_MAP_COLS x ART_MAP_ROWS cells */
#define ART_MAP_BYTES 2048      /* ART_MAP_SIZE x 2 B: what the VBlank flush sends */
#define ART_WALL_ATTR 0         /* a wall cell: palette 0, no flips, no priority */

#endif
"""

WALL_HEADER = """/* Generated by snes/tools/make_art.py - do not edit. */
#ifndef SCOUNDREL_WALL_H
#define SCOUNDREL_WALL_H

/* The dungeon wall, as the 32x32 map it is painted into: one tile id per cell
   in map order (row-major, 16 per line). A cell is either a piece of the wall
   - see ART_BG_TILE in art.h - or one of the torches, and the text prints over
   it by replacing cells with glyphs (ui.c). */
static const unsigned short art_wall_map[ART_MAP_SIZE] = {
@MAP@
};

/* The torches: tile column and row of each. They sit in rows no screen prints
   text on, and light the wall around them at two levels (ART_BG_LIGHT and
   ART_BG_LIGHT_NEAR in art.h). */
static const unsigned char art_wall_torches[4][2] = {@TORCHES@};

/* The palette the wall and the text share: BG palette 0, packed as the PPU
   wants it (five bits per channel, BGR). Index 0 is the mortar the text prints
   its spaces in and index 1 the ink. */
static const unsigned short art_wall_palette[16] = {@PALETTE@};

#endif
"""


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out_dir = os.path.join(os.path.dirname(here), "assets")
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", type=int, default=0, help="print N ASCII previews")
    args = ap.parse_args()

    tiles = build_tiles()
    assert len(tiles) == ART_TILE_COUNT, "tile pool is %d, art.h promises %d" % (
        len(tiles),
        ART_TILE_COUNT,
    )
    assert len(tiles) <= MAX_SPRITE_TILES, (
        "tile pool is %d tiles, the sprite layer addresses %d"
        % (len(tiles), MAX_SPRITE_TILES)
    )
    os.makedirs(out_dir, exist_ok=True)
    png = os.path.join(out_dir, "cards.png")
    pal = os.path.join(out_dir, "cards.pal")
    pic = os.path.join(out_dir, "cards.pic")
    pixels = sheet_pixels(tiles)
    write_png(pixels, png)
    write_palette(pal)
    size = write_pic(tiles, pic)
    assert size <= OBJ_TILE_BYTES, "%s is %d B, the sprite tile region is %d B" % (
        pic,
        size,
        OBJ_TILE_BYTES,
    )
    # art.h publishes the upload sizes as literals (see the note in HEADER), so
    # they must equal what was actually written.
    assert size == ART_TILE_BYTES, "%s is %d B, art.h promises %d B" % (
        pic,
        size,
        ART_TILE_BYTES,
    )
    pal_size = os.path.getsize(pal)
    assert pal_size == ART_PALETTE_BYTES, "%s is %d B, art.h promises %d B" % (
        pal,
        pal_size,
        ART_PALETTE_BYTES,
    )
    # The header's literals must not drift from the art that was built.
    for name, value in (
        ("ART_TILE_BYTES", ART_TILE_BYTES),
        ("ART_PALETTE_BYTES", ART_PALETTE_BYTES),
    ):
        assert "#define %s %d " % (name, value) in HEADER, (
            "HEADER declares %s with the wrong value (art is %d B)" % (name, value)
        )

    def declared(name):
        """The number art.h publishes under `name` (decimal or 0x hex)."""
        m = re.search(r"#define %s (0x[0-9a-fA-F]+|\d+)" % name, HEADER)
        assert m, "HEADER does not declare %s" % name
        return int(m.group(1), 16 if m.group(1).startswith("0x") else 10)

    # ui.c fades the card parchment in and out as the CRT burn-in mitigation, and
    # fades it *from* the color the palettes hold at that index. So the palette,
    # the palette index and the header's copy of that color are one fact: rename a
    # color in artcore.py and these assertions are what tells you to update art.h.
    assert declared("ART_PARCH_COLOR") == PARCH, (
        "art.h fades palette index %d, the frames are filled with index %d"
        % (declared("ART_PARCH_COLOR"), PARCH)
    )
    for name, palette in (
        ("ART_PARCH_MAIN", SPRITE_PALETTES[0]),
        ("ART_PARCH_CLUB", SPRITE_PALETTES[1]),
        ("ART_PARCH_RADIANT", SPRITE_PALETTES[2]),
    ):
        pale = palette[PARCH]
        assert pale[0] >= 0xF0 and pale[0] >= pale[1] >= pale[2] and pale[2] >= 0x90, (
            "%s index %d is %s, not the pale gold the card frames are filled with"
            % (name, PARCH, pale)
        )
        assert declared(name) == snes_color(pale), (
            "art.h declares %s as 0x%04x, the palette holds 0x%04x"
            % (name, declared(name), snes_color(pale))
        )

    # ------------------------------------------------------------ the wall --
    # 8x8 background tiles in reading order (tile N at byte N*32), the map they
    # are named by, and the palette the text is printed in too.
    bg_tiles = build_bg_tiles()
    assert len(bg_tiles) == ART_BG_TILE_COUNT, (
        "wall tile pool is %d tiles, art.h promises %d"
        % (len(bg_tiles), ART_BG_TILE_COUNT)
    )
    # A map cell names its tile with eight bits and the font owns all 256
    # slots, so the wall's tiles are the font's from ART_BG_TILE_BASE up - and
    # the pool must fit what is left of that half of the font's block.
    assert BG_TILE_BASE + ART_BG_TILE_COUNT <= MAX_GLYPH_TILES, (
        "the wall's tiles run %d..%d, the font's block has %d tile numbers and "
        "the console prints tiles 0..%d of them"
        % (
            BG_TILE_BASE,
            BG_TILE_BASE + ART_BG_TILE_COUNT - 1,
            MAX_GLYPH_TILES,
            GLYPH_FREE - 1,
        )
    )
    assert declared("ART_BG_TILE_BYTES") == len(bg_tiles) * BG_TILE_BYTES, (
        "art.h uploads %d B of wall tiles, the pool is %d B"
        % (declared("ART_BG_TILE_BYTES"), len(bg_tiles) * BG_TILE_BYTES)
    )
    # The upload lands inside the font blob (behind it in time, overwriting the
    # font's own unprintable glyphs), not past it. The font is VRAM_FONT's 8 KB
    # and the wall starts at tile BG_TILE_BASE inside that block.
    assert BG_TILE_BASE * BG_TILE_BYTES + ART_BG_TILE_BYTES <= FONT_BYTES, (
        "%d wall tiles from the block's start are %d B, the font blob is %d B"
        % (ART_BG_TILE_COUNT, BG_TILE_BASE * BG_TILE_BYTES + ART_BG_TILE_BYTES,
           FONT_BYTES)
    )
    # VRAM addresses are word addresses; the chip lands them doubled.
    assert declared("ART_BG_TILE_VRAM") * 2 == VRAM_FONT_BYTES + BG_TILE_BASE * BG_TILE_BYTES, (
        "art.h uploads the wall to %d, but tile %d of the font's block is byte %d"
        % (declared("ART_BG_TILE_VRAM"), BG_TILE_BASE,
           VRAM_FONT_BYTES + BG_TILE_BASE * BG_TILE_BYTES)
    )
    wall = build_wall_map()
    assert len(wall) == ART_MAP_SIZE, "the map is %d cells, art.h promises %d" % (
        len(wall),
        ART_MAP_SIZE,
    )
    assert min(wall) >= BG_TILE_BASE and max(wall) < BG_TILE_BASE + ART_BG_TILE_COUNT, (
        "the map names tiles %s..%s, outside the wall's %d tiles"
        % (min(wall), max(wall), ART_BG_TILE_COUNT)
    )
    # The torches: only torches are torch tiles, they sit in rows no screen
    # prints text on, and they light exactly the tiles their light says they
    # light - a torch whose halo drifted would show up here.
    for idx, (tx, ty) in enumerate(TORCHES):
        assert wall[ty * MAP_COLS + tx] == BG_TILE_TORCH_IDS[idx % 2], (
            "torch %d is at tile (%d,%d) but its cell names tile %d"
            % (idx, tx, ty, wall[ty * MAP_COLS + tx])
        )
        assert ty not in PRINTED_ROWS, (
            "torch %d sits in row %d, which some screen prints text on"
            % (idx, ty)
        )
    torch_cells = {TORCHES[i] for i in range(len(TORCHES))}
    for y in range(MAP_ROWS):
        for x in range(MAP_COLS):
            tile = wall[y * MAP_COLS + x]
            if (x, y) in torch_cells:
                assert tile in BG_TILE_TORCH_IDS, (
                    "torch cell (%d,%d) names a stone tile" % (x, y)
                )
                continue
            want = bg_tile_id(
                x % BRICK_COLS, y % BRICK_ROWS, chipped(x, y), torch_light(x, y)
            )
            assert tile == want, (
                "wall tile (%d,%d) is %d, the brick grid and torchlight say %d"
                % (x, y, tile, want)
            )
    # Every torch tile is named by the map (a torch art no map cell uses is
    # dead art). The pool is the brick grid's combinations, not the map's: a
    # 32x32 map with four torches simply does not show every chip-in-the-hot-
    # corner combination, and those tiles cost 32 B each to sit unused.
    used = set(wall)
    assert set(BG_TILE_TORCH_IDS) <= used, (
        "the map never names the torch tiles %s" % sorted(set(BG_TILE_TORCH_IDS) - used)
    )
    # The wall shares its palette with the text, so the two colors the text
    # depends on are the ones the text needs: index 0 is what a space is drawn
    # in, so it has to be dark enough to read as the mortar between the bricks,
    # and index 1 is the ink, so it has to be the white the text prints in
    # (ui.c prints with palnum 0, i.e. exactly this palette).
    mortar = snes_color(PALETTE_STONE[MORTAR])
    assert max(mortar & 0x1F, (mortar >> 5) & 0x1F, mortar >> 10) < 0x10, (
        "the mortar, palette index %d, is 0x%04x: a text space drawn in a color at "
        "half brightness or more reads as a highlight on the stone, not as the joint "
        "between two bricks"
        % (MORTAR, mortar)
    )
    assert snes_color(PALETTE_STONE[INK]) == 0x7FFF, (
        "the ink, palette index %d, is %s, not the white the text prints in"
        % (INK, PALETTE_STONE[INK])
    )
    bgpng = os.path.join(out_dir, "dungeon.png")
    wallpng = os.path.join(out_dir, "dungeon_wall.png")
    bgpic = os.path.join(out_dir, "dungeon.pic")
    bgpal = os.path.join(out_dir, "dungeon.pal")
    wallh = os.path.join(out_dir, "wall.h")
    bg_size = write_bg_pic(bg_tiles, bgpic)
    assert bg_size == ART_BG_TILE_BYTES, "%s is %d B, art.h promises %d B" % (
        bgpic,
        bg_size,
        ART_BG_TILE_BYTES,
    )
    # The wall's .pic must hold exactly the tiles that were drawn: check_art.py
    # re-decodes the file against the generated tiles (and against the sheet it
    # publishes), which is what proves the map's tile numbers name real art.
    bg_bytes = open(bgpic, "rb").read()
    assert bg_bytes == b"".join(encode8(tile) for tile in bg_tiles), (
        "%s is not the generated wall tiles in reading order" % bgpic
    )
    bg_pal_size = write_bg_palette(bgpal)
    assert bg_pal_size == ART_BG_PAL_BYTES, "%s is %d B, art.h promises %d B" % (
        bgpal,
        bg_pal_size,
        ART_BG_PAL_BYTES,
    )
    write_png(bg_sheet_pixels(bg_tiles), bgpng, PALETTE_STONE)
    write_png(wall_pixels(bg_tiles, wall), wallpng, PALETTE_STONE)
    for name, value in (
        ("ART_BG_TILE_BYTES", bg_size),
        ("ART_BG_PAL_BYTES", bg_pal_size),
    ):
        assert declared(name) == value, "art.h declares %s as %d, the file is %d B" % (
            name,
            declared(name),
            value,
        )
    with open(wallh, "w") as fh:
        fh.write(wall_header(wall))
    with open(os.path.join(out_dir, "art.h"), "w") as fh:
        fh.write(HEADER)
    print(
        "wrote %s (%d 16x16 tiles -> %dx%d px), %s (%d B of %d B sprite tile region, tile N at grid slot (N/8)*32+(N%%8)*2), %s (%d palettes x %d colors),"
        " %s (%d wall tiles, tile N at byte N*32), %s (%d colors), %s (%dx%d map) and art.h + wall.h (%d card tile ids, %d wall tile ids)"
        % (
            png,
            len(tiles),
            len(pixels[0]),
            len(pixels),
            pic,
            size,
            OBJ_TILE_BYTES,
            pal,
            len(SPRITE_PALETTES),
            len(SPRITE_PALETTES[0]),
            bgpic,
            len(bg_tiles),
            bgpal,
            len(PALETTE_STONE),
            wallpng,
            MAP_COLS,
            MAP_ROWS,
            ART_TILE_COUNT,
            ART_BG_TILE_COUNT,
        )
    )
    if args.preview:
        preview(tiles, args.preview)


if __name__ == "__main__":
    main()
