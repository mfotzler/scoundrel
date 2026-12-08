/* gb_layout.h - where the cartridge's work RAM goes, stated once.

   The SNES port pins its RAM the same way (snes/src/ui/snes/ui.h: RAM_BASE, STATE_OFF, the tile
   buffer, the sprite cache). The Game Boy asks for the same discipline for a sharper reason: the
   runtime already pins `shadow_oam` at $C100, because an OAM DMA latches only the **page** of its
   source address and copies 160 bytes from `$XX00` - so the runtime's array has to be page aligned,
   and everything the linker places next starts at $C1A0. A second pinned array that guesses at a
   free address lands exactly there, and the collision is silent: two owners, one memory, and a
   screen drawn over the game's state.

   And the linker is a second owner of the same RAM, which is the part that took a breakpoint to
   find, and which the first version of this file got wrong. SDCC's `.bss` starts at $C000 and the
   crt0 *clears* it at boot, so a pinned array inside the .bss extent is zeroed by the boot code and
   then scribbled by every static in the program. The staged map sat at $C200 for exactly that
   reason: a write breakpoint on $C200 with the value 0 hit at PC $DA7, in the crt0's .bss clear.
   Moving the pages to $C600 and above stopped the boot clear - and the layout was still a
   description of a memory the cartridge did not have, because the .bss does not stop at $C200.

   The measured extent, read out of the probe: the screens' view pointer to the state reports
   **$C9xx**, and the .bss base is $C171, so the linker's data runs from $C171 to about $C9FF -
   straight through the page the map was pinned on. The map is 1 KB, so the collision was not one
   byte: every uploaded row wrote 20 bytes of tile numbers into the state's and the screens' statics,
   and their bytes into the map. What that looked like, decoded from a screenshot:

      HEALTH 201/20 DECK 255      WEAPON -- TAKEN 255      POTION USEMUST FIGHT

   with the probe publishing health 201, deck_length 255 and room_length 255 through the same pointer
   the screens draw from. Every cell matched the art exactly, the map the PPU was drawing equalled
   the staged map to the cell, `verified:true`, and the game was unplayable. The tell is that
   `DECK 255` does not fit: the line asks for 23 columns of a 20-column screen, and `widest_line`
   says 23.

   So the pinned pages start at **$D000**: above the .bss's measured end with 1 KB of margin, and
   below the stack (a breakpoint caught SP at $DFE7, so $DFE0 down belongs to it). The boundary stays
   a measurement, not an assumption, and what measures it is the probe's state numbers against the
   rules - a dealt game is health 20, deck_length 40, room_length 4 - beside the screenshot.

     $C000-$C9FF  WRAM0: the linker's .data/.bss (the text buffers, the snapshot, the counters, the
                  state), measured from $C171 to about $C9FF, cleared by the crt0 at boot
     $C100-$C19F  shadow_oam - the runtime's, page aligned for the DMA (gb_runtime.c). The linker's
                  .bss is allocated across this page, so nothing this port relies on may live here
     $D000-$D09F  staged_oam - the port's DMA source: the sprite bytes the screens stage, page
                  aligned for the DMA's page latch, and above the linker's data
     $D100-$D1E7  the layout probe (ui.c): the layout as the compiler built it, and the frame's
                  account - 231 bytes, the size the compiler measured, read back as `sizeof`
     $D200-$D5FF  the staged BG map: 32x32 tile numbers (screen.c)
     $D600-$DDFF  free
     $DFE0-$DFFF  the stack

   The game state is **not** pinned, and that is deliberate: `__at` is sound only for a variable one
   translation unit touches. Annotating the definition and the header's `extern` - SDCC makes the
   pair match, so the annotation cannot be dropped from one of them - leaves the modules disagreeing
   about where the object is: measured, the annotated definition reported $CA00 while the object the
   program played sat at $C9xx, the pinned page stayed all fill, and a write breakpoint on it found
   nothing in 30 frames from boot. Two objects, one of them real, and a manifest reading the dead
   one. So the state lives where the linker puts it, inside the region above, and the probe
   publishes the numbers a playthrough needs (`state_health` and its three neighbours), filled by
   play.c through the pointer the screens draw from.

   A scripted playthrough therefore asks the cartridge rather than the memory map: the probe's state
   numbers are the state, the decoded screenshot is the screen, and the rules say what both have to
   be.
*/

#ifndef GB_LAYOUT_H
#define GB_LAYOUT_H

#include <stdint.h>

#include "src/game/game.h"

/* The OAM mirror the vendored runtime pins for itself: page aligned, because an OAM DMA latches
   only the **page** of its source address and copies 160 bytes from `$XX00`.

   It is not this port's DMA source, and it cannot be. The runtime's shadow is an absolute object at
   $C100, and SDCC's `.bss` is allocated across that page - a write breakpoint on $C100 for the value
   0 hits in the crt0's boot clear. A byte of the linker's data landed on it, and it was the screens'
   "a snapshot exists" flag: the 160-byte sprite copy that runs every frame wrote 160 mostly-zero
   bytes over the top of it, the flag came back 0, every frame repainted the whole screen, and a pass
   cost about five emulated frames. The screenshots were perfect throughout. The port's DMA source is
   OAM_SRC_RAM, a page clear of the linker's data, and the DMA register reads $ce.

   The page is the array the screens write their sprites into (`staged_oam`, screen.c), not a
   staging buffer the frame copies into: the DMA latches only the source's page, and a 160-byte
   copy through a generic pointer costs about as much as the whole blanking window, which is the
   only window in which the transfer is honoured. */
#define OAM_SHADOW_RAM 0xC100u

/* The port's own OAM DMA source: 160 staged sprite bytes, page aligned for the DMA's page latch,
   and above everything the linker places. The probe reports this address; the emulator check reads
   the DMA register at $FF46 and expects the page to match. */
#define OAM_SRC_RAM 0xD000u
#define OAM_SRC_BYTES 160u

/* The staged BG map: the 32x32 tile map the screens write and screen_flush uploads. */
#define MAP_RAM 0xD200u
#define MAP_RAM_BYTES (32u * 32u)

/* The state's byte offsets, as numbers, because the emulator checks read them as numbers.

   They are **proved by the cartridge reporting them** - the probe at PROBE_RAM, below - and that is
   the point: a documented offset the compiler disagrees with is a check that reads the wrong byte
   and still prints a plausible number. This list started as the SNES port's `ui.h` offsets,
   unasserted, and the emulator's reads of `room` came back with values outside the card range for
   as long as health, room length and deck length happened to land on numbers that made sense. The
   probe settled the one question the two ports could disagree on - the size of `enum`, which the
   65816 makes one byte and which SDCC's 8-bit ports also make one byte - so the list carries over
   from the SNES port unchanged, and the state is 75 bytes on both. The first draft of this
   comment claimed the z80's enum was two bytes and the state 76; the probe said 1 and 75, the
   `_Static_assert` on the sizes failed in the build log as a warning SDCC does not treat as an
   error, and the numbers above are the probe's. */
#define OFF_HEALTH 0u
#define OFF_WEAPON 1u
#define OFF_ATTACHED 2u
#define OFF_ATTACHED_COUNT 15u
#define OFF_ROOM 16u
#define OFF_ROOM_LENGTH 20u
#define OFF_DECK 21u
#define OFF_DECK_LENGTH 65u
#define OFF_STATUS 66u
#define OFF_SCORE 67u
#define OFF_MUST_COMPLETE 69u
#define OFF_POTION_USED 70u
#define OFF_ENGAGED 71u
#define OFF_ENGAGED_COUNT 74u
#define STATE_SIZE 75u

/* Only the cartridge's compiler is asserted: a host `int` is 32 bits, so its `enum` is 4 bytes and
   the state is 80 - the layout the emulator checks do not read. */
/* Offsets, not asserts: SDCC cannot do this one at compile time. Its <stddef.h> `offsetof` does not
   parse in a constant expression ("'health' not a structure/union member"), and an address-of
   expression is "not a constant expression" in a `_Static_assert`, so only the two `sizeof` facts
   below survive on this target:

       _Static_assert(sizeof(game_state_t) == STATE_SIZE, ...);
       _Static_assert(sizeof(game_status_t) == 1u, ...);

   The offsets are proved by the cartridge reporting them - the probe at PROBE_RAM, below - and the
   emulator checks comparing what it reports with the numbers above. */
#ifdef __SDCC
_Static_assert(sizeof(game_state_t) == STATE_SIZE, "the state is 75 bytes on this target");
_Static_assert(sizeof(game_status_t) == 1u, "SDCC's 8-bit ports make an enum one byte, as the 65816 does");
#endif

/* The cartridge's report of its own layout, filled in at boot and pinned where the emulator checks
   can read it (PROBE_RAM). Its numbers are the compiler's, not a comment's: the ROM writes
   `sizeof(game_state_t)` and takes each field's address off a null pointer, so a probe that
   disagrees with the OFF_* list above is a build the checks fail out loud.

   That matters because this target cannot assert it: SDCC's `offsetof` does not parse in a constant
   expression ("'health' not a structure/union member"), and a `_Static_assert` on a `sizeof` is the
   only layout fact its front end folds. Which is why the numbers in this file are the
   probe's and not the prose's: the first draft here claimed a 76-byte state and a 2-byte `enum`,
   and a check reading the wrong byte would never have said so, because a wrong byte usually reads a
   number that looks right.

   The counters after them are the drawing's, refreshed every frame: the frames the loop has run
   and the OAM DMAs it has done (the DMA count is the frame-rate proof - one per loop pass, so
   together they say how many emulated frames a pass costs), the tile bytes the last flush sent, the
   widest line ever drawn, how many frames repainted, and how many painted nothing. */
#define PROBE_RAM 0xD100u
#define PROBE_MAGIC 0x5c4bu

typedef struct {
    uint16_t magic;
    uint16_t state_size;
    uint16_t status_size;
    uint16_t off[14]; /* the OFF_* list, in its order */
    uint16_t map_ram;
    uint16_t map_bytes;
    uint16_t oam_shadow;
    uint16_t frames;
    uint16_t oam_flushes;
    uint16_t map_flush_bytes;
    uint16_t widest;
    /* The drawing's own account, published by screen.c every frame: how many frames repainted and
       how many painted nothing (a screen that is showing an unchanged state must stop painting),
       the 21-byte view snapshot the diff works from, the message and the copy of it the diff
       compares, and the row dirty list, and the two flags the view diff reads. This is what
       found the port's busiest defect: the ROM repainting a screen that had not changed, at five
       emulated frames a pass, while the host suite's idle test - same code, no RAM layout - passed.
       The counters said it was repainting; `why` said "no snapshot" with `first_arg` 0, which named
       the flag; the flag's address, on the DMA source page, said the rest (OAM_SHADOW_RAM). */
    uint16_t paints;
    uint16_t idle_frames;
    uint8_t snap[24];
    uint8_t message[48];
    uint8_t snap_message[48];
    uint8_t row_dirty[18];
    /* The addresses the code really uses, as it computes them. `MAP_RAM` and `PROBE_RAM` in a
       comment say where the layout wants an array; these say where the object **is**, which is not
       always the same page: a placement annotation SDCC chooses to ignore leaves no trace in the
       object, and this build emits no map file and no symbols, so there is nowhere else to look.
       A check that reads the map at MAP_RAM is only a check on the map if that is where
       `screen_map_tiles` is, and this is how to know - the probe is filled by the module that owns
       each pinned array, and a pointer into it is the compiler's own answer. `game_addr` is the
       state's address, which the layout does not pin: play.c plays through the pointer ui.c hands
       it, so the address is published, not asserted. */
    uint16_t game_addr;
    uint16_t probe_addr;
    uint16_t map_addr;
    /* Why the last frame repainted: 0 = the view diff found nothing, 1 = no snapshot yet (a boot
       or a screen change), 2 = a byte of the view snapshot moved (`why_index` is which), 3 = the
       message moved (`why_index` is which byte). The counters above say a screen is repainting
       itself; these say why, which is the difference between a bug to fix and a mystery. */
    uint8_t why;
    uint8_t why_index;
    /* What the frame's `first` argument to screen_redraw actually was. The reason "no snapshot"
       means the caller asked for a forced repaint; this says whether the caller really asked, which
       separates "the frame loop passes a nonzero flag" from "the flag the screens keep is not
       surviving the frame". */
    uint8_t first_arg;
    /* The flag that says "the screens have a snapshot to diff against", as the frame left it. If
       this reads 0 while `paints` is climbing, the flag is not surviving the frame - which is the
       whole of a screen that repaints itself. */
    uint8_t have_snapshot;
    /* Where the frame's sprite bytes really go, as the code computes it. The DMA register at $FF46
       reads this page; a mismatch is the .bss overlap coming back. */
    uint16_t oam_src_addr;
    /* The scanlines the map upload ran on, and how many frames ran past the blanking.

       A write to VRAM is honoured only while the PPU is not reading it, and the PPU reads it
       for the whole frame except LY 144..159. So "the copy happens after `wait_vblank()`" is
       not a fact about the hardware - the fact is whether the copy **finishes** before LY
       leaves 159. `wait_vblank()` arrives at 144 with 7 296 cycles of blanking; the OAM DMA
       takes 646 of them, halting the CPU for about 570; a row of the map is 20 bytes. These
       three fields say, every frame, which scanlines the map bytes went out on, and count the
       frames whose last byte went out on a scanline that is not blanking.

       `map_end_mode` is the hardware's own answer: STAT bits 1..0 are 0 in hblank, 1 in vblank,
       2 when the PPU is finding pixels and 3 when it is transferring them, and a write to VRAM
       is honoured only in 0 and 1. `map_dropped` counts the frames whose last map byte went out
       in mode 2 or 3 - the frame drew the screen with holes in it - and `dma_mode`/`dma_illegal`
       do the same for the sprite DMA, which is forbidden in 2 and 3.

       This is the field to read for a screen with letters missing while everything else is
       green. It was: the map upload ran from LY 61 to LY 82, in the middle of the frame's
       rendering, and the PPU threw away the bytes it was not listening to. The tiles in VRAM
       were correct, `frame({op:'verify'})` was true, and the staged map in WRAM read back
       exactly right, so nothing in the build could see it. Now the frame records it. */
    uint8_t map_start_ly;
    uint8_t map_end_ly;
    uint8_t map_end_mode;
    uint8_t dma_mode;
    uint16_t map_dropped;
    uint16_t dma_illegal;
    /* LY just before each of the frame's map row writes, up to eight of them: a budget that stops
       fitting says which row ran out of the window. */
    uint8_t row_ly[8];
    /* Where the window goes: LY when the flush arrives, LY when the shim is handed the row (so the
       screens' own work and the address arithmetic are separated from the copy), and LY when the
       copy returns. */
    uint8_t flush_entry_ly;
    uint8_t copy_entry_ly;
    uint8_t copy_exit_ly;
    /* Rows put back on the dirty list because the PPU was not listening. A byte it discards is not
       an error the port can survive silently - it is a letter missing off the screen for the rest of
       the game, because the screens clear their dirty flag when they send a row. So the frame that
       loses bytes re-queues them, and this counts the re-queues: bytes that had to be sent twice. */
    uint16_t map_requeued;

    /* What the engine built, published where the emulator can read it. The screens draw the state
       through a pointer play.c holds; the emulator's `system_ram` mirror of that page is one of the
       reads this core will not answer (below, "what the core will not read back"), so the numbers a
       scripted playthrough needs are published here instead - by play.c, the module that creates the
       game, through the same pointer the screens draw from. A screen that reads "HEALTH 201" while
       this reads 20 is the drawing path reading somewhere else: that is what these four are for, and
       measured on this port it caught exactly that (the HUD drawing 201 for a state at 20). */
    uint16_t state_health;       /* g->player.health, as the engine left it */
    uint16_t state_deck_length;  /* g->deck_length */
    uint16_t state_room_length;  /* g->room_length */
    uint16_t state_seed;         /* the seed's low 16 bits the game was dealt from */
    uint16_t state_deck_sum;     /* the sum of the live deck's card ids: a dealt deck of 44 cards is
                                    946 (0+1+..+43), an untouched one is 44 copies of whatever WRAM
                                    came up with - which is how a scripted playthrough tells a dealt
                                    game from a page that was never written */
    uint16_t state_status;       /* game_status_t: 0 in progress, 1 won, 2 lost */
    uint16_t state_attached;     /* player.attached_count */
    uint16_t state_engaged;      /* engaged_count */
} layout_probe_t;

/* SDCC's placement annotation, and nothing, on a host build: the suites compile these same
   sources, and a host C compiler has no use for a fixed address.

   The test is `__SDCC`, which is the macro SDCC's preprocessor defines (probed: it defines
   `__SDCC`, and not `SDCC` nor `SDCC_sm83`). Getting this test wrong is not a compile error - the
   annotation silently becomes nothing, the arrays float into .bss, and the layout above is a
   document about a layout the cartridge does not use.

   The second half of the trap, measured on this port: **SDCC ignores the annotation on a `static`
   object.** A `static` pinned array compiles, links, and lands in the module's .bss at the linker's
   address, which is the page the state is pinned on - so the staged map wrote tile numbers over the
   player's health, the screens looked fine, and `$C700` read tile numbers. Every array pinned here
   therefore has external linkage and a name that says who owns it (`screen_map_tiles`,
   `staged_oam`, `shadow_oam`). A pinned array's placement is a link-time fact, so no assert in this
   file can see it: the emulator checks are what keep this honest - the tile numbers at MAP_RAM
   equal to what the PPU is drawing, the probe's own address equal to PROBE_RAM, and the state's
   published numbers equal to what the rules say a dealt game is. */
#if defined(__SDCC)
#define GB_AT(address) __at(address)
#else
#define GB_AT(address)
#endif

/* The four owners of WRAM do not overlap. These are the layout facts SDCC folds at compile time:
   the constants, and one `sizeof`. They are **not** the ones that broke - a placement annotation the
   compiler ignores, a page the linker's .bss is allocated across, and a field offset are all
   link-time facts, invisible to an assert, and each of those three was found by reading the
   cartridge. The probe is the check for those; these are the guard rail. */
_Static_assert(MAP_RAM > OAM_SHADOW_RAM + 160u, "the map is clear of the runtime's shadow page");
_Static_assert(PROBE_RAM >= OAM_SRC_RAM + OAM_SRC_BYTES, "the probe starts above the DMA source page");
_Static_assert(MAP_RAM >= PROBE_RAM + sizeof(layout_probe_t), "the map starts above the probe");
_Static_assert(OAM_SRC_RAM + OAM_SRC_BYTES <= PROBE_RAM,
               "the DMA source page ends below the probe");
_Static_assert(MAP_RAM + MAP_RAM_BYTES <= 0xE000u, "the pinned block stays inside WRAM, below the echo");
/* The DMA's source page is the array the screens write their sprites into, so the frame's sprite
   bytes need no copy at all: 160 bytes through a generic pointer costs more than the whole
   blanking window allows, and the window is where VRAM and OAM writes are honoured. */
_Static_assert(OAM_SRC_BYTES >= 160u, "the DMA source page holds a whole sprite table");
_Static_assert((OAM_SRC_RAM & 0xFFu) == 0u, "the DMA source is page aligned, as the DMA's latch needs");
_Static_assert((MAP_RAM & 0xFFu) == 0u, "the map is page aligned, so its end is knowable");
_Static_assert(OAM_SRC_RAM >= 0xD000u,
               "every pinned page is above the linker's .bss, whose measured end is about $C9FF: a "
               "pinned page inside that region belongs to the linker, and the map's row uploads "
               "write tile numbers straight through whatever the linker placed there");

#endif /* GB_LAYOUT_H */
