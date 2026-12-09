/* gg_shim.h - the hardware the screens touch, and nothing else.

   The UI is written against this header, not against gg_hardware.h. That is what makes the
   screens testable on a host: `test/mock/gg_runtime.c` implements these declarations with a
   recorder - the name table's bytes as they leave, the sprite attribute table, the tile and
   palette uploads, the pads, the counters, the sounds - so `test_ui.c` asserts on a frame's real
   output with no z80 toolchain and no emulator. The cart side defines the same names in `ui.c`,
   over the runtime's helpers, and that is the whole boundary.

   Two rules live here because every caller needs them:

   - **The whole update happens inside one vblank.** The shim's VRAM and CRAM entry points are
     called only from `screen_flush()`, which runs after `wait_vblank()`. A data-port write on this
     hardware is not queued and not windowed: the VDP is reading its own RAM to draw, so an update
     that runs past the blanking is a screen the beam catches half-written. The recorder counts the
     bytes and the probe measures the scanlines, and both are asserted.
   - **The sprite table goes first.** 256 bytes in two runs, before the name table's rows: the
     cursor is the thing that has to be in the right place when the frame is shown, and the
     name-table rows are the ones a frame can put back on the dirty list if the blanking runs out.
*/

#ifndef GG_UI_GG_SHIM_H
#define GG_UI_GG_SHIM_H

#include <stdint.h>

/* The pads, packed as gg_hardware.h has them: UP DOWN LEFT RIGHT B1 B2 in bits 0..5 and START in
   bit 7, set when pressed. START is bit 7 because the Game Gear reads it from a port of its own
   ($00), not from $DC - the SNES's Start, the Game Boy's Start, this one's B1 and B2: the game's
   three actions are available on every port with the same meaning. */
#define PAD_UP 0x01u
#define PAD_DOWN 0x02u
#define PAD_LEFT 0x04u
#define PAD_RIGHT 0x08u
#define PAD_B1 0x10u
#define PAD_B2 0x20u
#define PAD_START 0x80u

uint8_t joypad_read(void);

/* Block until the next blanking begins, and return the scanline it began on - the flush's entry
   line, which the probe publishes. The boundary is the **V-counter** at `$7E`, not the status
   register's vblank flag: gg_hardware.h keeps the measurement that settled it, a cartridge parked
   in the flag poll with bit 7 never once set. The wait is bounded, so a counter that stops
   counting leaves the frame loop running and the probe reporting that, not a parked CPU. */
uint8_t wait_vblank(void);

/* What the boundary has cost since boot, for the probe: the calls, the polls they spent in total,
   the last call's polls, the worst call's polls, and the `$BF` byte the flag path would have read.
   `spins / waits` near the polls in a frame (about 5 000: a poll is ~12 cycles, a frame 59 736) is
   a loop that keeps time; `spin_last` sitting at the bound is a V-counter that stopped. */
uint16_t gg_vblank_waits(void);
uint16_t gg_vblank_spins(void);
uint16_t gg_vblank_spin_last(void);
uint16_t gg_vblank_spin_max(void);
uint8_t gg_vblank_status(void);

/* The VDP's counters, read-only: the scanline the beam is on (0..261) and the cycle within it
   (0..227). A data-port write is honoured by the hardware at every scanline, so these are not a
   gate on writes - they are the instrument that says **when** the write happened, which is what
   separates an update that fits the blanking from one the beam overtakes. */
uint8_t gg_scanline(void);
uint8_t gg_cycle(void);

/* Publish the whole staged sprite attribute table: the 64 Y bytes to `$3F00`, then the 64 (X, tile)
   pairs to `$3F80`, the layout the VDP wants. 192 port writes; the source is the port's pinned page
   (`SAT_RAM`), so no staging copy is needed. The boot calls this - with the display off, with the
   tiles - and it is what parks all 64 slots. A frame does not: see the slot form. */
void vdp_upload_sat(const uint8_t *staged);

/* Publish `count` slots starting at `first`, in the same two runs: Y bytes at `$3F00 + first`, the
   (X, tile) pairs at `$3F80 + first * 2`. The port uses four sprite slots in total, so a frame costs
   12 writes this way where the whole table costs 192, and the 60 parked slots do not need refreshing
   - nothing ever moves them. The saving is the frame's blanking, which is the resource the name-table
   rows spend; `ROWS_PER_FLUSH` is where that is settled, by measurement. */
void vdp_upload_sat_slots(const uint8_t *staged, uint8_t first, uint8_t count);

/* One row of the name table - 32 cells, 64 bytes, tile and attribute per cell - into the table at
   `$3800 + row * 64`. Vblank, in the port's own discipline. */
void vdp_write_map_row(uint8_t row, const uint8_t *bytes);

/* `n` bytes of tile data into the tile bank, starting at tile `first_tile`. Used at boot, with
   the display off: the bank is 8 KB, the biggest transfer the port makes, and the VDP is not
   drawing with it then. */
void vdp_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n);

/* The palette: 64 CRAM bytes, 32 entries of 2, in the loader's packing. Entries 0..15 are the
   background's, 16..31 the sprites', entry 16 being the transparency the sprites draw with. */
void vdp_load_palette(const uint8_t *palette);

/* Set the VDP's registers - the name table, both tile banks, the sprite table, no scroll, no line
   interrupt - **leaving the display off**. The tiles and the palette go in while it is off. */
void display_init(void);

/* Turn the display on, once the bank and the palette are in. */
void display_on(void);

/* A sound effect: one of the SFX_* values. No music - recorded as a deliberate omission, as on
   the Game Boy port. */
#define SFX_ENGAGE 1u
#define SFX_AVOID 2u
#define SFX_COMPLETE 3u
#define SFX_WIN 4u
#define SFX_LOSE 5u
#define SFX_MOVE 6u
void sfx_play(uint8_t effect);

#endif /* GG_UI_GG_SHIM_H */
