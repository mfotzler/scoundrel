/* gg_runtime.h - the silicon: the VDP, the pads, the PSG. One file, on the cartridge.

   `gg_shim.h` is what the screens call; this is what answers on real hardware, and
   `test/mock/gg_runtime.c` answers the same declarations with a recorder on the host. Nothing
   here knows the game: no state, no wording, no rules - a register write and a byte.

   The order the frame loop uses is the one the scaffold teaches, and the one the probe measures:

     gg_psg_stereo()      once: both speakers, all channels
     display_init()       once, display off
     vdp_write_tiles()    once: the 8 KB bank
     vdp_load_palette()   once: 64 CRAM bytes
     display_on()         once
     loop:
       wait_vblank()      the flag, not an interrupt: bit 7 of a read from $BF
       sfx_tick()         the PSG, a byte per frame at most
       ...the rules and the drawing, in RAM...
       screen_flush()     the SAT, then the name table's dirty rows
*/

#ifndef GG_RUNTIME_H
#define GG_RUNTIME_H

#include <stdint.h>

#include "src/ui/gg/gg_shim.h"

/* The VDP's two primitives, exposed for the probe: a register write (value first, then
   `0x80 | reg`) and an address set (low byte, then the high 6 with the prefix in the top two). */
void gg_vdp_write_reg(uint8_t reg, uint8_t value);
void gg_vdp_set_addr(uint16_t addr, uint8_t prefix);

/* Route the PSG to both speakers: the Game Gear's own register at port $06. The emulator decodes
   one mono stream, and a channel routed to a speaker nobody asked for is a sound half gone. */
void gg_psg_stereo(void);

/* The PSG's per-frame step: the effect `sfx_play` asked for, written a byte at a time, and
   silence after it. Called from the frame loop, outside the flush, because the PSG port costs one
   cycle and the VRAM writes are the thing that needs the window. */
void sfx_tick(void);

/* The effect's remaining frames, for the probe and the tests: 0 when the PSG is silent. */
uint8_t sfx_remaining(void);

/* ── the linker's own answer, from gg_linkinfo.s ─────────────────────────────────────────────── */
/* `sdld` defines `s__DATA` and `l__DATA` as section symbols, and the assembly module copies the
   pair into two C globals - a section symbol's *value* is what `ld hl, #s__DATA` loads, and asking
   the C side for `extern uint16_t s__DATA` and taking its address would ask for the contents of the
   section start instead. `gg_linkinfo_init()` is called once at boot, before the probe is filled.

   The layout's claim is that every pinned page is above the linker's data, and this is the only
   witness for the linker's half of that, so it is a measurement in the probe, not a comment. */
extern uint16_t gg_data_start;
extern uint16_t gg_data_len;
void gg_linkinfo_init(void);

#endif /* GG_RUNTIME_H */
