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

   So the pinned pages start at **$D000**: above the .bss's measured end, and below the stack (a
   breakpoint caught SP at $DFE7, so $DFE0 down belongs to it). The boundary stays a measurement, not
   an assumption, and what measures it is the probe's state numbers against the rules - a dealt game
   is health 20, deck_length 40, room_length 4, and the deck's and room's card ids sum to 4 964 -
   read beside the decoded screenshot. (4 964 is the 44 packed card bytes, `suit << 6 | (rank - 2)`,
   each counted once: the deck's and room's lengths together are 44 and their bytes add to
   4 964. Measured on the cartridge at a dealt room: deck 4 689 + room 275. The number an
   emulator check asserts is this one; the 946 an earlier draft of this file asked for is
   0+1+..+43, which is the id list a deck would have if ids were indices, and they are not: the same
   check written against 946 fails a game that is dealt correctly.)

     $C000-$C9FF  WRAM0: the linker's .data/.bss (the text buffers, the snapshot, the counters),
                  measured from $C171 to about $C9FF, cleared by the crt0 at boot
     $C100-$C19F  shadow_oam - the runtime's, page aligned for the DMA (gb_runtime.c). The linker's
                  .bss is allocated across this page, so nothing this port relies on may live here
     $D000-$D09F  staged_oam - the port's DMA source: the sprite bytes the screens stage, page
                  aligned for the DMA's page latch, and above the linker's data
     $D100-$D2FF  the layout probe (ui.c): the layout as this compiler built it - including the
                  page's own field offsets, at a fixed byte - and the frame's account. 512 bytes are
                  reserved for it; the assert says so when a field outgrows the page
     $D300-$D6FF  the staged BG map: 32x32 tile numbers (screen.c)
     $D700-$D7FF  free
     $D800-$D84A  the game state (ui.c, pinned on both halves: see below)
     $D84B-$DBFF  free
     $DC00-$DC0A  the calling-convention probe (calltest.c): what its own function was handed
     $DC0B-$DDFF  free
     $DFE0-$DFFF  the stack

   The game state **is** pinned, and that is not a style choice: **a plain cross-translation-unit
   data global is not shared by this link.** With `game` a bare global defined in `ui.c`, the module
   that defines it played its own .bss object at $C171 - cleared by the crt0, reading health 0 -
   while the modules that reference it played an object of the linker's making, whose bytes were
   never written: the screens drew `HEALTH 201/20 DECK 255`, `TAKEN 255` and an all-`0xFF` room, and
   asked for 23 columns of a 20-column screen. Annotating both halves - the definition in `ui.c` and
   the `extern` in `ui.h` - makes the address a compile-time constant in every module, so there is
   nothing left to resolve at link time, and that is the same mechanism the sprite page, the probe
   and the staged map have always relied on. `probe.game_addr` (ui.c spelling `&game`) beside
   `probe.state_ptr` (play.c spelling `&game`, the pointer it hands the engine) is the check that the
   two halves are one object. Measured on the pinned build, both answer $D800, and the screens answer
   `HEALTH 20/20 DECK 40` with the room's faces drawn as Q-clubs, J-diamonds, 6-clubs and 3-spades.

   A page outside the linker's data is also outside the crt0's boot clear, so nothing in it starts at
   zero: `probe_clear` zeroes the probe's page at boot (a counter the frame loop *increments*
   otherwise accumulates out of WRAM's power-up fill and reports 32 767 for a run that dropped
   nothing), and the state's page is written whole by `create_game` before anything reads it.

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

/* The calling-convention probe's page (calltest.c): one page, pinned, for a module that reports
   into it and reads out of it. The probe's fields are **not** in the layout probe, and that is the
   rule the state's history taught: on this link a data global crosses a module boundary only as a
   pinned address, so a module's own report lives on its own page, at an address the gate knows.
   Free space between the state ($D800, 75 bytes) and the stack ($DFE0). */
#define CALLTEST_RAM 0xDC00u

typedef struct {
    uint8_t a[2];  /* what arrived as the uint16_t argument: the caller spells 0x1234 */
    uint8_t b[4];  /* what arrived as the uint32_t: the caller spells 0x000000DE */
    uint8_t p[3];  /* what arrived as the game_state_t *: the caller spells the state's page, $D800,
                      as three bytes - a generic pointer on this port is a page and an address */
    uint8_t done;  /* the call happened, and this page is a measurement, not the power-up's fill */
} layout_calltest_t;

/* The staged BG map: the 32x32 tile map the screens write and screen_flush uploads. The probe's
   page is 512 bytes because the probe is a diagnostic surface that grows, and a probe that outgrows
   its page is a `_Static_assert` failure in the build - which is the right place to find it. */
#define MAP_RAM 0xD300u
#define MAP_RAM_BYTES (32u * 32u)
#define PROBE_PAGE_BYTES 512u

/* The game state, pinned - and this one is not a preference. **A plain cross-translation-unit data
   global is not resolved by this link: the referencing modules get address $0000.** Measured off the
   built ROM: `ui.c`, which defines `game`, reported `&game` as `$C171` (its own .bss, cleared by the
   crt0, reading health 0), while `play.c` reported `&game` as `$0000` - the cartridge's own program
   bytes. Every engine call therefore handed the state's address as ROM address zero, where a write
   is ignored and every read returns the same byte forever: the screens drew `HEALTH 201/20 DECK 255`
   (201 is `0xC9`, a `ret` in the program, 255 is `0xFF` padding), `state_deck_sum` was 60 890 (44
   bytes of `0xFF`), and no write to `$C171` was found in 240 frames from boot - not even the crt0's
   .bss clear, which is a second measurement pointing the same way. The engine's predicates - one
   pointer argument - answered the buttons, because a predicate reading code answers *something*, and
   the messages the code page produced read plausibly ("TOO LATE TO AVOID"), which is how this survived
   a scripted playthrough, 94 paints, `verified:true` and a decoded screenshot.

   Cross-module *functions* and `__at`-pinned objects are immune: a call target and an annotated
   address are compile-time constants in every module, so nothing has to be resolved at link time.
   That is why the sprite page, the probe and the map always worked, and the state never did. So the
   state is annotated on **both** halves - the definition in `ui.c` and the `extern` in `ui.h` - and
   `probe.game_addr` (ui.c's `&game`) beside `probe.state_ptr` (play.c's pointer) is the check: they
   are the same symbol through two translation units, and the day they differ the link gave the
   program two objects for one name. */
#define STATE_RAM 0xD800u
#define STATE_RAM_BYTES 256u

/* The state's byte offsets, as numbers, because the emulator checks read them as numbers.

   They are **proved by the cartridge reporting them** - the probe at PROBE_RAM, below - and that is
   the point: a documented offset the compiler disagrees with is a check that reads the wrong byte
   and still prints a plausible number. This list started as the SNES port's `ui.h` offsets,
   unasserted, and the emulator's reads of `room` came back with values outside the card range for
   as long as health, room length and deck length happened to land on numbers that made sense. The
   probe settled the one question the two handhelds could disagree on - the size of `enum`, which
   SDCC's 8-bit ports make one byte - so the list is the state's, and the state is 75 bytes on both.
   The first draft of this comment claimed the z80's enum was two bytes and the state 76; the probe
   said 1 and 75, the `_Static_assert` on the sizes failed in the build log as a warning SDCC does
   not treat as an error, and the numbers above are the probe's.

   What the probe did **not** settle is the 65816, and an earlier sentence here claimed it did: it
   said the 65816 makes an enum one byte too, so the state is 75 "on both". Measured with
   `snes/tools/abi_probe.sh`, 816-tcc's enum is **2** bytes and its state **76**, with 4-byte far
   pointers. Nothing breaks, because the SNES port reads the state through the struct and publishes
   no offsets (`grep -l OFF_ snes/src` is empty), and each cartridge compiles the engine itself. The
   sizes and the offsets now live in `scoundrel_abi.h`, which asserts 1/75 for the 8-bit ports and
   2/76 for the SNES, so a claim like that sentence can no longer be made in prose. */
/* The offsets, and the state's size, are the engine's published ABI - `common/src/game/scoundrel_abi.h`
   is where they are written, once, for all three cartridges. The names below are what this port's
   probe and its checks read; they are expansions of that list, so the number exists in one place and
   the two handhelds cannot type it differently. The same header asserts at compile time, on this
   compiler, that the numbers add up: each offset is the one before it plus a `sizeof` or an array
   length, and the last field ends at STATE_SIZE. What it cannot assert is the absolute position
   (`offsetof` does not fold here, below), and that stays the probe's job on the silicon. */
#define OFF_HEALTH SC_OFF_health
#define OFF_WEAPON SC_OFF_weapon_card
#define OFF_ATTACHED SC_OFF_attached
#define OFF_ATTACHED_COUNT SC_OFF_attached_count
#define OFF_ROOM SC_OFF_room
#define OFF_ROOM_LENGTH SC_OFF_room_length
#define OFF_DECK SC_OFF_deck
#define OFF_DECK_LENGTH SC_OFF_deck_length
#define OFF_STATUS SC_OFF_status
#define OFF_SCORE SC_OFF_score
#define OFF_MUST_COMPLETE SC_OFF_must_complete_room
#define OFF_POTION_USED SC_OFF_potion_used_this_room
#define OFF_ENGAGED SC_OFF_engaged
#define OFF_ENGAGED_COUNT SC_OFF_engaged_count
#define STATE_SIZE SC_STATE_SIZE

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
/* The two `sizeof` facts that used to be asserted here are asserted in `scoundrel_abi.h`, under the
   same `__SDCC` guard, for all three cartridges - plus the widths the formatters print, plus the
   offset chain. `SC_ASSERT` is the C89 typedef-array form, because `_Static_assert` is not available
   to every compiler that builds this engine. */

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

    /* The page's own field offsets, filled at boot by `probe_offset` (ui.c), and the reason the
       emulator can read this page at all: **SDCC's sm83 port packs a struct and the host compiler
       pads it.** The two layouts agree byte for byte while every field is naturally aligned and part
       company at the first `uint16_t` that follows an odd number of bytes - on this port
       `map_requeued`, at 221 on the cartridge and 222 on the host - so every field after it sits one
       byte lower in the cartridge than in a host `offsetof` table, and a table written in a comment
       is stale the day a field is added. That is not a hypothetical here: the probe's published
       state numbers read as a scribbled page for a whole session - `state_health` answering 201
       (`0xC9`, the byte next door) for a state at 20 - and the writes were landing all along, one
       byte below the reads.
       So the block sits at a fixed, known place - right after `magic`, where an array needs no
       padding on either compiler - and every other field is read through it:
         0 frames            1 paints            2 widest           3 idle_frames
         4 map_start_ly      5 map_end_mode      6 map_dropped      7 map_requeued
         8 state_health      9 state_deck_length 10 state_deck_sum  11 probe_size
         12 game_addr         13 map_addr          14 state_ptr       15 off (the state's own
                                                                       offsets, below)
         16 row_dirty         17 map_flush_bytes 18 map_ram         19 oam_src_addr
         20 probe_addr         21 state_attached_byte
         22 state_room_length  23 state_seed      24 state_status    25 state_attached
         26 state_engaged      27 state_room_sum  28 state_score     29 state_size
         30 status_size
       Every field the gate asserts is in the table: nothing on the emulator side derives an offset
       by counting bytes in a struct this compiler packs its own way, which is how a published
       `room_sum` got read as the `score` and back again.
       A field the gate needs that is not in the list gets added to the list; a comment's number
       never is. The entries are 16-bit, and that is measured: the page passed 255 bytes the day the
       state's numbers went in, and a `uint8_t` table truncated `probe_size`'s offset - 267 came back
       as 11 - so every field the gate read past it was read in the wrong place, which is what made a
       working page read as a scribbled one for a whole session. */
    uint16_t off_probe[31];
    uint16_t state_size;
    uint16_t status_size;
    uint16_t probe_size;         /* sizeof(layout_probe_t) as **this** compiler measured it - the
                                    number that says how big the page the gate reads has to be, and
                                    the reason the page's size is not a guess: sm83 packs this struct,
                                    so the host's answer is not the cart's. */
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
    uint16_t state_seed;         /* the seed's low 16 bits the game was dealt from: every entry on
                                      this page is 16-bit, which is why the page answers 64 961 for
                                      the seed the panel prints as 4 055 629 249 (screen.c's
                                      `sb_uint`, and the gate's A/B, are the whole number) */
    uint16_t state_deck_sum;     /* the sum of the live deck's card ids. With `state_room_sum` below
                                    it is the statement "the cartridge is playing a dealt game": a
                                    dealt deck of 44 cards is 4 964 (the 44 packed card bytes, each
                                    counted once), and a page nobody wrote is 44 copies of whatever
                                    WRAM came up with - measured, 60 890, which is 44 bytes of 0xFF.
                                    Measured at a dealt room on the cartridge: 4 689, with the room's
                                    275, for the deck's 40 and the room's 4 cards */
    uint16_t state_status;       /* game_status_t: 0 in progress, 1 won, 2 lost */
    uint16_t state_attached;     /* player.attached_count, spelled as the member: `GS->player.attached_count` */
    uint16_t state_attached_byte;
                                 /* the same field, spelled as the byte at the offset the probe
                                    publishes for it (`off[3]`, which ui.c computes off the object at
                                    boot). Two spellings of one field, published side by side,
                                    because they disagree on the cartridge: the member reads the byte
                                    one above the offset the same compiler publishes for the same
                                    member. The screens read the member (the HUD's `TAKEN`), the
                                    decoded screenshot proves what they show, and a diagnostic that
                                    shares the drawing's defect is worth nothing - so the number the
                                    gate reads is the byte, and this pair is how that was found. */
    uint16_t state_engaged;      /* engaged_count */
    uint16_t state_room_sum;     /* the sum of the live room's card ids: with state_deck_sum it adds
                                    to 4 964, which is the statement "the 44 cards were dealt out
                                    once, into this deck and this room" - the check that the cartridge
                                    plays a dealt game and not a page of power-up fill. Measured 275
                                    for the room `42 08 c4 05`, the seed 361's opening four */
    uint16_t state_score;        /* game_score_t, the two's-complement bits: the score is the number
                                    a run ends on, and the end screen prints it */
    /* The page's own field offsets, published by the cartridge at boot: see `off_probe`, at the
       front of the page, where the layout argument for them is written. */
    /* The state as play.c spells it, and the agreement between the two spellings in the cart:
       `state_ptr` is the literal the compiler emits for the pinned constant (measured: $D800), and
       `state_boot_match` says the pointer `ui.c` handed `play_boot` - `&game`, folded by the
       compiler - was the same object. `state_ptr_size` is `sizeof(void *)`, which on this port is
       three: a page byte and the address, so a near $D800 is the bytes `00 d8 00`.
       The three fields are the record of the port's last defect, and the disassembly is what closed
       it: the state's page was pinned, published, writable, and never touched, because in the module
       that only *declares* an `__at` symbol the expression `&symbol` compiles to a literal zero, and
       so does a static pointer variable's value at the next call. The pointer that reaches the
       engine is therefore a constant in every module, and these fields are how a cartridge is asked
       what it is playing. */
    uint8_t state_boot_match;
    uint8_t state_ptr_size;
    uint16_t state_ptr;          /* the literal address play.c is playing: `(uint16_t)(uintptr_t)GS`,
                                    the pinned constant cast to the pointer type, beside `game_addr`,
                                    which ui.c computes as `&game`. They are one symbol through two
                                    translation units, and the day they disagree the link gave the
                                    program two objects for one name. That happened twice, and the
                                    screens said so the same way both times - `HEALTH 201/20 DECK 255`
                                    (201 is `0xC9`, `TAKEN 255` is `0xFF`), an all-`0xFF` room, and a
                                    line 23 columns wide on a 20-column screen: the numbers were the
                                    cartridge's own program, read from address zero, where a write is
                                    ignored. The first time, the state was a plain cross-module
                                    global and the referencing module got address $0000. The second
                                    time, both halves carried `GB_AT(STATE_RAM)`, `game_addr` answered
                                    the pin, and the module that only *declares* the symbol still
                                    folded `&game` - and a static pointer variable's value - to a
                                    literal `ld de,$0`. Hence the constant, and these two numbers. */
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
_Static_assert(MAP_RAM >= PROBE_RAM + PROBE_PAGE_BYTES, "the probe's page is the room the map starts above");
_Static_assert(OAM_SRC_RAM + OAM_SRC_BYTES <= PROBE_RAM,
               "the DMA source page ends below the probe");
_Static_assert(MAP_RAM + MAP_RAM_BYTES <= 0xE000u, "the pinned block stays inside WRAM, below the echo");
_Static_assert(STATE_RAM >= MAP_RAM + MAP_RAM_BYTES, "the state starts above the staged map");
_Static_assert(STATE_RAM + sizeof(game_state_t) <= 0xDF00u,
               "the state ends below the stack: SP starts at $DFE0 and grows down, and a frame's "
               "locals are at most a few dozen bytes");
_Static_assert((STATE_RAM & 0xFFu) == 0u, "the state is page aligned, so its end is knowable");
_Static_assert(CALLTEST_RAM >= STATE_RAM + sizeof(game_state_t),
               "the calling-convention probe's page starts above the state");
_Static_assert(CALLTEST_RAM + sizeof(layout_calltest_t) <= 0xDF00u,
               "and ends below the stack, like every pinned page");
_Static_assert((CALLTEST_RAM & 0xFFu) == 0u, "the probe's page is page aligned, so its end is knowable");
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
