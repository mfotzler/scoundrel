/* gb_shim.h - the hardware the screens touch, and nothing else.

   The UI is written against this header, not against gb_runtime.h. That is what makes the
   screens testable on a host: `gb/test/mock/gb_runtime.c` implements these declarations with a
   recorder (the tile map, the OAM shadow, the VRAM transfers, the joypad, the sounds), so
   `test_ui.c` asserts on a frame's real output without a Game Boy. The cart side defines them in
   `ui.c`, next to main(), over the runtime's helpers.

   Two rules live here because every caller needs them:

   - **Nothing writes VRAM outside vblank.** The shim's VRAM entry points are only called from
     `screen_flush()`, which is inside a vblank. The recorder counts the bytes so a frame that
     redraws while the state is idle fails a test.
   - **The OAM DMA goes first.** The transfer halts the CPU for ~160 cycles, and it takes only
     the source's address page, so it is issued from the port's page-aligned `staged_oam` at $D000
     (gb_layout.h) before any tile byte is written - and not from the runtime's shadow at $C100,
     whose page the linker's .bss is allocated across.
*/

#ifndef GB_UI_GB_SHIM_H
#define GB_UI_GB_SHIM_H

#include <stdint.h>

/* The joypad, packed as gb_runtime.h has it: bits 0..3 = A B Select Start, 4..7 = Right Left
 * Up Down, set when pressed. */
#define GB_PAD_A      0x01u
#define GB_PAD_B      0x02u
#define GB_PAD_SELECT 0x04u
#define GB_PAD_START  0x08u
#define GB_PAD_RIGHT  0x10u
#define GB_PAD_LEFT   0x20u
#define GB_PAD_UP     0x40u
#define GB_PAD_DOWN   0x80u

uint8_t joypad_read(void);

/* Sleep until the next vblank (the runtime arms the vblank IRQ, so this is a HALT). */
void wait_vblank(void);

/* LY, the scanline the PPU is on. 144..159 is blanking: the only window in which the PPU is not
 * reading VRAM, and so the only window in which a write to VRAM is honoured. The screens read it
 * across a map upload, and the layout probe carries the pair, because a write that lands outside
 * it is dropped by the hardware and leaves no other trace. */
uint8_t gb_scanline(void);

/* STAT bits 1..0: 0 = hblank, 1 = vblank, 2 = the PPU finding pixels, 3 = the PPU transferring
 * them. VRAM writes are honoured in 0 and 1 only, and an OAM DMA is legal in 0 and 1 only, so this
 * is the register that says whether a transfer landed. */
uint8_t gb_ppu_mode(void);

/* DMA the 160-byte OAM shadow to $FE00, from the page-aligned buffer the runtime owns. */
void ui_oam_dma_flush(void);

/* One row of the visible tile map (20 tiles) into the BG map at $9C00. Vblank only. */
void vram_write_map_row(uint8_t row, const uint8_t *tiles);

/* `n` bytes of tile data into the $8000 block, starting at tile `first_tile`. Only used at boot,
 * with the LCD off, for the whole 4 KB pool - a mid-frame tile write is what flickers. */
void vram_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n);

/* Set the palettes, the scroll, the LCDC bits, the OAM stub and the APU, **leaving the LCD off**.
 * The tile pool goes in while it is off, because VRAM is readable only in vblank and in hblank,
 * and a 4 KB transfer is neither. Call it first. */
void display_init(uint8_t bgp, uint8_t obp0);

/* Turn the LCD on, once the pool is in. The LCDC bits display_init set name the tile block and
 * the map the shim writes to, so the pair is stated once, in ui.c. */
void display_on(void);

/* A sound effect: one of the SFX_* values. No music - recorded as a deliberate omission. */
#define SFX_ENGAGE    1u
#define SFX_AVOID     2u
#define SFX_COMPLETE  3u
#define SFX_WIN       4u
#define SFX_LOSE      5u
#define SFX_MOVE      6u
void sfx_play(uint8_t effect);

#endif /* GB_UI_GB_SHIM_H */
