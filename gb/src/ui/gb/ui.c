/* ui.c - the cartridge: the state's fixed address, the shim the screens call, the frame loop.

   Everything that can be tested on a host is in play.c (what a button does) and screen.c (what
   the state looks like); this file is the rest, and it is all silicon: the LCD, the joypad
   register, the OAM DMA, the APU, and where the state lives in WRAM.

   Three facts shape it:

   - **The state, the staged map and the layout probe are at fixed addresses** (GAME_RAM, MAP_RAM,
     PROBE_RAM: gb_layout.h is the contract, and the pages are above the linker's data, which the
     crt0 clears). On this platform a pinned array whose placement the compiler ignored, or a page
     that lands inside the .bss, is silent corruption and not a link error - both happened here, and
     gb_layout.h records what each looked like. Fixed addresses are also what a scripted
     playthrough reads the rules out of: the Game Boy answer to the SNES port's fixed RAM.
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

/* Annotated on the definition **and** on ui.h's `extern`, with the same address on both - the
 * pattern gb_runtime.c uses for `shadow_oam` (`__at (0xC100) uint8_t shadow_oam[160];` against
 * `extern __at (0xC100) uint8_t shadow_oam[160];`). SDCC's own words when the two halves disagree
 * are an error, "extern definition for `X` mismatches with declaration", which is the good outcome:
 * the shape is checked by the compiler, and the probe's `game_addr` is the second pair of eyes. */
GB_AT(GAME_RAM) game_state_t game;

/* The layout report, pinned where the emulator checks read it. The offsets come off the state the
   game is played through - the subtraction `offsetof` is defined with - and the sizes are the
   compiler's, so the page states what this build's layout **is**, and a check that reads a field at
   an offset the probe disagrees with fails out loud. That is the only way to know on this target:
   SDCC rejects `offsetof` and an address-of expression in a `_Static_assert`, so the layout cannot
   be asserted at compile time, and a check reading the wrong byte reads a plausible number.

   Annotated here, and on ui.h's `extern`, with the same address: the `shadow_oam` pattern. */
GB_AT(PROBE_RAM) layout_probe_t probe;

/* The frame's sprite bytes, on a page of their own, page aligned for the DMA's page latch. See
   gb_layout.h for why the runtime's $C100 shadow is not the source. */
GB_AT(OAM_SRC_RAM) uint8_t oam_src[OAM_SRC_BYTES];

static uint16_t field_offset(const uint8_t *field)
{
    return (uint16_t)(field - (const uint8_t *)&game);
}

void ui_probe_report(void)
{
    if (probe.magic != PROBE_MAGIC) {
        probe.magic = PROBE_MAGIC;
        probe.state_size = (uint16_t)sizeof(game_state_t);
        probe.status_size = (uint16_t)sizeof(game_status_t);
        /* The offsets, taken off the real state: the same subtraction `offsetof` is defined with,
           spelled on the object, because SDCC's front end will not fold the null-pointer form into a
           `_Static_assert`. The `player.` on the first four is the reason to do it this way at all:
           the player is a nested struct, so a hand-written offset list is exactly the kind of thing
           that is easy to get wrong and impossible to notice. The player is the state's first
           member, so its 16 bytes are the state's first 16 and the offsets come out as 0, 1, 2 and
           15 - which the emulator checks read off the cartridge, where a wrong one fails. The
           arrays pass as themselves (an array's address is its first element, and taking the address
           of the array is a pointer to the array, which is not the type asked for), and the two
           fields that are not bytes - the `enum` status and the 16-bit score - are cast to a byte
           address, which is what an offset is. */
        probe.off[0] = field_offset(&game.player.health);
        probe.off[1] = field_offset(&game.player.weapon_card);
        probe.off[2] = field_offset(game.player.attached);
        probe.off[3] = field_offset(&game.player.attached_count);
        probe.off[4] = field_offset(game.room);
        probe.off[5] = field_offset(&game.room_length);
        probe.off[6] = field_offset(game.deck);
        probe.off[7] = field_offset(&game.deck_length);
        probe.off[8] = field_offset((const uint8_t *)&game.status);
        probe.off[9] = field_offset((const uint8_t *)&game.score);
        probe.off[10] = field_offset(&game.must_complete_room);
        probe.off[11] = field_offset(&game.potion_used_this_room);
        probe.off[12] = field_offset(game.engaged);
        probe.off[13] = field_offset(&game.engaged_count);
        probe.map_ram = MAP_RAM;
        probe.map_bytes = MAP_RAM_BYTES;
        probe.oam_shadow = OAM_SHADOW_RAM;
        probe.oam_src_addr = OAM_SRC_RAM;
        /* The compiler's own answer for where the pinned objects ended up. A placement annotation
           it ignored leaves the object in .bss and nothing in the object file says so; this does. */
        probe.game_addr = (uint16_t)&game;
        probe.probe_addr = (uint16_t)&probe;
        probe.map_addr = (uint16_t)screen_map_tiles;
    }
    probe.frames = play_frames();
}

/* ── the shim, over the runtime ────────────────────────────────────────────────────── */

void ui_oam_dma_flush(void)
{
    const uint8_t *staged = screen_oam();
    uint8_t i;
    /* RAM to RAM, at any time; the DMA itself is the part that wants a vblank. The source is the
       port's own page (gb_layout.h: OAM_SRC_RAM), not the runtime's `shadow_oam`: that one is an
       absolute object at $C100 with SDCC's `.bss` allocated across the page, so copying 160 sprite
       bytes into it writes the frame's sprite table over the linker's variables - which is how the
       screens' "a snapshot exists" flag came back 0 sixty times a second and every frame repainted.
       Page alignment is the DMA's requirement: it latches only the page byte of the source. */
    for (i = 0; i < 160u; i++) {
        oam_src[i] = staged[i];
    }
    oam_dma_copy(oam_src);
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
        /* The loop is frame-synchronized by screen_flush(), which waits for a vblank before it
           touches VRAM or starts an OAM DMA: one pass of this loop is one frame. Adding a second
           wait here is a bug, not a fix - it halves the frame rate and puts the pad read a frame
           behind the drawing. */
        play_pad(joypad_read());
        play_frame();
        ui_probe_report();
    }
}
