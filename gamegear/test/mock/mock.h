/* mock.h - the recorder the UI suite reads.

   `gamegear/test/mock/gg_runtime.c` implements the shim (`src/ui/gg/gg_shim.h`) in C: a name table,
   a tile bank, a CRAM, a sprite attribute table, a joypad byte, a vblank counter, a PSG. The screens
   cannot tell the difference, which is the point: `test_ui.c` drives the same screen.c and play.c
   the cartridge runs and asserts on tile numbers, sprite bytes, transferred byte counts and sounds.

   The recorder keeps a real name table, in the VDP's layout - 32 columns, 28 rows, **two bytes a
   cell** - because that is what the shim's entry point receives: a row of 64 bytes. A test that
   wants a cell asks through `mock_map_line()` (text) or indexes the table at
   `(row + 3) * 64 + (col + 6) * 2`, which is the Game Gear's centred window inside the 256x192
   framebuffer.
*/

#ifndef GG_TEST_MOCK_H
#define GG_TEST_MOCK_H

#include <stdint.h>

#include "src/ui/gg/screen.h"

void mock_reset(void);

/* the player */
void mock_set_pad(uint8_t pressed);

/* what the hardware got */
uint8_t mock_joypad(void);
uint16_t mock_vblanks(void);
uint16_t mock_sat_flushes(void); /* sprite uploads: the frame-rate proof */
uint16_t mock_sat_bytes(void);   /* port writes they cost: 192 for the whole table, 3 a slot */
uint16_t mock_map_bytes(void);   /* name-table bytes written by the last flush: 0 when idle */
uint16_t mock_map_total(void);   /* all name-table bytes since boot */
uint16_t mock_tile_bytes(void);  /* tile-data bytes uploaded (boot: 8 192) */
uint16_t mock_palette_bytes(void);
uint8_t mock_sfx_last(void);
uint16_t mock_sfx_count(void);
uint8_t mock_display_on(void);

/* the screens, as VRAM holds them */
const uint8_t *mock_vram_map(void);   /* 32x28 cells, two bytes each: what the VDP scans */
const uint8_t *mock_vram_tiles(void); /* the 8 KB bank, 256 tiles of 32 bytes */
const uint8_t *mock_cram(void);       /* the 64-byte palette, in the loader's packing */
const uint8_t *mock_sat(void);        /* the SAT as the upload left it: 64 Y bytes, then 64 (X, tile) pairs */

/* A visible row decoded back to text: a glyph tile is its character, a tile that is not a glyph is
 * '.'. The suite pins wording with it. */
const char *mock_map_line(uint8_t row);

#endif /* GG_TEST_MOCK_H */
