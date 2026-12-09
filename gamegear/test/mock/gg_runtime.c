/* gg_runtime.c - the mock hardware: the shim, implemented by a recorder.

   The screens call the shim (`src/ui/gg/gg_shim.h`) and nothing else, so this file is the whole Game
   Gear as far as they are concerned: a 32x28 name table of two-byte cells, an 8 KB tile bank, a
   64-byte CRAM, a sprite attribute table, a joypad byte, a vblank counter, a PSG. It keeps no timing
   model - the tests assert that a frame's transfers happen at all, and in the order the hardware
   needs, not that they fit inside the blanking (that is the emulator's job, and the ROM gate measures
   it there, off the VDP's own counters).

   What it does keep is the VDP's **layout**, because the shim's entry points are written in it: a
   name-table row arrives as 64 contiguous bytes for a 32-column row, the sprite upload arrives as
   one 256-byte staged table and lands in VRAM as two runs, and the tile bank is 32 bytes a tile. A
   mock that stored the map as 20 columns of a cell each would let a stride bug through - and the
   stride is the one thing this port's geometry changes under the screens: the visible window is 20
   columns of a 32-column table, starting at column 6, row 3.
*/

#include <stdint.h>

#include "src/ui/gg/gg_shim.h"
#include "test/mock/mock.h"

#define MAP_BYTES (MAP_COLS * MAP_ROWS * 2u)
#define TILE_BANK (256u * 32u)
#define SAT_BYTES 256u

static uint8_t vram_map[MAP_COLS * MAP_ROWS * 2u];
static uint8_t vram_tiles[TILE_BANK];
static uint8_t cram[CRAM_BYTES];
static uint8_t sat_hw[SAT_BYTES]; /* what the upload landed at $3F00/$3F80 */
static uint8_t pad;
static uint16_t vblanks;
static uint16_t vblank_waits;
static uint16_t sat_flushes;
static uint16_t sat_bytes;
static uint16_t map_last;
static uint16_t map_total;
static uint16_t tile_total;
static uint16_t palette_total;
static uint8_t sfx_last;
static uint16_t sfx_count;
static uint8_t display_on_state;
static char line[VIS_COLS + 1u];

/* ── the shim ─────────────────────────────────────────────────────────────────────────────── */

uint8_t joypad_read(void) { return pad; }

uint8_t wait_vblank(void)
{
    /* One call per frame is the cadence a test asserts; the polls, which are the cartridge's cost of
       keeping time, are a hardware fact the mock has none of. */
    vblanks++;
    vblank_waits++;
    map_last = 0; /* the recorder's per-flush byte count starts again with the frame */
    return 0u; /* no blanking model: the mock is not the instrument that measures the window */
}

uint8_t gg_scanline(void) { return 0u; } /* no timing model, on purpose: see the banner */

uint16_t gg_vblank_waits(void) { return vblank_waits; }
uint16_t gg_vblank_spins(void) { return 0u; }    /* no beam to wait for, so no polls spent */
uint16_t gg_vblank_spin_last(void) { return 0u; }
uint16_t gg_vblank_spin_max(void) { return 0u; }
uint8_t gg_vblank_status(void) { return 0x3Eu; } /* the byte the cartridge measures at $BF */

uint8_t gg_cycle(void) { return 0u; }

void vdp_upload_sat(const uint8_t *staged)
{
    /* The whole table. The mock keeps one 256-byte table in the VDP's layout, so a test indexes it as
       the hardware reads it - sat_hw[slot] is the Y, sat_hw[0x80 + slot*2] the X, sat_hw[0x80 +
       slot*2 + 1] the tile - and the slot form lands at the same addresses. */
    vdp_upload_sat_slots(staged, 0u, SPRITE_SLOTS);
}

void vdp_upload_sat_slots(const uint8_t *staged, uint8_t first, uint8_t count)
{
    uint8_t i;
    /* The same two runs over a range: Y at [slot], the (X, tile) pair at [0x80 + slot*2]. A test reads
       the result through mock_sat(), the whole table as the VDP holds it, so a slot upload lands at
       the address the VDP would have received it at. */
    if (first >= SPRITE_SLOTS) {
        return;
    }
    if ((uint8_t)(first + count) > SPRITE_SLOTS) {
        count = (uint8_t)(SPRITE_SLOTS - first);
    }
    for (i = 0u; i < count; i++) {
        sat_hw[first + i] = staged[first + i];
    }
    for (i = 0u; i < (uint8_t)(count * 2u); i++) {
        sat_hw[0x80u + (uint16_t)first * 2u + i] = staged[0x80u + (uint16_t)first * 2u + i];
    }
    sat_flushes++;
    sat_bytes = (uint16_t)(sat_bytes + (uint16_t)count * 3u);
}

void vdp_write_map_row(uint8_t row, const uint8_t *bytes)
{
    uint8_t i;
    for (i = 0u; i < 64u; i++) {
        vram_map[(uint16_t)row * 64u + i] = bytes[i];
    }
    map_last = (uint16_t)(map_last + 64u);
    map_total = (uint16_t)(map_total + 64u);
}

void vdp_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n)
{
    uint16_t i;
    for (i = 0u; i < n; i++) {
        uint32_t at = (uint32_t)first_tile * TILE_BYTES + i;
        if (at < TILE_BANK) {
            vram_tiles[at] = data[i];
        }
    }
    tile_total = (uint16_t)(tile_total + n);
}

void vdp_load_palette(const uint8_t *palette)
{
    uint8_t i;
    for (i = 0u; i < CRAM_BYTES; i++) {
        cram[i] = palette[i];
    }
    palette_total = (uint16_t)(palette_total + CRAM_BYTES);
}

void display_init(void) { display_on_state = 0u; }

void display_on(void) { display_on_state = 1u; }

void sfx_play(uint8_t effect)
{
    sfx_last = effect;
    sfx_count++;
}

/* ── the recorder ─────────────────────────────────────────────────────────────────────────── */

void mock_reset(void)
{
    uint16_t i;
    for (i = 0u; i < MAP_BYTES; i++) {
        vram_map[i] = 0u;
    }
    for (i = 0u; i < TILE_BANK; i++) {
        vram_tiles[i] = 0u;
    }
    for (i = 0u; i < CRAM_BYTES; i++) {
        cram[i] = 0u;
    }
    for (i = 0u; i < SAT_BYTES; i++) {
        sat_hw[i] = 0u;
    }
    pad = 0u;
    vblanks = 0u;
    vblank_waits = 0u;
    sat_flushes = 0u;
    sat_bytes = 0u;
    map_last = 0u;
    map_total = 0u;
    tile_total = 0u;
    palette_total = 0u;
    sfx_last = 0u;
    sfx_count = 0u;
    display_on_state = 0u;
}

void mock_set_pad(uint8_t pressed) { pad = pressed; }
uint8_t mock_joypad(void) { return pad; }
uint16_t mock_vblanks(void) { return vblanks; }
uint16_t mock_sat_flushes(void) { return sat_flushes; }
uint16_t mock_sat_bytes(void) { return sat_bytes; }
uint16_t mock_map_bytes(void) { return map_last; }
uint16_t mock_map_total(void) { return map_total; }
uint16_t mock_tile_bytes(void) { return tile_total; }
uint16_t mock_palette_bytes(void) { return palette_total; }
uint8_t mock_sfx_last(void) { return sfx_last; }
uint16_t mock_sfx_count(void) { return sfx_count; }
uint8_t mock_display_on(void) { return display_on_state; }
const uint8_t *mock_vram_map(void) { return vram_map; }
const uint8_t *mock_vram_tiles(void) { return vram_tiles; }
const uint8_t *mock_cram(void) { return cram; }
const uint8_t *mock_sat(void) { return sat_hw; }

const char *mock_map_line(uint8_t row)
{
    uint8_t col;
    for (col = 0u; col < VIS_COLS; col++) {
        uint8_t tile = vram_map[(uint16_t)VROW(row) * 64u + (uint16_t)VCOL(col) * 2u];
        /* assets/art.h's glyph map: ASCII 32..127 at tiles 96..191. Spelled as numbers here, on
           purpose, so the decoder is an independent reading of the fact screen.c encodes. */
        line[col] = (tile >= 96u && tile < 192u) ? (char)(tile - 96u + 32u)
                        : '.';
    }
    line[VIS_COLS] = 0;
    return line;
}
