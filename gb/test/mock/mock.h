/* mock.h - the recorder the UI suite reads.

   `gb/test/mock/gb_runtime.c` implements the shim (`src/ui/gb/gb_shim.h`) in C: a VRAM tile map, a
   tile block, a joypad byte, a vblank counter, an OAM DMA count, an APU. The screens cannot tell
   the difference, which is the point: `test_ui.c` drives the same screen.c and play.c the
   cartridge runs, and asserts on tiles, sprite bytes, transferred byte counts and sounds.
*/

#ifndef GB_TEST_MOCK_H
#define GB_TEST_MOCK_H

#include <stdint.h>

#include "src/ui/gb/screen.h"

void mock_reset(void);

/* the player */
void mock_set_pad(uint8_t pressed);

/* what the hardware got */
uint8_t mock_joypad(void);
uint16_t mock_vblanks(void);
uint16_t mock_oam_flushes(void);
uint16_t mock_map_bytes(void);        /* map bytes written by the last flush */
uint16_t mock_map_total(void);        /* all map bytes since boot */
uint16_t mock_tile_bytes(void);       /* tile-data bytes uploaded (boot: 4096) */
uint8_t mock_sfx_last(void);
uint16_t mock_sfx_count(void);
uint8_t mock_lcd_on(void);
uint8_t mock_bgp(void);
uint8_t mock_obp0(void);

/* the screens, as VRAM holds them */
const uint8_t *mock_vram_map(void);   /* 32x32, exactly what the PPU scans */
const uint8_t *mock_vram_tiles(void); /* the 4 KB block, tiles 0..255 */
const uint8_t *mock_oam(void);        /* OAM as the DMA left it: 40 sprites, 4 bytes each */

/* A row of the BG map decoded back to text: a glyph tile is its character, a tile that is not a
 * glyph is '.'. The suite pins wording with it. */
const char *mock_map_line(uint8_t row);

#endif /* GB_TEST_MOCK_H */
