#!/usr/bin/env python3
"""Drawing core for the Scoundrel SNES art (pure stdlib, no PIL).

Tiles are 16x16 indices into a 16-color palette; index 0 is the SNES
transparent background color. `make_art.py` supplies the artwork specs.
"""

import struct
import zlib

TILE = 16
COLS = 16
ROWS = 4

PALETTE = [
    (0x00, 0x00, 0x00),  # 0  transparent
    (0x1B, 0x1B, 0x2F),  # 1  outline
    (0xF8, 0xF8, 0xFF),  # 2  white / highlight
    (0xB8, 0xB8, 0xCC),  # 3  light gray / steel
    (0x6C, 0x6C, 0x88),  # 4  gray / shadow
    (0xFF, 0x5A, 0x5A),  # 5  red
    (0xA8, 0x20, 0x28),  # 6  dark red
    (0xFF, 0xB3, 0xC8),  # 7  pink
    (0xFF, 0x9A, 0x3C),  # 8  orange
    (0xFF, 0xD8, 0x48),  # 9  yellow
    (0xFF, 0xF0, 0xA8),  # 10 pale gold / parchment
    (0x4A, 0x78, 0xFF),  # 11 blue
    (0x28, 0x30, 0x78),  # 12 dark blue
    (0x9C, 0xC8, 0xFF),  # 13 light blue
    (0x54, 0xC8, 0x54),  # 14 green
    (0x9C, 0x4A, 0xD0),  # 15 purple
]

OUTLINE, HI, STEEL, SHADOW = 1, 2, 3, 4
RED, DRED, PINK, ORANGE, YELLOW, PARCH = 5, 6, 7, 8, 9, 10
BLUE, DBLUE, LBLUE, GREEN, PURPLE = 11, 12, 13, 14, 15

PREVIEW_CHARS = " #.:=-RYOpOYgBblGP"

# Sprite palettes. A 4bpp sprite tile carries no colors: it is 4 bits per pixel
# and the OAM palette offset picks one of the eight sprite palettes in the upper
# half of CGRAM. That is how one tile drawing becomes two card suits - the clubs
# are the spade critters recolored, which is what keeps 30 critter faces inside
# the 16 KB the sprite layer can address (see the budget check in check_art.py).
PALETTE_CLUB = [
    (0x00, 0x00, 0x00),  # 0  transparent (must stay transparent)
    (0x1B, 0x1B, 0x2F),  # 1  outline
    (0xF8, 0xF8, 0xFF),  # 2  white / highlight
    (0xC8, 0xB0, 0xD8),  # 3  lilac steel
    (0x70, 0x58, 0x88),  # 4  violet shadow
    (0xFF, 0x5A, 0xC8),  # 5  magenta
    (0xA8, 0x20, 0x78),  # 6  dark magenta
    (0xDC, 0xAA, 0xFF),  # 7  lilac
    (0xFF, 0x9A, 0x60),  # 8  amber
    (0xE8, 0xC8, 0x48),  # 9  gold
    (0xF0, 0xE0, 0xC0),  # 10 pale parchment
    (0xA8, 0x50, 0xE8),  # 11 purple
    (0x50, 0x20, 0x78),  # 12 dark purple
    (0xC8, 0x9C, 0xFF),  # 13 light lilac
    (0xA8, 0x54, 0xC8),  # 14 violet (the club green)
    (0xD0, 0x4A, 0xB0),  # 15 magenta purple
]

PALETTE_RADIANT = [
    (0x00, 0x00, 0x00),  # 0  transparent
    (0x1B, 0x1B, 0x2F),  # 1  outline
    (0xFF, 0xFF, 0xE0),  # 2  warm white
    (0xD8, 0xC0, 0x90),  # 3  brass
    (0x88, 0x6C, 0x40),  # 4  bronze
    (0xFF, 0xC8, 0x3C),  # 5  gold
    (0xC0, 0x78, 0x14),  # 6  amber
    (0xFF, 0xE8, 0xB0),  # 7  cream
    (0xFF, 0xB0, 0x30),  # 8  deep amber
    (0xFF, 0xF0, 0x60),  # 9  bright yellow
    (0xFF, 0xF8, 0xC8),  # 10 pale gold parchment
    (0x78, 0xC8, 0xFF),  # 11 sky
    (0x30, 0x50, 0x90),  # 12 deep blue
    (0xC0, 0xE8, 0xFF),  # 13 pale sky
    (0xC8, 0xE0, 0x54),  # 14 chartreuse
    (0xC8, 0x78, 0xE8),  # 15 bright purple
]

SPRITE_PALETTES = (PALETTE, PALETTE_CLUB, PALETTE_RADIANT)

# ------------------------------------------------------------- dungeon wall --
# The dungeon wall the game sits in front of is drawn on the *same* background
# layer as the text. One 16 KB tile block holds the 256-glyph font and then the
# wall tiles, one 16-color palette serves both, and the 32x32 map is shared
# byte for byte: a cell either prints a glyph or shows a piece of wall. So the
# wall cannot borrow a palette of its own - index 0 is the color the text prints
# its spaces in, which is why it is the mortar between the bricks, and index 1
# is the ink, which is why it is also the brightest chip in the stone.
#
# A background tile is 8x8 and the tiles lie in reading order: tile N at byte
# N*32. Not the sprite grid (see the note below at "sprite tile data lives in a
# grid 16 tiles wide"), and the palette is CGRAM's own bottom half, not the
# sprite palettes at 128.
BG_TILE = 8
BG_TILE_BYTES = BG_TILE * BG_TILE * 4 // 8  # 4bpp: 32 B of plane data
BG_TILE_BLOCK = 16384  # a BG addresses one 16 KB block, like the sprites do
# ... but the ceiling that matters for the wall is not how many tiles fit in the
# block: it is how many tiles a *map* can name - see MAX_GLYPH_TILES.
FONT_BYTES = 256 * BG_TILE_BYTES  # the SDK's font: 256 glyphs, the block's first 8 KB
VRAM_FONT_BYTES = 0x8000  # where the font blob really lands: main.c's VRAM_FONT
# ... ($4000) is a VRAM *word* address, and the chip doubles it - see main.c's
# note on what the emulator measures. Wall uploads are derived from this.
MAX_GLYPH_TILES = 256  # a map cell names its tile with EIGHT bits
# A map cell names its tile with EIGHT bits - tile numbers run 0..255 - and the
# font owns all 256 of those slots. So the wall cannot follow the font in the
# block: it takes over the font's never-printed half. The text prints ASCII
# 32..126 (the font's glyph 32 is tile 0, so glyph n is tile n-32), and
# everything from ASCII 128 up - the diacritics, box drawing, the whole high-bit
# half of the font - is the region the wall lives in.
GLYPH_FREE = 128  # the first font tile the text console can never print

PALETTE_STONE = [
    (0x10, 0x10, 0x18),  # 0   mortar, and the color text spaces are drawn in
    (0xF8, 0xF8, 0xF8),  # 1   ink (white), and the brightest chip in the stone
    (0x28, 0x28, 0x30),  # 2   pit, torch socket
    (0x48, 0x48, 0x50),  # 3   shadowed edge of a brick
    (0x60, 0x60, 0x68),  # 4   stone
    (0x78, 0x78, 0x80),  # 5   stone, lit side
    (0x90, 0x90, 0x98),  # 6   chipped stone
    (0xA8, 0xA8, 0xB0),  # 7   light stone
    (0xC0, 0xC0, 0xC8),  # 8   brightest stone
    (0x48, 0x38, 0x20),  # 9   warm mortar (a joint under a torch)
    (0x88, 0x70, 0x58),  # 10  warm shadow (a joint, or the scorch a torch leaves)
    (0xB0, 0x98, 0x78),  # 11  warm stone
    (0xC8, 0xB0, 0x90),  # 12  warm light stone
    (0xE0, 0xC8, 0xA8),  # 13  warmest stone
    (0xE8, 0x48, 0x10),  # 14  flame
    (0xF8, 0xE8, 0x60),  # 15  flame core
]

MORTAR, INK = 0, 1
PIT, SHADE, MID, HIGH, CHIP, LIGHT, BRIGHT = 2, 3, 4, 5, 6, 7, 8
WMORTAR, WSHADE, WMID, WHIGH, WBRIGHT = 9, 10, 11, 12, 13
FLAME, CORE = 14, 15

# The stone of the wall at the three levels a torch's light is modelled at: cold,
# the outer edge of its reach, and right next to the flame. The falloff is what a
# torch actually throws on a wall: at the edge of its reach only the mortar is
# warm enough to see (a joint is a line of colour a tile of stone cannot hide),
# and only the stone right beside the flame burns warm all over. A cell draws its
# joint, its bevel, its face and its pits from one row of this table.
STONE_LEVELS = (
    {"joint": MORTAR, "bright": BRIGHT, "shadow": SHADE, "mid": MID, "pit": PIT},
    {"joint": WMORTAR, "bright": BRIGHT, "shadow": SHADE, "mid": MID, "pit": PIT},
    {"joint": WMORTAR, "bright": WBRIGHT, "shadow": WSHADE, "mid": WMID, "pit": WSHADE},
)
JOINTS = tuple(level["joint"] for level in STONE_LEVELS)
STONES = sorted({c for level in STONE_LEVELS for c in level.values()} - set(JOINTS))


def new_tile8():
    return [[0] * BG_TILE for _ in range(BG_TILE)]


# ------------------------------------------------------------- primitives --
def new_tile():
    return [[0] * TILE for _ in range(TILE)]


def px(t, x, y, c):
    if 0 <= x < TILE and 0 <= y < TILE:
        t[y][x] = c


def rect(t, x0, y0, x1, y1, c):
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            px(t, x, y, c)


def ell(t, cx, cy, rx, ry, c):
    for y in range(cy - ry, cy + ry + 1):
        for x in range(cx - rx, cx + rx + 1):
            dx = (x - cx) / float(rx)
            dy = (y - cy) / float(ry)
            if dx * dx + dy * dy <= 1.0:
                px(t, x, y, c)


def line(t, x0, y0, x1, y1, c, thick=1):
    steps = max(abs(x1 - x0), abs(y1 - y0))
    if steps == 0:
        px(t, x0, y0, c)
        return
    for i in range(steps + 1):
        x = x0 + (x1 - x0) * i // steps
        y = y0 + (y1 - y0) * i // steps
        for d in range(thick):
            px(t, x + d, y, c)
            px(t, x, y + d, c)


def outline(t, c=OUTLINE):
    """Ring the artwork with 1px of outline so shapes read as one object."""
    ring = []
    for y in range(TILE):
        for x in range(TILE):
            if t[y][x] != 0:
                continue
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < TILE and 0 <= ny < TILE and t[ny][nx] != 0:
                    ring.append((x, y))
                    break
    for x, y in ring:
        t[y][x] = c


def sparkles(t, pts, c=HI):
    for x, y in pts:
        px(t, x, y, c)


def on_background(t, c):
    """Fill the transparent pixels of a finished tile with a solid color.

    The critters are drawn on a transparent ground so outline() can ring them;
    a card face wants parchment behind them, so the ground is filled in after
    the outline is drawn.
    """
    return [[c if v == 0 else v for v in row] for row in t]


# ------------------------------------------------------------------ parts --
def part_body(t, spec):
    _, cx, cy, rx, ry, color = spec
    ell(t, cx, cy, rx, ry, color)
    ell(t, cx, cy + ry - 2, max(1, rx - 2), 2, PARCH)  # cream belly
    ell(t, cx - rx + 2, cy - 2, 1, 1, HI)  # glossy highlight


def part_eyes(t, spec):
    _, xs, y, size, white, pupil = spec
    for x in xs:
        rect(t, x, y, x + size - 1, y + size - 1, white)
        px(t, x + size - 1, y + size - 1, pupil)


def part_fangs(t, spec):
    _, xs, y, c = spec
    for x in xs:
        px(t, x, y, c)
        px(t, x, y + 1, c)


def part_legs(t, spec):
    _, xs, y, length, c = spec
    for x in xs:
        for i in range(length):
            px(t, x, y + i, c)


def part_horns(t, spec):
    _, cx, y, span, length, c = spec
    for side in (-1, 1):
        x = cx + side * span
        for i in range(length):
            px(t, x + side * i, y - i, c)
            px(t, x + side * i, y - i - 1, c)


def part_wings(t, spec):
    _, cx, cy, span, c = spec
    for side in (-1, 1):
        for i in range(span):
            for dy in range(3):
                px(t, cx + side * (i + 1), cy + dy - i // 2, c)


def part_tail(t, spec):
    _, x, y, dx, dy, c = spec
    line(t, x, y, x + dx, y + dy, c, 2)


def part_crown(t, spec):
    _, cx, y, c = spec
    rect(t, cx - 3, y, cx + 3, y + 1, c)
    for x in (cx - 3, cx, cx + 3):
        px(t, x, y - 1, c)


def part_halo(t, spec):
    _, cx, cy, rx, c = spec
    for x in range(cx - rx, cx + rx + 1):
        px(t, x, cy, c)
    px(t, cx - rx - 1, cy + 1, c)
    px(t, cx + rx + 1, cy + 1, c)


def part_shell(t, spec):
    _, cx, cy, rx, c = spec
    ell(t, cx, cy, rx, rx, c)
    ell(t, cx, cy, max(1, rx - 2), max(1, rx - 2), PARCH)
    ell(t, cx, cy, max(1, rx - 4), max(1, rx - 4), c)


def part_antennae(t, spec):
    _, cx, y, span, c = spec
    for side in (-1, 1):
        line(t, cx, y, cx + side * span, y - 3, c)


def part_spikes(t, spec):
    _, cx, y, n, c = spec
    for i in range(n):
        x = cx - (n - 1) + 2 * i
        px(t, x, y, c)
        px(t, x, y - 1, c)


def part_arms(t, spec):
    _, y, x_left, x_right, c = spec
    rect(t, x_left, y, x_left + 1, y + 4, c)
    rect(t, x_right, y, x_right + 1, y + 4, c)


def part_sparkle(t, spec):
    _, pts, c = spec
    sparkles(t, pts, c)


def part_stripes(t, spec):
    _, cx, cy, rx, n, c = spec
    for i in range(n):
        x = cx - rx + 2 + 3 * i
        rect(t, x, cy - 2, x + 1, cy + 2, c)


PARTS = {
    "body": part_body,
    "eyes": part_eyes,
    "fangs": part_fangs,
    "legs": part_legs,
    "horns": part_horns,
    "wings": part_wings,
    "tail": part_tail,
    "crown": part_crown,
    "halo": part_halo,
    "shell": part_shell,
    "antennae": part_antennae,
    "spikes": part_spikes,
    "arms": part_arms,
    "sparkle": part_sparkle,
    "stripes": part_stripes,
}


def draw(specs):
    """Paint a tile from a list of part specs, then outline it.

    Specs are flat ("eyes", 0, xs, y, size, white, pupil) or nested
    ("eyes", (0, xs, y, size, white, pupil)) - the nested form reads better
    in the art tables.
    """
    t = new_tile()
    for spec in specs:
        name, args = spec[0], spec[1:]
        if len(args) == 1 and isinstance(args[0], tuple):
            args = args[0]
        PARTS[name](t, (name,) + tuple(args))
    outline(t)
    return t


# ------------------------------------------------------- sheet and output --
# The .pic is written here, not by gfx4snes. Two facts about the sprite layer
# decide the byte layout, and both are proven against gfx4snes's own output in
# tools/check_art.py rather than assumed:
#
#   one 8x8 4bpp tile = 32 bytes:
#     bytes 0..15  : plane0,plane1 interleaved per row  (the low two bits)
#     bytes 16..31 : plane2,plane3 interleaved per row  (the high two bits)
#     bit 7 of a plane byte is the leftmost pixel
#
#   sprite tile data lives in a grid 16 tiles wide, so a 16x16 sprite is NOT
#   four consecutive tiles: the hardware reads slot p (top-left), p+1
#   (top-right), p+16 (bottom-left), p+17 (bottom-right). Eight 16x16 sprites
#   fit in one pair of grid rows, so sprite N is at p = (N/8)*32 + (N%8)*2,
#   and p is also the OAM tile number (OAM counts 16-byte units).
#
# Writing the .pic directly keeps tile ids exact: gfx4snes dedups identical
# 8x8 tiles and reorders the pool, which silently shifts every tile number.
SUB_ORDER = ((0, 0), (0, 1), (1, 0), (1, 1))  # TL, TR, BL, BR
SUB_SLOT = (0, 1, 16, 17)  # grid slots they occupy, relative to the sprite's slot
SUB_COLS = 8  # 16x16 tiles per sheet row, so the sheet is 128 px wide

# The sprite layer addresses one 16 KB block of tile data: oamInitGfxSet's
# address is a VRAM word address and REG_OBSEL gets (address >> 13), i.e. the
# block number in 16 KB units, so tile numbers wrap inside 16 KB. At 4bpp a
# 16x16 sprite is 128 bytes, so the whole pool must stay under 128 tiles -
# check_art.py enforces it, because a pool that overflows renders as aliasing
# garbage and nothing else in the toolchain notices.
OBJ_TILE_BYTES = 16384
MAX_SPRITE_TILES = OBJ_TILE_BYTES // (4 * 32)


def encode8(pixels):
    """One 8x8 block of palette indices -> 32 bytes in the gfx4snes layout."""
    out = bytearray(32)
    for plane in range(4):
        for y in range(8):
            byte = 0
            for x in range(8):
                if (pixels[y][x] >> plane) & 1:
                    byte |= 1 << (7 - x)
            out[(plane // 2) * 16 + (plane % 2) + y * 2] = byte
    return bytes(out)


def sub_tile(tile, sy, sx):
    """One 8x8 quadrant of a 16x16 tile."""
    return [row[sx * 8 : sx * 8 + 8] for row in tile[sy * 8 : sy * 8 + 8]]


def sprite_slot(n):
    """Grid slot of a 16x16 tile's top-left 8x8 = its OAM tile number."""
    return (n // 8) * 32 + (n % 8) * 2


def write_pic(tiles, path):
    """Write the tile pool in the sprite grid layout: tile N at grid slot
    sprite_slot(N), its four 8x8 sub-tiles at slot +0, +1, +16, +17."""
    slots = ((len(tiles) + 7) // 8) * 32
    data = bytearray(slots * 32)
    for n, tile in enumerate(tiles):
        p = sprite_slot(n)
        for k, (sy, sx) in enumerate(SUB_ORDER):
            start = (p + SUB_SLOT[k]) * 32
            data[start : start + 32] = encode8(sub_tile(tile, sy, sx))
    with open(path, "wb") as fh:
        fh.write(data)
    return len(data)


def write_bg_pic(tiles, path):
    """Write background tiles in reading order: tile N at byte N*32.

    A background addresses its own 16 KB block, so this is the plain layout -
    NOT the sprite grid layout write_pic uses. Tiles uploaded into the block the
    SDK's font is uploaded into share it with the font, and a map cell names its
    tile with eight bits: the font owns tiles 0..255, so the wall's tiles are
    the font's never-printed ones, from GLYPH_FREE up (see ART_BG_TILE_BASE in
    art.h).
    """
    data = b"".join(encode8(tile) for tile in tiles)
    with open(path, "wb") as fh:
        fh.write(data)
    return len(data)


def sheet_pixels(tiles):
    """Lay the tiles out as a plain raster sheet of 16x16 tiles (for viewing).

    The sheet is a debugging artifact and the input to check_art.py; the ROM
    reads the .pic, not the PNG, so this layout is deliberately the obvious one.
    """
    height = ((len(tiles) + SUB_COLS - 1) // SUB_COLS) * TILE
    px_map = [[0] * (SUB_COLS * TILE) for _ in range(height)]
    for idx, tile in enumerate(tiles):
        sy, sx = divmod(idx, SUB_COLS)
        for y in range(TILE):
            for x in range(TILE):
                px_map[sy * TILE + y][sx * TILE + x] = tile[y][x]
    return px_map


def snes_color(rgb):
    """SNES 15-bit color: 5 bits per channel, packed as B G RRRRR."""
    r, g, b = rgb
    return ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3)


def write_palette(path):
    """Write every sprite palette, in index order, one after the other.

    gfx4snes sorts the palette it writes by color frequency, which would break
    the one rule this project depends on: palette index == tile pixel index ==
    the constants in art.h. So the palette is generated here and linked into
    the ROM instead of the tool's output.

    oamInitGfxSet loads this at CGRAM entry 128 + 16 * palette number, so the
    first block is sprite palette 0, the second palette 1 (clubs), the third
    palette 2 (the radiant potion). Index 0 of each block stays transparent.
    """
    data = b"".join(
        struct.pack("<H", snes_color(c)) for pal in SPRITE_PALETTES for c in pal
    )
    with open(path, "wb") as fh:
        fh.write(data)
    return len(data)


def write_bg_palette(path):
    """Write the wall's 16 colors: BG palette 0, at CGRAM entry 0.

    That is the palette the text prints in as well, so index 0 is the mortar and
    index 1 the ink. The sprite palettes live at 128 and are not touched."""
    data = b"".join(struct.pack("<H", snes_color(c)) for c in PALETTE_STONE)
    with open(path, "wb") as fh:
        fh.write(data)
    return len(data)


def write_png(px_map, path, palette=PALETTE):
    w, h = len(px_map[0]), len(px_map)
    raw = b"".join(b"\x00" + bytes(row) for row in px_map)

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    plte = b"".join(
        bytes(c) for c in (palette + [(0, 0, 0)] * (256 - len(palette)))
    )
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
        + chunk(b"PLTE", plte)
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )
    with open(path, "wb") as fh:
        fh.write(png)


def preview(tiles, count):
    for idx in range(min(count, len(tiles))):
        print("tile %d" % idx)
        for y in range(TILE):
            print("".join(PREVIEW_CHARS[c] for c in tiles[idx][y]))
        print()
