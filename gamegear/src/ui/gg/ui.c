/* ui.c - the cartridge: the state's fixed address, the layout probe, the frame loop.

   Everything that can be tested on a host is in play.c (what a button does) and screen.c (what the
   state looks like); this file is the rest, and it is all silicon: the VDP's bases, the pads, the
   PSG, and where the state and the staged frame live in work RAM. The shim's entry points are all
   in gg_runtime.c, so what is left here is three things: the pinned objects, the report, and the
   loop.

   Three facts shape it, and all three came from the sibling SDCC port, in the same order:

   - **A plain cross-translation-unit data global is not resolved by that link.** The state is
     pinned on both halves (this definition and ui.h's `extern`), and every use site outside this
     file is the pinned constant cast to a pointer, because in a module that only declares an `__at`
     symbol the expression `&symbol` folds to a literal zero. `probe.game_addr`, `probe.state_ptr`
     and `probe.state_boot_match` are the three answers the emulator reads.
   - **A pinned page is not cleared by the crt0.** The absolute segment is not `_DATA`, so at power-up
     every byte of it is the RAM's fill - measured as `0xFF` - and the counters the frame loop
     *increments* accumulate from the fill. So `probe_clear()` runs first, and the program owns every
     byte it reads back.
   - **The layout is a measurement, not a comment.** SDCC packs a struct where a host compiler pads
     it, so the offsets are taken off the real state, the probe's own field offsets are taken off the
     real probe, and the linker's `_DATA` extent comes from `gg_linkinfo.s`, which asks `sdld`. Every
     check the emulator runs reads the page **through** `probe.off_probe`, so a table that goes stale
     fails out loud instead of printing a plausible number.
*/

#include "src/ui/gg/ui.h"
#include "src/ui/gg/calltest.h"

#include "assets/art.h"
#include "gg_hardware.h"
#include "gg_runtime.h"
#include "src/ui/gg/gg_shim.h"
#include "src/ui/gg/play.h"
#include "src/ui/gg/screen.h"
/* The state and the layout report are the pages gg_layout.h names: on the cartridge `game` is
   `*(game_state_t *)0xDB00` and `probe` is `*(layout_probe_t *)0xD100`, so the definitions below are
   compiled only for a host build, where a page is an object the compiler places. The emulator reads
   the pages at those numbers, and `probe.game_addr` and `probe.map_addr` report what the code
   computes, which is how the gate knows the numbers in the source are the numbers in the cartridge. */
#ifndef __SDCC
game_state_t game; /* the host build's state; on the cartridge `game` is the page at STATE_RAM */
#endif

/* The layout report, pinned where the emulator's checks read it. The offsets come off the state the
   game is played through - the subtraction `offsetof` is defined with, spelled on the object, because
   SDCC's front end will not fold the null-pointer form into a `_Static_assert` - and the sizes are
   this compiler's, so the page states what this build's layout **is**. The `player.` on the first
   four is the reason to do it this way at all: the player is a nested struct, so a hand-written
   offset list is exactly the thing that is easy to get wrong and impossible to notice. */
#ifndef __SDCC
layout_probe_t probe; /* the host build's report; on the cartridge `probe` is the page at PROBE_RAM */
#endif

static uint16_t field_offset(const uint8_t *field)
{
    return (uint16_t)(field - (const uint8_t *)&game);
}

/* The same subtraction on the probe's own page: the byte distance from the page's first byte to a
   field is that field's offset, and the compiler computes it. */
static uint16_t probe_offset(const uint8_t *field)
{
    return (uint16_t)(field - (const uint8_t *)&probe);
}

void ui_probe_report(void)
{
    layout_probe_t *p = &probe;

    if (p->magic != PROBE_MAGIC) {
        p->magic = PROBE_MAGIC;
        p->probe_size = (uint16_t)sizeof(layout_probe_t);
        p->state_size = (uint16_t)sizeof(game_state_t);
        p->status_size = (uint16_t)sizeof(game_status_t);

        /* The state's fields, in the OFF_* order gg_layout.h documents; the emulator compares the
           two lists and fails if the document and the compiler disagree. */
        p->off[0] = field_offset(&game.player.health);
        p->off[1] = field_offset(&game.player.weapon_card);
        p->off[2] = field_offset(game.player.attached);
        p->off[3] = field_offset(&game.player.attached_count);
        p->off[4] = field_offset(game.room);
        p->off[5] = field_offset(&game.room_length);
        p->off[6] = field_offset(game.deck);
        p->off[7] = field_offset(&game.deck_length);
        p->off[8] = field_offset((const uint8_t *)&game.status);
        p->off[9] = field_offset((const uint8_t *)&game.score);
        p->off[10] = field_offset(&game.must_complete_room);
        p->off[11] = field_offset(&game.potion_used_this_room);
        p->off[12] = field_offset(game.engaged);
        p->off[13] = field_offset(&game.engaged_count);

        /* The pages, and the addresses the code really uses. A placement annotation SDCC chooses to
           ignore leaves no trace in the object file; this does, and it is how the emulator knows the
           map it reads at MAP_RAM is where `screen_map_cells` is. */
        p->map_ram = MAP_RAM;
        p->map_bytes = MAP_RAM_BYTES;
        p->sat_ram = SAT_RAM;
        p->probe_addr = (uint16_t)&probe;
        p->map_addr = (uint16_t)screen_map_cells;
        p->sat_addr = (uint16_t)staged_sat;
        p->game_addr = (uint16_t)&game;

        /* The linker's extent, asked of `sdld` through assembly: the claim that every pinned page is
           above the data and below the stack is checked against these two numbers. */
        p->data_start = gg_data_start;
        p->data_len = gg_data_len;

        /* The probe's own field offsets, in gg_layout.h's documented order, so the emulator reads
           this build's layout. `state_ptr` and `state_ptr_size` are filled by play.c, which is the
           module that spells the pinned constant as a pointer; `state_boot_match` is filled by
           `play_boot`. */
        p->off_probe[0] = probe_offset((const uint8_t *)&p->frames);
        p->off_probe[1] = probe_offset((const uint8_t *)&p->paints);
        p->off_probe[2] = probe_offset((const uint8_t *)&p->idle_frames);
        p->off_probe[3] = probe_offset((const uint8_t *)&p->widest);
        p->off_probe[4] = probe_offset((const uint8_t *)&p->map_flush_bytes);
        p->off_probe[5] = probe_offset((const uint8_t *)&p->sat_flushes);
        p->off_probe[6] = probe_offset((const uint8_t *)&p->rows_dirty);
        p->off_probe[7] = probe_offset((const uint8_t *)&p->rows_sent);
        p->off_probe[8] = probe_offset((const uint8_t *)&p->map_start_line);
        p->off_probe[9] = probe_offset((const uint8_t *)&p->map_end_line);
        p->off_probe[10] = probe_offset((const uint8_t *)&p->flush_entry_line);
        p->off_probe[11] = probe_offset((const uint8_t *)&p->sat_entry_line);
        p->off_probe[12] = probe_offset((const uint8_t *)&p->flush_outside);
        p->off_probe[13] = probe_offset((const uint8_t *)&p->tile_bytes);
        p->off_probe[14] = probe_offset((const uint8_t *)&p->palette_bytes);
        p->off_probe[15] = probe_offset((const uint8_t *)&p->probe_size);
        p->off_probe[16] = probe_offset((const uint8_t *)&p->state_size);
        p->off_probe[17] = probe_offset((const uint8_t *)&p->status_size);
        p->off_probe[18] = probe_offset((const uint8_t *)&p->map_ram);
        p->off_probe[19] = probe_offset((const uint8_t *)&p->map_bytes);
        p->off_probe[20] = probe_offset((const uint8_t *)&p->sat_ram);
        p->off_probe[21] = probe_offset((const uint8_t *)&p->probe_addr);
        p->off_probe[22] = probe_offset((const uint8_t *)&p->map_addr);
        p->off_probe[23] = probe_offset((const uint8_t *)&p->sat_addr);
        p->off_probe[24] = probe_offset((const uint8_t *)&p->game_addr);
        p->off_probe[25] = probe_offset((const uint8_t *)&p->state_ptr);
        p->off_probe[26] = probe_offset((const uint8_t *)&p->state_boot_match);
        p->off_probe[27] = probe_offset((const uint8_t *)&p->state_ptr_size);
        p->off_probe[28] = probe_offset((const uint8_t *)&p->data_start);
        p->off_probe[29] = probe_offset((const uint8_t *)&p->data_len);
        p->off_probe[30] = probe_offset((const uint8_t *)&p->off);
        p->off_probe[31] = probe_offset((const uint8_t *)&p->state_health);
        p->off_probe[32] = probe_offset((const uint8_t *)&p->state_deck_length);
        p->off_probe[33] = probe_offset((const uint8_t *)&p->state_room_length);
        p->off_probe[34] = probe_offset((const uint8_t *)&p->state_seed);
        p->off_probe[35] = probe_offset((const uint8_t *)&p->state_deck_sum);
        p->off_probe[36] = probe_offset((const uint8_t *)&p->state_room_sum);
        p->off_probe[37] = probe_offset((const uint8_t *)&p->state_status);
        p->off_probe[38] = probe_offset((const uint8_t *)&p->state_attached);
        p->off_probe[39] = probe_offset((const uint8_t *)&p->state_engaged);
        p->off_probe[40] = probe_offset((const uint8_t *)&p->state_score);
        p->off_probe[41] = probe_offset((const uint8_t *)&p->vblank_line);
        p->off_probe[42] = probe_offset((const uint8_t *)&p->pad_last);
        p->off_probe[43] = probe_offset((const uint8_t *)&p->first_arg);
        p->off_probe[44] = probe_offset((const uint8_t *)&p->have_snapshot);
        p->off_probe[45] = probe_offset((const uint8_t *)&p->why);
        p->off_probe[46] = probe_offset((const uint8_t *)&p->why_index);
        p->off_probe[47] = probe_offset((const uint8_t *)&p->map_dropped);
        p->off_probe[48] = probe_offset((const uint8_t *)&p->sat_bytes);
        p->off_probe[49] = probe_offset((const uint8_t *)&p->frames_ms_sum);
        p->off_probe[50] = probe_offset((const uint8_t *)&p->map_overflow_bytes);
        p->off_probe[51] = probe_offset((const uint8_t *)&p->state_attached_byte);
        p->off_probe[52] = probe_offset((const uint8_t *)&p->vblank_waits);
        p->off_probe[53] = probe_offset((const uint8_t *)&p->vblank_spins);
        p->off_probe[54] = probe_offset((const uint8_t *)&p->vblank_spin_last);
        p->off_probe[55] = probe_offset((const uint8_t *)&p->vblank_spin_max);
        p->off_probe[56] = probe_offset((const uint8_t *)&p->vblank_status);
        p->off_probe[57] = probe_offset((const uint8_t *)&p->sat_dirty);
    }

    /* Every frame: the frame's own account. screen_flush() publishes the flush's numbers and the
       scanline pair as it happens; these are the ones only this loop can know. */
    p->frames = play_frames();
    /* The frame boundary's account: the proof that the loop keeps time, and the byte that says why
       the boundary is the V-counter and not the status flag. */
    p->vblank_waits = gg_vblank_waits();
    p->vblank_spins = gg_vblank_spins();
    p->vblank_spin_last = gg_vblank_spin_last();
    p->vblank_spin_max = gg_vblank_spin_max();
    p->vblank_status = gg_vblank_status();
    p->tile_bytes = screen_tile_bytes();
    p->palette_bytes = screen_palette_bytes();
    /* The Game Gear's CPU has no counter to read, so `frames_ms_sum` stays 0 and the frame's cost is
       quoted in the unit the VDP does publish: the scanline the flush entered on, the scanline the
       last byte left on, and the VDP's cycle counter beside them. */
}

/* ── the loop ─────────────────────────────────────────────────────────────────────────────── */

/* Clear the probe's page. It is pinned, so the crt0's `_DATA` clear does not reach it, and a page
   of `0xFF` is a page of counters that start at 65 535: the fields the program *assigns* are
   truthful, which is exactly what makes a page of fill look sound. */
static void probe_clear(void)
{
    uint8_t *bytes = (uint8_t *)(uint16_t)PROBE_RAM;
    uint16_t i;
    for (i = 0u; i < (uint16_t)sizeof(layout_probe_t); i++) {
        bytes[i] = 0u;
    }
}

void ui_run(void)
{
    uint8_t pad;

    probe_clear();
    /* Ask the linker where its data is before anything claims a page is above it. */
    gg_linkinfo_init();
    /* One probe of the link, before the game starts: a function in its own translation unit, handed
       three arguments spelled as constants, keeping what it was handed. See calltest.c. */
    calltest((uint16_t)0x1234u, (uint32_t)0x000000DEu, &game);
    /* The layout first, then the game: the report fills the offset tables the frame loop publishes
       the state through, and a first frame publishing from a zeroed table would read the state's
       first byte for every field. */
    ui_probe_report();
    play_boot(&game);
    gg_psg_stereo();

    for (;;) {
        pad = joypad_read();
        probe.pad_last = pad;
        play_pad(pad);
        /* The PSG is stepped outside the flush: the port writes it one byte at a time, and the bytes
           that need the frame boundary are the VRAM writes, which are screen_flush's job. */
        sfx_tick();
        /* The frame boundary is inside screen_flush(), which waits for the vblank before it touches
           VRAM: one pass of this loop is one frame. A second wait here is a bug, not a fix - it
           halves the frame rate and puts the pad read a frame behind the drawing. */
        play_frame();
        ui_probe_report();
    }
}
