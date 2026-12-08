/* ui.c - the cartridge: the state's fixed address, the shim the screens call, the frame loop.

   Everything that can be tested on a host is in play.c (what a button does) and screen.c (what
   the state looks like); this file is the rest, and it is all silicon: the LCD, the joypad
   register, the OAM DMA, the APU, and where the state lives in WRAM.

   Three facts shape it:

   - **The state is at a fixed address**, $C1A0. The runtime pins its OAM shadow at $C100, and
     OAM DMA copies 160 bytes from the source's page, so it reads $C100..$C19F. The game state
     goes above that and the static assertion below is the proof: on this platform a state that
     moves under the DMA is silent corruption, not a link error. It also gives a debugger and a
     scripted playthrough an address to read the rules out of - the Game Boy answer to the SNES
     port's fixed RAM.
   - **VRAM is writable in vblank, or with the LCD off.** Every write goes through the shim, from
     screen_flush(). The 4 KB tile pool is uploaded once at boot with the LCD off, which is the
     only transfer of its size and is not inside a frame.
   - **The pad is multiplexed and active low.** joypad_read() does the two-row read; the edge
     detection that makes a held button fire once is in play.c, where the suite can reach it.
*/

#include "src/ui/gb/ui.h"

#include "assets/art.h"
#include "gb_hardware.h"
#include "gb_runtime.h"
#include "src/ui/gb/gb_shim.h"
#include "src/ui/gb/play.h"
#include "src/ui/gb/screen.h"

/* The prefix form, which is how the runtime pins its own absolute array
 * (GB_AT(OAM_SHADOW_RAM) in gb_runtime.c). SDCC's parser wants the annotation before the
 * declaration on a definition; the suffix form is a syntax error here. The layout header's
 * static asserts are what keep this page clear of the map and the OAM shadow. */
GB_AT(GAME_RAM) game_state_t game;

/* ── the shim, over the runtime ────────────────────────────────────────────────────── */

void ui_oam_dma_flush(void)
{
    const uint8_t *staged = screen_oam();
    uint8_t i;
    /* RAM to RAM, at any time. The DMA is the part that wants vblank, and its source is the
       runtime's page-aligned shadow, which is what makes the transfer's page byte correct. */
    for (i = 0; i < 160u; i++) {
        shadow_oam[i] = staged[i];
    }
    oam_dma_copy(shadow_oam);
}

#define VRAM_TILE_BLOCK 0x8000u /* LCDC bit 4 set: tiles 0..255, the block the sprites share */
#define VRAM_MAP_BASE 0x9C00u   /* LCDC bit 3 set: the 32x32 map the BG scans */

void vram_write_map_row(uint8_t row, const uint8_t *tiles)
{
    memcpy_vram((void *)(uint16_t)(VRAM_MAP_BASE + (uint16_t)row * GB_MAP_COLS), tiles, GB_COLS);
}

void vram_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n)
{
    memcpy_vram((void *)(uint16_t)(VRAM_TILE_BLOCK + first_tile * 16u), data, n);
}

/* The LCDC byte the shim's writes have to agree with, bit by bit:
     bit 0  BG on            bit 1  sprites on     bit 2  8x8 sprites (0)
     bit 3  BG map at $9C00  bit 4  tile data at $8000, indexed 0..255 unsigned
     bit 7  LCD on
   The tile-data bit is what lets one 256 tile pool serve the map and the cursor: sprites reach
   0..127 of the same array, so assets/art.h keeps every sprite tile below 128. Both addresses
   are the ones vram_write_* writes to, and the pair is stated once, here: a mismatch is the
   platform's silent failure, a screen drawn into memory the PPU never reads. */
#define LCDC_ON 0x9bu
#define LCDC_OFF 0x00u

void display_init(uint8_t bgp, uint8_t obp0)
{
    LCDC = LCDC_OFF; /* the tile pool goes in with the LCD off: VRAM is free then */
    BGP = bgp;
    OBP0 = obp0;
    OBP1 = obp0;
    SCX = 0;
    SCY = 0;
    oam_clear();
    oam_dma_init_hram();
    enable_vblank_irq();
    sound_init();
}

void display_on(void)
{
    LCDC = LCDC_ON;
}

void sfx_play(uint8_t effect)
{
    /* The 4-channel APU, fire and forget: one note per event, on channel 2, the plain square, so
       nothing sweeps the pitch out from under the effect. No music - a deliberate omission,
       recorded in the README. */
    switch (effect) {
        case SFX_ENGAGE:
            sound_play_tone(2, 1923, 6);
            break;
        case SFX_AVOID:
            sound_play_tone(2, 1750, 4);
            break;
        case SFX_COMPLETE:
            sound_play_tone(2, 1798, 10);
            break;
        case SFX_WIN:
            sound_play_tone(2, 1546, 24);
            break;
        case SFX_LOSE:
            sound_play_noise(24);
            break;
        case SFX_MOVE:
            sound_play_tone(2, 2041, 2);
            break;
        default:
            break;
    }
}

/* ── the loop ──────────────────────────────────────────────────────────────────────── */

void ui_run(void)
{
    play_boot(&game);
    for (;;) {
        play_pad(joypad_read());
        play_frame();
    }
}
