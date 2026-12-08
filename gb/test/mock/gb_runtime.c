/* gb_runtime.c - the mock hardware: the shim, implemented by a recorder.

   The screens call the shim and nothing else, so this file is the whole Game Boy as far as they
   are concerned: a 32x32 tile map, a 4 KB tile block, a joypad byte, a vblank counter, an OAM DMA
   count, an APU. It keeps no timing model - the tests assert that a frame's transfers happen at
   all, and in the order the hardware needs, not that they fit inside a vblank window (that is the
   emulator's job, and the ROM gate measures it there).
*/

#include <stdint.h>

#include "src/ui/gb/gb_shim.h"
#include "test/mock/mock.h"

#define MAP_SIZE (GB_MAP_COLS * GB_MAP_ROWS)
#define TILE_BLOCK (256u * 16u)
#define OAM_SIZE 160u

static uint8_t vram_map[GB_MAP_COLS * 32u];
static uint8_t vram_tiles[TILE_BLOCK];
static uint8_t oam_hw[OAM_SIZE]; /* what the last DMA landed in $FE00 */
static uint8_t pad;
static uint16_t vblanks;
static uint16_t oam_flushes;
static uint16_t map_last;
static uint16_t map_total;
static uint16_t tile_total;
static uint8_t sfx_last;
static uint16_t sfx_count;
static uint8_t lcd_on;
static uint8_t bgp_value;
static uint8_t obp_value;
static char line[GB_COLS + 1u];

/* ── the shim ────────────────────────────────────────────────────────────────────── */

uint8_t joypad_read(void) { return pad; }

void wait_vblank(void)
{
    vblanks++;
    map_last = 0; /* the recorder's per-flush byte count starts again with the frame */
}

void ui_oam_dma_flush(void)
{
    const uint8_t *staged = screen_oam();
    uint16_t i;
    for (i = 0; i < OAM_SIZE; i++) {
        oam_hw[i] = staged[i]; /* the DMA: the staged frame, verbatim, into $FE00 */
    }
    oam_flushes++;
}

void vram_write_map_row(uint8_t row, const uint8_t *tiles)
{
    uint8_t col;
    for (col = 0; col < GB_COLS; col++) {
        vram_map[(uint16_t)row * 32u + col] = tiles[col];
    }
    map_last = (uint16_t)(map_last + GB_COLS);
    map_total = (uint16_t)(map_total + GB_COLS);
}

void vram_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n)
{
    uint16_t i;
    for (i = 0; i < n; i++) {
        uint32_t at = (uint32_t)first_tile * 16u + i;
        if (at < TILE_BLOCK) {
            vram_tiles[at] = data[i];
        }
    }
    tile_total = (uint16_t)(tile_total + n);
}

void display_init(uint8_t bgp, uint8_t obp0)
{
    lcd_on = 0;
    bgp_value = bgp;
    obp_value = obp0;
}

void display_on(void) { lcd_on = 1; }

void sfx_play(uint8_t effect)
{
    sfx_last = effect;
    sfx_count++;
}

/* ── the recorder ────────────────────────────────────────────────────────────────── */

void mock_reset(void)
{
    uint16_t i;
    for (i = 0; i < MAP_SIZE; i++) {
        vram_map[i] = 0;
    }
    for (i = 0; i < TILE_BLOCK; i++) {
        vram_tiles[i] = 0;
    }
    for (i = 0; i < OAM_SIZE; i++) {
        oam_hw[i] = 0;
    }
    pad = 0;
    vblanks = 0;
    oam_flushes = 0;
    map_last = 0;
    map_total = 0;
    tile_total = 0;
    sfx_last = 0;
    sfx_count = 0;
    lcd_on = 0;
    bgp_value = 0;
    obp_value = 0;
}

void mock_set_pad(uint8_t pressed) { pad = pressed; }
uint8_t mock_joypad(void) { return pad; }
uint16_t mock_vblanks(void) { return vblanks; }
uint16_t mock_oam_flushes(void) { return oam_flushes; }
uint16_t mock_map_bytes(void) { return map_last; }
uint16_t mock_map_total(void) { return map_total; }
uint16_t mock_tile_bytes(void) { return tile_total; }
uint8_t mock_sfx_last(void) { return sfx_last; }
uint16_t mock_sfx_count(void) { return sfx_count; }
uint8_t mock_lcd_on(void) { return lcd_on; }
uint8_t mock_bgp(void) { return bgp_value; }
uint8_t mock_obp0(void) { return obp_value; }
const uint8_t *mock_vram_map(void) { return vram_map; }
const uint8_t *mock_vram_tiles(void) { return vram_tiles; }
const uint8_t *mock_oam(void) { return oam_hw; }

const char *mock_map_line(uint8_t row)
{
    uint8_t col;
    for (col = 0; col < GB_COLS; col++) {
        uint8_t tile = vram_map[(uint16_t)row * 32u + col];
        line[col] = (tile >= 96u && tile < 192u) ? (char)(tile - 96u + 32u) : '.';
    }
    line[GB_COLS] = 0;
    return line;
}
