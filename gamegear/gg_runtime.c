
/* gg_runtime.c - the VDP, the pads and the PSG, as the cartridge runs them.

   Every function here is a shim entry point from `gg_shim.h`, and the host suite's mock
   (`test/mock/gg_runtime.c`) implements the same declarations with a recorder. The screens never
   see this file: they see the shim, and that is what makes a frame's output assertable on a host.

   The two rules the hardware imposes on a frame:

   - A write to the data port is a byte at the address the control port was set to, and the address
     increments. There is no queue and no window: the VDP is fetching its own RAM to draw the
     picture, and the picture the emulator shows is that RAM when the beam passes. So the port
     updates inside the vblank, and the probe **measures** that it fitted - the scanline it entered
     on and the scanline the last byte left on - rather than trusting that 1 792 bytes fit in 70
     lines. They do not all fit at once, which is why a full repaint streams a row at a time.
   - The pads are live: `joypad_read()` reads `$DC`, and **START is on port `$00` bit 7**, not on
     `$DC`. A port that reads only `$DC` has a title screen nobody can leave.
*/

#include "gg_hardware.h"
#include "gg_runtime.h"

/* ── the VDP's two primitives ───────────────────────────────────────────────────────────── */

void gg_vdp_set_addr(uint16_t addr, uint8_t prefix) {
    PORT_VDP_CTRL = (uint8_t)(addr & 0xFFu);
    PORT_VDP_CTRL = (uint8_t)((addr >> 8) & 0x3Fu) | prefix;
}

void gg_vdp_write_reg(uint8_t reg, uint8_t value) {
    PORT_VDP_CTRL = value;
    PORT_VDP_CTRL = VDP_REG_WRITE | reg;
}

/* ── bringing the display up ────────────────────────────────────────────────────────────── */

void display_init(void) {
    /* Mode 4, the name table at $3800, the sprite attribute table split $3F00/$3F80, no scroll, no
       line interrupt, picture off. **R4 = R6 = 0x00**: both pattern tables at $0000, one bank of 256
       tiles shared by the background and the sprites, which is where `vdp_write_tiles` puts them. The
       scaffold's 0xFF values select $4000 for the background and $2000 for the sprites, and a bank
       uploaded to $2000 is then drawn by neither plane - measured, the picture was 100 % one colour
       with the map, the tiles and CRAM all reading back correct. gg_hardware.h keeps the account. */
    gg_vdp_write_reg(VDP_R_MODE, 0x36u);
    gg_vdp_write_reg(VDP_R_DISPLAY, VDP_R1_DISPLAY_OFF);
    gg_vdp_write_reg(VDP_R_NAME_TABLE, 0xFFu);
    gg_vdp_write_reg(3, 0xFFu);
    gg_vdp_write_reg(VDP_R_BG_TILES, 0x00u);
    gg_vdp_write_reg(VDP_R_SPRITE_ATTR, 0xFFu);
    gg_vdp_write_reg(VDP_R_SPRITE_TILES, 0x00u);
    gg_vdp_write_reg(VDP_R_BORDER, 0x00u);
    gg_vdp_write_reg(VDP_R_SCROLL_X, 0x00u);
    gg_vdp_write_reg(VDP_R_SCROLL_Y, 0x00u);
    gg_vdp_write_reg(VDP_R_LINE_IRQ, 0xFFu);
}

void display_on(void) {
    gg_vdp_write_reg(VDP_R_DISPLAY, VDP_R1_DISPLAY_ON);
}

void vdp_load_palette(const uint8_t *palette) {
    uint8_t i;
    gg_vdp_set_addr(0u, VDP_CRAM_WRITE);
    for (i = 0; i < CRAM_BYTES; i++) {
        PORT_VDP_DATA = palette[i];
    }
}

void vdp_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n) {
    uint16_t i;
    gg_vdp_set_addr((uint16_t)(VDP_TILE_BANK + (uint16_t)first_tile * TILE_BYTES), VDP_VRAM_WRITE);
    for (i = 0; i < n; i++) {
        PORT_VDP_DATA = data[i];
    }
}

void vdp_write_map_row(uint8_t row, const uint8_t *bytes) {
    uint8_t i;
    gg_vdp_set_addr((uint16_t)(VDP_NAME_TABLE + (uint16_t)row * 64u), VDP_VRAM_WRITE);
    for (i = 0; i < 64u; i++) {
        PORT_VDP_DATA = bytes[i];
    }
}

void vdp_upload_sat(const uint8_t *staged) {
    /* The whole table, in the two runs the VDP reads: vdp_upload_sat_slots is the same copy over a
       range, and gg_hardware.h keeps the account of the inspection that settled the order. */
    vdp_upload_sat_slots(staged, 0u, SPRITE_SLOTS);
}

void vdp_upload_sat_slots(const uint8_t *staged, uint8_t first, uint8_t count) {
    uint8_t i;
    /* Two runs, in the order and at the strides the VDP reads them: the **Y bytes at $3F00**, stride
       1, then the **(X, tile) pairs at $3F80**, stride 2. The staged table is laid out the same way -
       [slot] = Y, [0x80 + slot*2] = X, [0x80 + slot*2 + 1] = tile - so each run is a contiguous copy
       with no staging buffer, and the staged bytes are the hardware's bytes. A range costs `count` +
       `count * 2` writes: the port's four slots are 12, where the whole table is 192. */
    if (first >= SPRITE_SLOTS) {
        return;
    }
    if ((uint8_t)(first + count) > SPRITE_SLOTS) {
        count = (uint8_t)(SPRITE_SLOTS - first);
    }
    gg_vdp_set_addr((uint16_t)(VDP_SPRITE_Y + first), VDP_VRAM_WRITE);
    for (i = 0; i < count; i++) {
        PORT_VDP_DATA = staged[first + i];
    }
    gg_vdp_set_addr((uint16_t)(VDP_SPRITE_XT + (uint16_t)first * 2u), VDP_VRAM_WRITE);
    for (i = 0; i < (uint8_t)(count * 2u); i++) {
        PORT_VDP_DATA = staged[0x80u + (uint16_t)first * 2u + i];
    }
}

/* ── the frame boundary ─────────────────────────────────────────────────────────────────── */

/* What the boundary costs, since boot: the calls, the polls they spent, the last and the worst
   one, and the status byte the flag path would have read. A frame loop that keeps time shows
   `spins / waits` near the polls in a frame (about 5 000: a poll is ~12 cycles, a frame 59 736)
   and `spin_last` never at the bound.

   The names carry a `vb_` prefix and the probe's fields do not, and that is not style. The cartridge
   build compiles every C source as **one translation unit** (romdev concatenates them into a single
   `main.c`), where a file-scope `static uint16_t vblank_waits` and the probe's member
   `p->vblank_waits` are two spellings SDCC refuses to tell apart: `'_vblank_waits' not a
   structure/union member`, five times, on lines of ui.c that are correct C. A name that is unique
   across the sources is what the amalgamated build asks for. */
static uint16_t vb_waits;
static uint16_t vb_spins;
static uint16_t vb_spin_last;
static uint16_t vb_spin_max;
static uint8_t vb_status;

uint8_t wait_vblank(void) {
    /* The frame boundary, off the V-counter. See gg_hardware.h for the measurement that put the
       port here and not on the status flag: on a Game Gear image the core does not raise bit 7 of
       $BF, and a poll on it parks the CPU. The counters below are published by the probe, so the
       cadence is something the emulator gate reads rather than something this comment claims.

       Two stages, because a single "wait for the blanking" test would return immediately on the
       frame the port is already inside - the flush runs in the blanking, so the wait has to see
       the beam go back into the picture first. Bounded, because a hardware counter that stops
       counting has to leave the game running and saying so. */
    uint8_t l = PORT_V_COUNTER;
    uint16_t spins = 0u;
    vb_status = PORT_VDP_CTRL; /* the byte the flag path would have polled, kept as evidence */
    while (l >= VISIBLE_LINES && spins < VBLANK_SPIN_MAX) {
        l = PORT_V_COUNTER; /* leave the blanking: the frame the port woke in is over */
        spins++;
    }
    while (l < VISIBLE_LINES && spins < VBLANK_SPIN_MAX) {
        l = PORT_V_COUNTER; /* the next blanking begins at line 192 */
        spins++;
    }
    vb_waits++;
    vb_spins = (uint16_t)(vb_spins + spins);
    vb_spin_last = spins;
    if (spins > vb_spin_max) {
        vb_spin_max = spins;
    }
    return PORT_V_COUNTER;
}

uint8_t gg_scanline(void) {
    return PORT_V_COUNTER;
}

uint8_t gg_cycle(void) {
    return (uint8_t)(PORT_H_COUNTER & 0xFFu);
}

uint16_t gg_vblank_waits(void) { return vb_waits; }
uint16_t gg_vblank_spins(void) { return vb_spins; }
uint16_t gg_vblank_spin_last(void) { return vb_spin_last; }
uint16_t gg_vblank_spin_max(void) { return vb_spin_max; }
uint8_t gg_vblank_status(void) { return vb_status; }

/* ── the pads ───────────────────────────────────────────────────────────────────────────── */

uint8_t joypad_read(void) {
    uint8_t a = (uint8_t)~PORT_JOY_A;      /* UP DOWN LEFT RIGHT B1 B2, active low */
    uint8_t start = (uint8_t)~PORT_GG_INPUT; /* Game Gear: START is here, not on $DC */
    return (uint8_t)((a & 0x3Fu) | (start & 0x80u));
}

/* ── the linker's own answer ───────────────────────────────────────────────────────────────── */

/* The layout's claim is that every pinned page is above the linker's data. Only `sdld` knows where
   its data is, and it publishes that as the section symbols `s__DATA` (start) and `l__DATA`
   (length) - the same pair `gg_crt0.s` declares `.globl` and zeroes `_DATA` with.

   In assembly a section symbol's *value* is what an immediate load takes, which is the fact this
   routine depends on: `ld hl, #s__DATA` loads the address, and the C side gets it as a plain 16-bit
   global. A C declaration cannot spell it: SDCC prefixes every C identifier with `_`, so a C
   `extern uint16_t s__DATA` asks the link for `_s__DATA` and reads the **contents** at that address,
   which is a byte of the program, not the address. Hence the naked function and the `__asm` block:
   nothing is passed, so there is no calling convention to agree on, and the pair is copied out once,
   at boot, before the probe is filled. `gg_crt0.s` uses the same two immediates to clear `_DATA`, so
   the syntax is not in doubt - the scaffold's own boot code is the proof.

   The globals are file-scope and not `static` for the sibling port's reason: the assembler gives a
   `static` a mangled name, and an `__asm` block has to name them. */
uint16_t gg_data_start;
uint16_t gg_data_len;

#ifdef __SDCC
void gg_linkinfo_init(void) __naked
{
    __asm
    ; NOTE: every line of a __asm block goes through the C preprocessor, so an apostrophe in one of
    ; these comments is a character constant and the build dies on it. No apostrophes below.
    ;
    ; A naked function has no prologue, so the registers are handled by hand: BC and HL are used and
    ; nothing else is touched. The two symbols the link owns are declared so the assembler emits the
    ; relocations for them.
        .globl  s__DATA
        .globl  l__DATA
        ld      hl, #s__DATA
        ld      (_gg_data_start), hl
        ld      bc, #l__DATA
        ld      (_gg_data_len), bc
        ret
    __endasm;
}
#endif

/* ── the PSG ────────────────────────────────────────────────────────────────────────────── */

/* The SN76489, written through port $7F: a latch byte, then a 7-bit value. A tone is a period,
   and the effects are period sweeps - down for a hit, up for a heal, a noise burst for a card
   turning. Silence is the volume latch at maximum attenuation (0x0F). No music: a tune is a
   sequence driver, and it is listed as a deliberate omission. */
#define PSG_VOLUME(ch) (uint8_t)(0x90u | ((ch) << 5))
#define PSG_SILENCE 0x0Fu
#define PSG_LOUD 0x00u

typedef struct {
    uint8_t frames; /* how long the effect lasts */
    uint8_t tone[3]; /* the period, 7 bits at a time, high byte first */
    uint8_t noise; /* 0xFF: use the noise generator instead of a tone */
    uint8_t step; /* period change per frame, in the low byte */
} sfx_spec_t;

static const sfx_spec_t sfx_specs[7] = {
    /* 0: the slot's silence */
    {0u, {0u, 0u, 0u}, 0u, 0u},
    /* 1 SFX_ENGAGE: a hard low thud, the noise generator */
    {12u, {0u, 0u, 40u}, 0xFFu, 0u},
    /* 2 SFX_AVOID: a short descending blip */
    {10u, {0u, 2u, 0u}, 0u, 8u},
    /* 3 SFX_COMPLETE: ascending, the room cleared */
    {24u, {0u, 1u, 0u}, 0u, 0x20u},
    /* 4 SFX_WIN: a long rising chord */
    {48u, {0u, 0u, 80u}, 0u, 0x10u},
    /* 5 SFX_LOSE: a long falling one */
    {48u, {0u, 3u, 0u}, 0u, 0x08u},
    /* 6 SFX_MOVE: a tick, two frames */
    {2u, {0u, 0u, 0x20u}, 0u, 0u},
};

static uint8_t sfx_effect;
static uint8_t sfx_left;
static uint8_t sfx_tone_low;

void gg_psg_stereo(void) {
    PORT_GG_PSG = PSG_STEREO_BOTH;
}

void sfx_play(uint8_t effect) {
    const sfx_spec_t *spec;
    if (effect == 0u || effect > 6u) {
        return;
    }
    spec = &sfx_specs[effect];
    sfx_effect = effect;
    sfx_left = spec->frames;
    sfx_tone_low = spec->tone[2];
}

uint8_t sfx_remaining(void) {
    return sfx_left;
}

void sfx_tick(void) {
    const sfx_spec_t *spec;
    if (sfx_left == 0u) {
        return;
    }
    spec = &sfx_specs[sfx_effect];
    if (spec->noise != 0u) {
        PORT_H_COUNTER = 0xE0u | (uint8_t)(sfx_left & 0x0Fu); /* noise: period + feedback */
    } else {
        PORT_H_COUNTER = PSG_LATCH_TONE(0u);
        PORT_H_COUNTER = spec->tone[1];
        PORT_H_COUNTER = PSG_LATCH_TONE(0u);
        PORT_H_COUNTER = sfx_tone_low;
    }
    PORT_H_COUNTER = PSG_VOLUME(0u) | (uint8_t)(6u + (sfx_left & 0x03u));
    sfx_tone_low = (uint8_t)(sfx_tone_low + spec->step);
    sfx_left--;
    if (sfx_left == 0u) {
        PORT_H_COUNTER = PSG_VOLUME(0u) | PSG_SILENCE;
    }
}
