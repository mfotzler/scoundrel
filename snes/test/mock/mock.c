#include "snes.h"

#include <string.h>

#include "../../assets/art.h" /* ART_BG_TILE_*: the wall art the UI uploads */

#define FIRST_GLYPH 32
/* The map the console flushes holds the text *and* the dungeon wall. A cell
   names its tile with eight bits, the font's printable glyphs are tiles
   0..ART_BG_TILE_BASE-1, and from ART_BG_TILE_BASE up (art.h: the font's
   never-printed half) every tile the map can name is the wall - so the mock
   reads a low tile as a letter and a high one as blank. test_ui.c asserts
   ART_BG_TILE_BASE against the glyphs the UI can print: a wall tile read as a
   glyph is the kind of nonsense no one would see coming. */
#define PRINTABLE_GLYPHS ART_BG_TILE_BASE

u8 scr_txt_font_map[0x800];
u8 scr_txt_dirty;

/* The wall art the UI uploads at init: the ROM gets it from assets/dungeon.pic
   through snes/dungeon_data.asm, and the tests only need something to point at.
   The compile-time assert says this stand-in is exactly as big as the art.h
   upload size the UI passes - a wall uploaded from a short array reads as the
   font's own tiles sitting where the wall's should be. The test fills it with
   the generated blob (mock_load_wall_art), so what the UI's upload lands in
   VRAM is the art the generator published, byte for byte. */
u8 dungeon_til[ART_BG_TILE_BYTES];
typedef char mock_wall_art_size[(ART_BG_TILE_BYTES == sizeof(dungeon_til)) ? 1 : -1];

void mock_load_wall_art(const u8 *bytes, int size) {
    if (size > (int)sizeof(dungeon_til)) {
        size = (int)sizeof(dungeon_til);
    }
    memcpy(dungeon_til, bytes, (size_t)size);
}

/* Sprite table, as the UI sees it: position, tile, flips, palette, visibility. */
#define SPRITES 128
static int spr_x[SPRITES];
static int spr_y[SPRITES];
static int spr_tile[SPRITES];
static int spr_hflip[SPRITES];
static int spr_vflip[SPRITES];
static int spr_pal[SPRITES];
static int spr_visible[SPRITES];
static int spr_writes;
static int oam_id_misaligned;
static int vram_writes;

static u16 queued_pad;
static int flushes;

void mock_press(u16 pad) {
    queued_pad = pad;
}

/* Reading the pads happens at the start of a frame, right after VBlank: the
   library's VBlank handler flushes the text map then, once, and clears the
   dirty flag. Modelled here so tests can count VRAM transfers. */
u16 padsDown(u8 which) {
    u16 pad = queued_pad;
    (void)which;
    queued_pad = 0;
    if (scr_txt_dirty) {
        flushes++;
        scr_txt_dirty = 0;
    }
    return pad;
}

/* The palette the text console prints in, as it was init'd. The real library
   encodes it in the attribute byte of every cell the console writes, and the
   mock writes the same attribute, so a UI that init'd the console at another
   palette lands its glyphs in that palette's colors - the dungeon wall lives in
   palette 0, and the ink has to stay readable. */
static u8 console_palnum;

void consoleInitDefaultText(u8 palnum) {
    console_palnum = palnum;
}

void bgSetGfxPtr(u8 which, u16 addr) {
    (void)which;
    (void)addr;
}

void bgSetMapPtr(u8 which, u16 addr, u8 size) {
    (void)which;
    (void)addr;
    (void)size;
}

void setMode(u8 mode, u8 mode3setting) {
    (void)mode;
    (void)mode3setting;
}

static u8 mock_bg_x, mock_bg_y;
static int mock_bg_calls;

void bgSetScroll(u8 which, u16 x, u16 y) {
    (void)which;
    mock_bg_x = (u8)x;
    mock_bg_y = (u8)y;
    mock_bg_calls++;
}

/* CGRAM: the palette the PPU reads. The SDK gives ui.c a setPaletteColor macro
 * that writes one entry through the register pair ($2121 then $2122 twice); the
 * mock keeps the memory itself, so a test can read the color back out and watch
 * it change. */
static u16 cgram[256];
static int mock_palette_writes;

void setPaletteColor(u8 entry, u16 color) {
    cgram[entry] = color;
    mock_palette_writes++;
}

void bgSetDisable(u8 which) {
    (void)which;
}

void setScreenOn(void) {}

void WaitForVBlank(void) {}

void consoleDrawText(u16 x, u16 y, char *fmt, ...) {
    char buf[128];
    va_list args;
    u16 i;

    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    for (i = 0; buf[i] != 0 && x + i < 32; i++) {
        scr_txt_font_map[y * MAP_ROW + (x + i) * 2] = (u8)(buf[i] - FIRST_GLYPH);
        /* the attribute the console's own palette selects, plus the bit that
           puts the text in front of the dungeon wall it prints over */
        scr_txt_font_map[y * MAP_ROW + (x + i) * 2 + 1] =
            (u8)((console_palnum << 4) | (1 << 5));
    }
    scr_txt_dirty = 1;
}

void oamInit(void) {
    int i;
    for (i = 0; i < SPRITES; i++) {
        spr_visible[i] = 0;
        spr_tile[i] = 0;
        spr_x[i] = 0;
        spr_y[i] = 0;
        spr_hflip[i] = 0;
        spr_vflip[i] = 0;
        spr_pal[i] = 0;
    }
    oam_id_misaligned = 0;
}

/* OAM ids are byte offsets into a table of 4-byte entries, so the SDK takes
   id = sprite number * 4. The mock models that: an id that is not a multiple
   of 4 lands in the middle of a neighbouring sprite, which is exactly the
   screen-wide mess it makes on real hardware, and no other check catches it. */
void oamSet(u16 id, u16 xspr, u16 yspr, u8 priority, u8 hflip, u8 vflip, u16 gfxoffset,
           u8 paletteoffset) {
    int slot;
    (void)priority;
    if (id & 3) {
        oam_id_misaligned++;
    }
    slot = id >> 2;
    if (slot < SPRITES) {
        spr_x[slot] = xspr;
        spr_y[slot] = yspr;
        spr_tile[slot] = gfxoffset;
        spr_hflip[slot] = hflip;
        spr_vflip[slot] = vflip;
        spr_pal[slot] = paletteoffset;
        spr_writes++;
    }
}

void oamSetEx(u16 id, u8 size, u8 hide) {
    int slot;
    (void)size;
    if (id & 3) {
        oam_id_misaligned++;
    }
    slot = id >> 2;
    if (slot < SPRITES) {
        spr_visible[slot] = !hide;
        spr_writes++;
    }
}

/* VRAM transfers: the expensive per-frame operation. The UI must never do one
   outside the VBlank text flush, so tests count these. The two the UI does at
   init are the dungeon wall's art - the tiles behind the font and the palette
   the text prints in - and they must land where art.h says they land, at the
   size art.h says they are, so the mock keeps the memories themselves: a test
   can read the bytes back out of VRAM and CGRAM, which is what proves an upload
   landed (a UI that uploaded the wall to the wrong address would show up as the
   font's own tiles sitting where the wall's should be). */
#define VRAM_BYTES 0x10000 /* the whole VRAM the chip has: 64 KB */
static u8 vram[VRAM_BYTES];
static const u8 *wall_tile_source;
static int wall_tile_dma;
static u32 wall_tile_bytes;
static int wall_pal_dma;
static u16 wall_pal_bytes;

void dmaCopyVram(const u8 *source, u16 target, u32 size) {
    u32 i;
    /* PVSnesLib addresses VRAM in words; these are the byte addresses. */
    if ((u32)target * 2 + size > VRAM_BYTES) {
        /* past the chip: a wrong address is exactly what this is for */
        for (i = 0; i < size; i++) {
            vram[VRAM_BYTES - 1] = source[i];
        }
    }
    else {
        for (i = 0; i < size; i++) {
            vram[(u32)target * 2 + i] = source[i];
        }
    }
    if (target == ART_BG_TILE_VRAM) {
        /* The wall tiles, and from the right array: the ROM links them from
           assets/dungeon.pic under the name dungeon_data.asm gives them. */
        wall_tile_source = source;
        wall_tile_dma++;
        wall_tile_bytes = size;
    }
    vram_writes++;
}

void dmaCopyCGram(const u8 *source, u16 target, u16 size) {
    u16 i;
    /* CGRAM is 512 bytes of 16-bit colors; the address names an entry. */
    if ((u32)target * 2 + size > sizeof(cgram)) {
        for (i = 0; i < size / 2; i++) {
            cgram[255] = ((const u16 *)source)[i];
        }
    }
    else {
        for (i = 0; i < size / 2; i++) {
            cgram[target + i] = ((const u16 *)source)[i];
        }
    }
    if (target == ART_BG_PAL_CGRAM) {
        wall_pal_dma++;
        wall_pal_bytes = size;
    }
    vram_writes++;
}

void setPalette(const u8 *source, u16 index, u16 length) {
    (void)source;
    (void)index;
    (void)length;
    vram_writes++;
}

int mock_sprite_visible(int id) {
    return id < SPRITES ? spr_visible[id] : 0;
}

int mock_sprite_tile(int id) {
    return id < SPRITES ? spr_tile[id] : -1;
}

int mock_sprite_hflip(int id) {
    return id < SPRITES ? spr_hflip[id] : -1;
}

int mock_sprite_vflip(int id) {
    return id < SPRITES ? spr_vflip[id] : -1;
}

int mock_sprite_palette(int id) {
    return id < SPRITES ? spr_pal[id] : -1;
}

int mock_sprite_x(int id) {
    return id < SPRITES ? spr_x[id] : -1;
}

int mock_sprite_y(int id) {
    return id < SPRITES ? spr_y[id] : -1;
}

int mock_sprite_writes(void) {
    return spr_writes;
}

int mock_oam_id_misaligned(void) {
    return oam_id_misaligned;
}

int mock_vram_writes(void) {
    return vram_writes;
}

const char *mock_line(u16 y) {
    static char line[33];
    u16 x;
    u16 len = 0;

    for (x = 0; x < 32; x++) {
        u8 tile = scr_txt_font_map[y * MAP_ROW + x * 2];
        /* A wall cell shows stone, not a letter: the wall is what the text is
           printed on, so it is blank as far as the words on screen go. */
        line[x] = tile < PRINTABLE_GLYPHS ? (char)(tile + FIRST_GLYPH) : ' ';
        if (line[x] != ' ') {
            len = (u16)(x + 1);
        }
    }
    line[len] = 0;
    return line;
}

int mock_line_start(u16 y) {
    u16 x;
    for (x = 0; x < 32; x++) {
        if (scr_txt_font_map[y * MAP_ROW + x * 2] < PRINTABLE_GLYPHS) {
            return (int)x;
        }
    }
    return -1;
}

int mock_screen_contains(const char *text) {
    u16 y;
    for (y = 0; y < 32; y++) {
        if (strstr(mock_line(y), text) != 0) {
            return 1;
        }
    }
    return 0;
}

int mock_bg_scroll_x(void) {
    return mock_bg_x;
}

int mock_bg_scroll_y(void) {
    return mock_bg_y;
}

int mock_bg_scroll_calls(void) {
    return mock_bg_calls;
}

int mock_cgram(u8 entry) {
    return cgram[entry];
}

int mock_palette_calls(void) {
    return mock_palette_writes;
}

int mock_flush_count(void) {
    return flushes;
}

int mock_vram_byte(u32 addr) {
    return addr < VRAM_BYTES ? vram[addr] : 0;
}

int mock_wall_tile_uploads(void) {
    return wall_tile_dma;
}

int mock_wall_tile_bytes(void) {
    return (int)wall_tile_bytes;
}

const u8 *mock_wall_tile_source(void) {
    return wall_tile_source;
}

int mock_wall_pal_uploads(void) {
    return wall_pal_dma;
}

int mock_wall_pal_bytes(void) {
    return wall_pal_bytes;
}
