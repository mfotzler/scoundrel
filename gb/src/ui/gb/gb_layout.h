/* gb_layout.h - where the cartridge's work RAM goes, stated once.

   The SNES port pins its RAM the same way (snes/src/ui/snes/ui.h: RAM_BASE, STATE_OFF, the tile
   buffer, the sprite cache). The Game Boy asks for the same discipline for a sharper reason: the
   runtime already pins `shadow_oam` at $C100, because an OAM DMA latches only the **page** of its
   source address and copies 160 bytes from `$XX00` - so the runtime's array has to be page aligned,
   and everything the linker places next starts at $C1A0. A second pinned array that guesses at a
   free address lands exactly there, and the collision is silent: two owners, one memory, and a
   screen drawn over the game's state.

   And the linker is a second owner of the same RAM, which is the part that took a breakpoint to
   find: SDCC's `.bss` starts at $C000 and the crt0 *clears* it at boot, so a pinned array that
   sits inside the .bss extent is zeroed by the boot code and then scribbled by every static in the
   program. The staged map sat at $C200 for exactly that reason: a write breakpoint on $C200 with
   the value 0 hit at PC $DA7, in the crt0's .bss clear, and the map's tile numbers kept turning to
   blanks between repaints. The build was clean, the screens rendered, and the layout above was a
   description of a map the cartridge did not have.

   So the pinned pages sit **above** the linker's data, and the boundary is measured, not assumed:
   a write breakpoint on the map's first byte catches the boot clear when the pages are too low, and
   stays silent where they are now.

     $C000-$C1FF  WRAM0: the linker's .data/.bss (the text buffers, the snapshot, the counters),
                  cleared by the crt0 at boot
     $C100-$C19F  shadow_oam - the runtime's, page aligned for the DMA (gb_runtime.c). The linker's
                  .bss is allocated across this page, so nothing this port relies on may live here
     $C600-$C9FF  the staged BG map: 32x32 tile numbers (screen.c)
     $CA00-$CA4A  the game state (ui.c)
     $CB00-$CBC9  the layout probe (ui.c): the layout as the compiler built it, and the frame's
                   account - 202 bytes, the size the compiler measured, read back as `sizeof` at
                   $CB00+2 and confirmed by the last field (`oam_src_addr`) landing at $CB00+200
     $CE00-$CE9F  oam_src - the port's DMA source, page aligned and clear of the linker's data

   A scripted playthrough reads the state at GAME_RAM; a legal state there (full health, a full
   deck, nothing engaged) is what proves the layout, and reading the map at MAP_RAM - the title's
   tile numbers, not a page of zeros - is what proves the boot clear never reaches it.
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
   OAM_SRC_RAM, a page clear of the linker's data, and the DMA register reads $ce. */
#define OAM_SHADOW_RAM 0xC100u

/* The port's own OAM DMA source: 160 staged sprite bytes, page aligned for the DMA's page latch,
   and above everything the linker places. The probe reports this address; the emulator check reads
   the DMA register at $FF46 and expects the page to match. */
#define OAM_SRC_RAM 0xCE00u
#define OAM_SRC_BYTES 160u

/* The staged BG map: the 32x32 tile map the screens write and screen_flush uploads. */
#define MAP_RAM 0xC600u
#define MAP_RAM_BYTES (32u * 32u)

/* The game state: above the map, and above the linker's data, on a page of its own. */
#define GAME_RAM 0xCA00u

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
#define PROBE_RAM 0xCB00u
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
    /* The addresses the code really uses, as it computes them. `MAP_RAM` and `GAME_RAM` in a
       comment say where the layout wants an array; these say where the **linker put it**, because
       a placement annotation SDCC chooses to ignore leaves no trace in the object (this build
       emits no map file and no symbols, so there is nowhere else to look). A check that reads the
       state at $CA00 is only a check on the state if $CA00 is where `game` is, and this is how to
       know: the probe is filled by the same translation unit that owns the state, and a pointer
       into it is the compiler's own answer. */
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
   therefore has external linkage and a name that says who owns it (`game`, `screen_map_tiles`,
   `shadow_oam`). A pinned array's placement is a link-time fact, so no assert in this file can see
   it: the emulator check is what reads the tile numbers at MAP_RAM and the state at GAME_RAM, and
   that is the gate that keeps this honest. */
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
_Static_assert(GAME_RAM >= MAP_RAM + MAP_RAM_BYTES, "the state starts above the map");
_Static_assert(GAME_RAM + sizeof(game_state_t) <= PROBE_RAM, "the state ends before the probe starts");
_Static_assert(PROBE_RAM + sizeof(layout_probe_t) <= OAM_SRC_RAM,
               "the probe ends below the DMA source's page");
_Static_assert(OAM_SRC_RAM + OAM_SRC_BYTES <= 0xD000u, "the DMA source stays inside WRAM");
_Static_assert((OAM_SRC_RAM & 0xFFu) == 0u, "the DMA source is page aligned, as the DMA's latch needs");
_Static_assert((MAP_RAM & 0xFFu) == 0u, "the map is page aligned, so its end is knowable");
_Static_assert((GAME_RAM & 0xFFu) == 0u, "the state is page aligned, so its end is knowable");

#endif /* GB_LAYOUT_H */
