/* Mock of the PVSnesLib SDK surface used by the Scoundrel UI.
 * Lets the UI layer compile and run natively on the host so the screens and
 * input mapping get real unit tests, with no emulator involved.
 * Only the pieces ui.c/main.c touch are provided, and they behave like the
 * real library:
 *   - scr_txt_font_map holds two bytes per tile (tile index, attribute),
 *     the font's first glyph is space, so a tile index is ASCII minus 32.
 *   - drawing marks the map dirty; the VBlank handler flushes the whole map
 *     once, so mock_flush_count() counts the VRAM transfers a frame pattern
 *     causes. That is what keeps screen flicker under test.
 */
#ifndef SCOUNDREL_MOCK_SNES_H
#define SCOUNDREL_MOCK_SNES_H

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;

#define BIT(n) (1 << (n))

#define SC_32x32 0
#define BG_MODE1 1

typedef enum KEYPAD_BITS {
    KEY_A = BIT(7),
    KEY_B = BIT(15),
    KEY_SELECT = BIT(13),
    KEY_START = BIT(12),
    KEY_RIGHT = BIT(8),
    KEY_LEFT = BIT(9),
    KEY_DOWN = BIT(10),
    KEY_UP = BIT(11),
    KEY_R = BIT(4),
    KEY_L = BIT(5),
    KEY_X = BIT(6),
    KEY_Y = BIT(14)
} KEYPAD_BITS;

/* Text console map (32x32 tiles) and dirty flag, same symbols the real
   library exposes. */
extern u8 scr_txt_font_map[0x800];
extern u8 scr_txt_dirty;

/* The wall tiles, the symbol the ROM links from assets/dungeon.pic in
   snes/dungeon_data.asm and ui.c uploads from (mock.c's array is that symbol's
   host stand-in). */
extern u8 dungeon_til[];

/* The map's row stride in the map's own units: 32 tiles x 2 bytes per cell. */
#define MAP_ROW 64

/* --- SDK functions used by the UI --- */
void consoleInitDefaultText(u8 palnum);
void bgSetGfxPtr(u8 which, u16 addr);
void bgSetMapPtr(u8 which, u16 addr, u8 size);
void setMode(u8 mode, u8 mode3setting);
void bgSetDisable(u8 which);
void bgSetScroll(u8 which, u16 x, u16 y);
/* The SDK spells this macro (REG_CGADD, then CGRAM_PALETTE twice); the mock
   models the memory the write lands in, so a test can read a color back. */
void setPaletteColor(u8 entry, u16 color);
void setScreenOn(void);
void WaitForVBlank(void);
u16 padsDown(u8 which);
void consoleDrawText(u16 x, u16 y, char *fmt, ...);

/* Sprites: the OAM table the VBlank ISR copies to the PPU for free, so the
   card art costs nothing per frame. */
#define OBJ_SIZE8_L16 0
#define OBJ_LARGE 1
#define OBJ_SMALL 0
#define OBJ_SHOW 0
#define OBJ_HIDE 1

void oamInit(void);
void oamSet(u16 id, u16 xspr, u16 yspr, u8 priority, u8 hflip, u8 vflip, u16 gfxoffset,
            u8 paletteoffset);
void oamSetEx(u16 id, u8 size, u8 hide);
void dmaCopyVram(const u8 *source, u16 target, u32 size);
void dmaCopyCGram(const u8 *source, u16 target, u16 size);
void setPalette(const u8 *source, u16 index, u16 length);

/* --- mock-only controls for tests --- */
void mock_press(u16 pad);
const char *mock_line(u16 y);
int mock_line_start(u16 y);
int mock_screen_contains(const char *text);
int mock_flush_count(void);
int mock_bg_scroll_x(void);
int mock_bg_scroll_y(void);
int mock_bg_scroll_calls(void);
int mock_cgram(u8 entry);
int mock_palette_calls(void);
int mock_sprite_visible(int id);
int mock_sprite_tile(int id);
int mock_sprite_hflip(int id);
int mock_sprite_vflip(int id);
int mock_sprite_palette(int id);
int mock_sprite_x(int id);
int mock_sprite_y(int id);
int mock_sprite_writes(void);
int mock_oam_id_misaligned(void);
int mock_vram_writes(void);
/* The dungeon wall uploads (dmaCopyVram/dmaCopyCGram at ui_init), and the
   memories they wrote: mock_vram_byte reads a VRAM byte, mock_cgram an entry. */
int mock_vram_byte(u32 addr);
int mock_wall_tile_uploads(void);
int mock_wall_tile_bytes(void);
const u8 *mock_wall_tile_source(void);
int mock_wall_pal_uploads(void);
int mock_wall_pal_bytes(void);
/* Fill the mock's wall art (the symbol ui.c uploads from, which the ROM links
   from assets/dungeon.pic) with the generated blob, so the UI's upload moves
   real art and a test can read wall bytes back out of the mock's VRAM. */
void mock_load_wall_art(const u8 *bytes, int size);

#endif
