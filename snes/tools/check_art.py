#!/usr/bin/env python3
"""Check the art pipeline: the .pic byte layout, and the sheet <-> .pic identity.

Four things are verified, all against files that ship with PVSnesLib:

1. The 4bpp byte layout of one 8x8 tile (32 bytes, planes 0+1 then 2+3,
   interleaved per row). Proved by encoding a shipped example sheet and
   comparing with the shipped .pic byte for byte.

2. The 16x16 sprite layout. The sprite tile grid is 16 tiles wide, so a 16x16
   sprite is NOT four consecutive tiles: the hardware reads grid slots
   p, p+1, p+16, p+17. Proved the same way, against gfx4snes's own -s 16
   output. Getting this wrong is invisible in every other check and shows up
   on screen as shuffled card art.

3. The tile NUMBERS a sprite is drawn with. The AnimatedSprite demo ships a
   sheet, the .pic for it, and the numbers it passes to oamSet at run time
   (sprTiles = {0,2,4,...,14,32}). Decoding its .pic at its own numbers must
   reproduce its sheet - that is the only proof that artcore.sprite_slot is the
   number the hardware wants, and not the byte offset divided by something.

4. snes/assets/cards.pic holds exactly the tiles of snes/assets/cards.png, in
   the same order, with no dedup and no reordering - so tile id N in
   assets/art.h is tile N of the sheet, and the slots past the last tile are
   blank. The palette is the sprite palettes in index order, so palette index
   == pixel index == the color names in artcore.py. The pool must also fit the
   16 KB the sprite layer addresses: a pool that overflows wraps its tile
   numbers and renders as aliasing garbage.

5. The tile layout and the map of a *background*, proved against the SDK's own
   Mode1Png demo: its .png, its .pic, its map and its palette are all shipped.
   Decoding its .pic at the tile number its map names reproduces its .png tile
   for tile - so a background's tiles are the plain 8x8 grid (tile N at byte
   N*32), NOT the sprite grid the card art uses, and a map cell is two bytes:
   the tile number, then the attribute. And the demo's own pool is bigger than a
   map can name (392 tiles, tile numbers stop at 255), which is the proof that a
   map cell names its tile with EIGHT bits: the dungeon wall shares the font's
   block, and the font owns every one of those 256 numbers.

6. snes/assets/dungeon.pic, dungeon.pal and assets/wall.h hold the wall the
   generator draws: the tiles in reading order, the 16 colors of BG palette 0
   (index 0 the mortar a text space is drawn in, index 1 the ink), the 32x32 map
   the text console paints, the torches, and the brick grid's formulae - column
   class, row parity, chipped, lit - spelled out a second time, so the UI paints
   what the art published and not a near miss.

    python3 snes/tools/check_art.py            # PVSNESLIB_HOME, then ~/pvsneslib/pvsneslib
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import artcore  # noqa: E402
import make_art  # noqa: E402  the generator: the wall's files are checked against it
import pngread  # noqa: E402

ASSETS = os.path.join(os.path.dirname(HERE), "assets")
SDK = os.environ.get("PVSNESLIB_HOME", os.path.expanduser("~/pvsneslib/pvsneslib"))
EXAMPLE = os.path.join(
    SDK, "snes-examples", "graphics", "Sprites", "DynamicEngineMetaSprite"
)
ANIMATED = os.path.join(SDK, "snes-examples", "graphics", "Sprites", "AnimatedSprite")
BACKGROUND = os.path.join(SDK, "snes-examples", "graphics", "Backgrounds", "Mode1Png")

# The tile numbers AnimatedSprite passes to oamSet, copied from its source.
ANIMATED_TILES = [0, 2, 4, 6, 8, 10, 12, 14, 32]


def decode8(data, off):
    """Inverse of artcore.encode8: 32 bytes -> 64 palette indices, row-major."""
    out = []
    for y in range(8):
        for x in range(8):
            v = 0
            for plane in range(4):
                byte = data[off + (plane // 2) * 16 + (plane % 2) + y * 2]
                v |= ((byte >> (7 - x)) & 1) << plane
            out.append(v)
    return tuple(out)


def decode_sprite(data, slot):
    """Grid slot of a 16x16 sprite -> 16 rows of 16 palette indices."""
    rows = [[0] * 16 for _ in range(16)]
    for k, (sy, sx) in enumerate(artcore.SUB_ORDER):
        flat = decode8(data, (slot + artcore.SUB_SLOT[k]) * 32)
        for y in range(8):
            for x in range(8):
                rows[sy * 8 + y][sx * 8 + x] = flat[y * 8 + x]
    return rows


def quantize(rgb):
    """SNES colors are 5 bits per channel; compare at that precision."""
    r, g, b = rgb
    return (r >> 3, g >> 3, b >> 3)


def tiles_of(rows, size):
    """Split a raster sheet into tiles of `size` x `size`."""
    out = []
    for y0 in range(0, len(rows), size):
        for x0 in range(0, len(rows[0]), size):
            out.append([[rows[y0 + y][x0 + x] for x in range(size)] for y in range(size)])
    return out


def compare(name, mine, want, unit):
    same = bytes(mine) == want
    print("%s: %s (%d bytes vs %d from %s)" % (
        name,
        "identical" if same else "MISMATCH",
        len(mine),
        len(want),
        unit,
    ))
    if not same:
        for i in range(0, min(len(want), len(mine)), 32):
            if want[i : i + 32] != mine[i : i + 32]:
                print("  first differing 8x8 slot %d:" % (i // 32))
                print("    gfx4snes:", list(want[i : i + 32]))
                print("    ours    :", list(mine[i : i + 32]))
                break
    return same


def check_encoder():
    """Reproduce two shipped examples byte for byte."""
    results = []

    pic = os.path.join(EXAMPLE, "spritehero8.pic")
    png = os.path.join(EXAMPLE, "spritehero8.png")
    if os.path.exists(pic) and os.path.exists(png):
        _, rows = pngread.png_sheet(png)
        mine = b"".join(
            artcore.encode8([rows[y0 + y][x0 : x0 + 8] for y in range(8)])
            for y0 in range(0, 16, 8)
            for x0 in range(0, 64, 8)
        )
        results.append(compare("4bpp 8x8 byte layout", mine, open(pic, "rb").read(), "spritehero8.png"))
    else:
        print("SKIP 8x8 layout check: %s not found (set PVSNESLIB_HOME)" % pic)

    pic = os.path.join(EXAMPLE, "spritehero16.pic")
    png = os.path.join(EXAMPLE, "spritehero16.png")
    if os.path.exists(pic) and os.path.exists(png):
        _, rows = pngread.png_sheet(png)
        mine = bytearray(((len(rows) // 16) * (len(rows[0]) // 16) + 7) // 8 * 32 * 32)
        for n, tile in enumerate(tiles_of(rows, 16)):
            slot = artcore.sprite_slot(n)
            for k, (sy, sx) in enumerate(artcore.SUB_ORDER):
                start = (slot + artcore.SUB_SLOT[k]) * 32
                mine[start : start + 32] = artcore.encode8(
                    [row[sx * 8 : sx * 8 + 8] for row in tile[sy * 8 : sy * 8 + 8]]
                )
        results.append(
            compare("16x16 sprite grid layout", mine, open(pic, "rb").read(), "spritehero16.png")
        )
    else:
        print("SKIP 16x16 layout check: %s not found (set PVSNESLIB_HOME)" % pic)

    return all(r is not False for r in results) if results else None


def bmp_indices(path):
    """Row-major palette indices of an 8bpp indexed BMP (top row first)."""
    b = open(path, "rb").read()
    off = struct.unpack("<I", b[10:14])[0]
    w, h = struct.unpack("<ii", b[18:26])
    stride = ((w + 3) // 4) * 4
    return w, h, [
        list(b[off + (h - 1 - y) * stride : off + (h - 1 - y) * stride + w])
        for y in range(h)
    ]


def check_tile_numbers():
    """Decode AnimatedSprite's .pic at the numbers that demo uses at run time."""
    pic = os.path.join(ANIMATED, "sprites.pic")
    bmp = os.path.join(ANIMATED, "sprites.bmp")
    if not (os.path.exists(pic) and os.path.exists(bmp)):
        print("SKIP tile number check: %s not found (set PVSNESLIB_HOME)" % pic)
        return None

    w, h, rows = bmp_indices(bmp)
    data = open(pic, "rb").read()
    frames = h // 16
    bad = [
        k
        for k in range(min(frames, len(ANIMATED_TILES)))
        if decode_sprite(data, ANIMATED_TILES[k])
        != [rows[k * 16 + y][0:16] for y in range(16)]
    ]
    naive = [
        k
        for k in range(min(frames, len(ANIMATED_TILES)))
        if decode_sprite(data, k * 4) != [rows[k * 16 + y][0:16] for y in range(16)]
    ]
    if bad:
        print(
            "tile numbers: AnimatedSprite's own sprTiles numbers do not decode its sheet at %s"
            % bad[:9]
        )
        return False
    print(
        "tile numbers: AnimatedSprite's sheet decodes exactly at sprTiles = {%s}, which is (N/8)*32 + (N%%8)*2 - the same formula artcore.sprite_slot and SPRITE_TILE use (%d of %d frames, the linear byte-offset model fails at %s)"
        % (", ".join(str(n) for n in ANIMATED_TILES), len(ANIMATED_TILES), frames, naive[:6])
    )
    return True


def check_assets():
    """Every tile of the sheet must be in the .pic at its own grid slot."""
    png_pal, rows = pngread.png_sheet(os.path.join(ASSETS, "cards.png"))
    pal = pngread.pal_colors(os.path.join(ASSETS, "cards.pal"))
    data = open(os.path.join(ASSETS, "cards.pic"), "rb").read()

    ok = True
    want = [c for block in artcore.SPRITE_PALETTES for c in block]
    if [quantize(c) for c in pal] != [quantize(c) for c in want]:
        ok = False
        print("palette: cards.pal is not the sprite palettes in index order")
    else:
        print(
            "palette: %d sprite palettes x %d colors in index order, index 0 of each transparent"
            % (len(artcore.SPRITE_PALETTES), len(artcore.SPRITE_PALETTES[0]))
        )

    sheet = tiles_of(rows, 16)
    ntiles = len(data) // 128
    if ntiles > artcore.MAX_SPRITE_TILES:
        print(
            "tile pool: %d tiles = %d B, the sprite layer addresses %d B (%d tiles) - tile numbers wrap"
            % (ntiles, len(data), artcore.OBJ_TILE_BYTES, artcore.MAX_SPRITE_TILES)
        )
        return False
    if len(sheet) > ntiles:
        print("sheet has %d 16x16 tiles, the .pic has room for %d - they must match" % (len(sheet), ntiles))
        return False

    drift = [n for n in range(len(sheet)) if decode_sprite(data, artcore.sprite_slot(n)) != sheet[n]]
    pad = [n for n in range(len(sheet), ntiles) if decode_sprite(data, artcore.sprite_slot(n)) != [[0] * 16 for _ in range(16)]]
    if drift or pad:
        ok = False
        if drift:
            print("tile ids drift at: %s" % drift[:8])
        if pad:
            print("padding slots are not blank: %s" % pad[:8])
    else:
        print(
            "tile pool: %d tiles in %d B of the %d B sprite tile region, tile N at grid slot (N/8)*32 + (N%%8)*2 = its OAM tile number, identical to the sheet"
            % (len(sheet), len(data), artcore.OBJ_TILE_BYTES)
        )
    return ok


def bg_tile_at(data, number):
    """The .pic's background tile `number`, as 8 rows of 8 palette indices.

    A background's tiles are the plain 8x8 grid: tile N lives at byte N*32.
    """
    flat = decode8(data, number * artcore.BG_TILE_BYTES)
    return [[flat[y * 8 + x] for x in range(8)] for y in range(8)]


def bg_pool(sheet):
    """A sheet's tile pool as a background converter builds it: unique tiles, in
       the order the sheet first asks for each, plus each sheet tile's number."""
    pool = []
    owner = []
    for tile in sheet:
        for number, other in enumerate(pool):
            if other == tile:
                break
        else:
            pool.append(tile)
            number = len(pool) - 1
        owner.append(number)
    return pool, owner


def check_background():
    """The layout and the map of a background, proved on the SDK's own demo."""
    pic = os.path.join(BACKGROUND, "pvsneslib.pic")
    cmap = os.path.join(BACKGROUND, "pvsneslib.map")
    png = os.path.join(BACKGROUND, "pvsneslib.png")
    if not all(os.path.exists(p) for p in (pic, cmap, png)):
        print("SKIP background layout check: %s not found (set PVSNESLIB_HOME)" % BACKGROUND)
        return None

    data = open(pic, "rb").read()
    cells = open(cmap, "rb").read()
    _, rows = pngread.png_sheet(png)
    sheet = tiles_of(rows, 8)
    pool, owner = bg_pool(sheet)
    ncalls = len(cells) // 2
    names = [cells[i * 2] for i in range(ncalls)]
    attrs = sorted(set(cells[i * 2 + 1] for i in range(ncalls)))
    ntiles = len(data) // artcore.BG_TILE_BYTES
    ok = True

    drift = [n for n in range(len(pool)) if bg_tile_at(data, n) != pool[n]]
    if drift or ntiles != len(pool):
        ok = False
        print(
            "background tiles: the .pic holds %d tiles, the sheet dedups to %d, and %d of them are not at byte N*32 (%s)"
            % (ntiles, len(pool), len(drift), drift[:8])
        )
    else:
        print(
            "background layout: %d unique 8x8 tiles in reading order, tile N at byte N*32 - the plain grid, not the sprite grid the card art uses (its map's cells name their own tile at that byte)"
            % ntiles
        )

    # ... and the map, cell by cell: two bytes, the tile number then the attribute.
    wrong = [
        i
        for i in range(ncalls)
        if owner[i] < artcore.MAX_GLYPH_TILES
        and (names[i] != owner[i] or bg_tile_at(data, names[i]) != sheet[i])
    ]
    approx = [i for i in range(ncalls) if owner[i] >= artcore.MAX_GLYPH_TILES]
    past = [n for n in names if n >= artcore.MAX_GLYPH_TILES]
    if wrong or past or not set(attrs) <= {0, 1}:
        ok = False
        print(
            "map cells: %d cells name their own tile at %s; %d name a tile past the eight bits a cell has, and the attribute byte is %s"
            % (ncalls, wrong[:8], len(approx), attrs)
        )
    else:
        print(
            "map cells: %d cells x 2 B, low byte the tile number (max %d - a cell names its tile with EIGHT bits, so the demo's %d-tile pool is not all addressable and the %d cells past the limit are drawn with an approximation), high byte the attribute %s"
            % (ncalls, max(names), len(pool), len(approx), attrs)
        )

    # Same tiles, wrong layout: the sprite grid the card art needs is a different
    # numbering, and the demo's .pic cannot even address it.
    slots = sorted({artcore.sprite_slot(n) for n in names})
    out_of_pool = [s for s in slots if s >= ntiles]
    if not out_of_pool:
        ok = False
        print(
            "map cells: read as sprite grid slots the numbers fit the pool's %d tiles anyway (%s) - nothing separates the two layouts"
            % (ntiles, slots[:8])
        )
    else:
        print(
            "map cells: read as sprite grid slots instead of as byte N*32, %d of the %d numbers the map needs are past the .pic's %d tiles entirely - the two layouts are not the same thing"
            % (len(out_of_pool), len(slots), ntiles)
        )
    return ok


def wall_map():
    """art_wall_map, as wall.h writes it: every cell of the 32x32 map, in order."""
    src = open(os.path.join(ASSETS, "wall.h")).read()
    start = src.index("art_wall_map[")
    body = src[start : src.index("};", start)]
    return [int(v, 16) for v in re.findall(r"0x[0-9a-fA-F]{1,4}", body)]


def wall_torches():
    """art_wall_torches, as wall.h writes it: the four torch cells."""
    src = open(os.path.join(ASSETS, "wall.h")).read()
    start = src.index("art_wall_torches[")
    body = src[start : src.index("};", start)]
    return [tuple(int(v) for v in pair) for pair in re.findall(r"\{(\d+), *(\d+)\}", body)]


def stone_pixels():
    """The wall's stone tiles, in the pool's own order: the brick grid's
       combinations, which is what the pool is - a 32x32 map with four torches
       does not show every one of them.
    """
    return [
        make_art.stone_tile(col, row, chip, light)
        for light in range(make_art.HOT_STONE + 1)
        for chip in (False, True)
        for row in range(make_art.BRICK_ROWS)
        for col in range(make_art.BRICK_COLS)
    ]


def check_wall():
    """The wall's files are the wall the generator draws, tile and pixel by pixel."""
    tiles = make_art.build_bg_tiles()
    wall = make_art.build_wall_map()
    pic = open(os.path.join(ASSETS, "dungeon.pic"), "rb").read()
    pal = open(os.path.join(ASSETS, "dungeon.pal"), "rb").read()
    ok = True

    # 1. The tiles, in reading order: the pool a map's tile numbers address.
    drift = [n for n in range(len(tiles)) if bg_tile_at(pic, n) != tiles[n]]
    if pic != b"".join(artcore.encode8(tile) for tile in tiles) or drift:
        ok = False
        print("wall tiles: dungeon.pic is %d B with %d tiles out of reading order (%s)" % (len(pic), len(drift), drift[:8]))
    elif len(tiles) > artcore.MAX_GLYPH_TILES - make_art.BG_TILE_BASE:
        ok = False
        print(
            "wall tiles: %d tiles from tile %d, but a map cell only names tiles below %d"
            % (len(tiles), make_art.BG_TILE_BASE, artcore.MAX_GLYPH_TILES)
        )
    else:
        print(
            "wall tiles: %d tiles in %d B of dungeon.pic at byte N*32 - the plain background grid, from tile %d (below it the console prints a glyph) and under the %d tile numbers a map cell has"
            % (len(tiles), len(pic), make_art.BG_TILE_BASE, artcore.MAX_GLYPH_TILES)
        )

    # 2. The palette: BG palette 0, the one the text prints in as well.
    colors = [struct.unpack("<H", pal[i * 2 : i * 2 + 2])[0] for i in range(len(pal) // 2)]
    want = [artcore.snes_color(c) for c in artcore.PALETTE_STONE]
    mortar = colors[artcore.MORTAR] if len(colors) > artcore.MORTAR else -1
    if colors != want or len(pal) != 32:
        ok = False
        print("wall palette: dungeon.pal is %d B, not the %d stone colors in index order" % (len(pal), len(want)))
    elif mortar < 0 or colors[artcore.INK] != 0x7FFF or max(mortar & 0x1F, (mortar >> 5) & 0x1F, mortar >> 10) >= 0x10:
        ok = False
        print(
            "wall palette: index 1 is 0x%04x and index 0 0x%04x: the text needs its ink white, and its spaces dark enough to read as the joints between bricks"
            % (colors[artcore.INK], mortar)
        )
    else:
        print(
            "wall palette: %d colors in index order at CGRAM entry 0 - index 0 (0x%04x) is the mortar a text space is drawn in, index 1 the 0x%04x ink the text prints in, flame %d and its core %d"
            % (len(colors), mortar, colors[artcore.INK], artcore.FLAME, artcore.CORE)
        )

    # 3. The map: the header against the generator, cell by cell, torches included.
    cells = wall_map()
    torches = wall_torches()
    wrong = []
    for y in range(make_art.MAP_ROWS):
        for x in range(make_art.MAP_COLS):
            got = cells[y * make_art.MAP_COLS + x]
            if (x, y) in make_art.TORCHES:
                want = make_art.BG_TILE_TORCH_IDS[make_art.TORCHES.index((x, y)) % 2]
            else:
                want = make_art.bg_tile_id(
                    x % make_art.BRICK_COLS,
                    y % make_art.BRICK_ROWS,
                    make_art.chipped(x, y),
                    make_art.torch_light(x, y),
                )
            if got != want:
                wrong.append((x, y, got, want))
    ontext = [t for t in torches if t[1] in make_art.PRINTED_ROWS]
    unused = [n for n in make_art.BG_TILE_TORCH_IDS if n not in set(cells)]
    past = [n for n in cells if n < make_art.BG_TILE_BASE or n >= artcore.MAX_GLYPH_TILES]
    if cells != wall or [tuple(t) for t in torches] != list(make_art.TORCHES):
        ok = False
        print(
            "wall map: assets/wall.h is stale - %d cells and torches %s, the generator builds %d cells and torches %s"
            % (len(cells), torches, len(wall), list(make_art.TORCHES))
        )
    elif wrong or ontext or unused or past:
        ok = False
        print(
            "wall map: %d cells name the wrong tile (%s), %d torches sit in rows text is printed on (%s), %d torch tiles unused, %d cells name a tile outside the wall's (%s)"
            % (len(wrong), wrong[:4], len(ontext), ontext, len(unused), len(past), past[:4])
        )
    else:
        print(
            "wall map: %d cells match the brick grid cell by cell - column class, row parity, chipped, lit - the %d torches alternate the %d torch tiles and sit in rows no screen prints text on, every cell naming a tile from %d to %d (below that the console prints a glyph)"
            % (len(cells), len(torches), len(make_art.BG_TILE_TORCH_IDS), make_art.BG_TILE_BASE, artcore.MAX_GLYPH_TILES - 1)
        )

    # 4. The pixels: every stone tile is its brick's bevel and joint, and only the
    #    torches burn. Read off the drawn tiles, in the pool's own numbering.
    stones = stone_pixels()
    joint = [
        (x, y, n)
        for n, tile in enumerate(stones)
        for y in range(artcore.BG_TILE)
        for x in range(artcore.BG_TILE)
        if (tile[y][x] == artcore.STONE_LEVELS[n // 12]["joint"])
        != (
            (x == 7 and n % 3 == make_art.BRICK_COLS - 1)
            or (y == 7 and (n // 3) % 2 == make_art.BRICK_ROWS - 1)
        )
    ]
    burn = [n for n, tile in enumerate(stones) if artcore.FLAME in sum(tile, []) or artcore.CORE in sum(tile, [])]

    def sums(role):
        """The brightness of one drawing role, by light level."""
        return [
            sum(artcore.PALETTE_STONE[artcore.STONE_LEVELS[l][role]])
            for l in range(make_art.HOT_STONE + 1)
        ]

    edge, face, shade, jointc = sums("bright"), sums("mid"), sums("shadow"), sums("joint")
    tone = [
        role
        for role, levels in (("mid", face), ("joint", jointc), ("shadow", shade))
        if levels != sorted(levels)
    ] + [l for l in range(make_art.HOT_STONE + 1) if not edge[l] > face[l] > shade[l]]
    if edge[make_art.HOT_STONE] != max(edge) or edge[make_art.HOT_STONE] <= edge[0]:
        tone.append("bright")
    tint = all(
        artcore.PALETTE_STONE[c][0] > artcore.PALETTE_STONE[c][2]
        for c in artcore.STONE_LEVELS[make_art.HOT_STONE].values()
    ) and all(artcore.PALETTE_STONE[c][2] > artcore.PALETTE_STONE[c][0] for c in artcore.STONE_LEVELS[0].values()) and all(
        artcore.PALETTE_STONE[artcore.STONE_LEVELS[l]["joint"]][0] > artcore.PALETTE_STONE[artcore.STONE_LEVELS[l]["joint"]][2]
        for l in (1, make_art.HOT_STONE)
    )
    if joint or tone or burn or not tint:
        ok = False
        print(
            "wall pixels: %d pixels are drawn as a joint where the brick grid has none (%s); %d stone tiles burn in flame colors (%s); the stone tones are out of order %s (%s/%s/%s vs %s), the tint as stated %s"
            % (len(joint), joint[:6], len(burn), burn, tone, edge, face, shade, jointc, tint)
        )
    else:
        print(
            "wall pixels: %d stone tiles draw their brick's bevel and its joint exactly where the brick grid puts them, and only the %d torch tiles use the flame's colors; the bevel runs highlight over face over shadow at every light level (%s over %s over %s), torchlight lifts the face, the joints and the shadowed edge (%s, %s, %s) and its brightest highlight burns right beside the flame (%s), the cold stone blue-tinted, the mortar out at the edge of the reach warmed and the stone beside the flame warm all over"
            % (len(stones), len(make_art.BG_TILE_TORCH_IDS), edge, face, shade, face, jointc, shade, edge)
        )
    return ok


def main():
    results = [check_encoder(), check_tile_numbers(), check_assets(), check_background(), check_wall()]
    return 0 if all(r is not False for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
