/* gg_layout.h - where the cartridge's work RAM goes, stated once, and what the cartridge says
   about it when asked.

   The Game Gear's 8 KB of work RAM is `$C000..$DFFF`, mirrored from `$E000`, and the SDCC link
   owns the bottom of it: `sdld` places `_DATA`, `_BSS` and `_HEAP` from `$C000` upward, and
   `gg_crt0.s` **zeroes `_DATA` at boot** and sets the stack to `$DFF0`. That is two owners of one
   memory, exactly the situation the Game Boy port was burned by - a pinned array that guesses at
   a free address lands inside the linker's data, and the collision is silent: the boot clear
   zeroes it, then every static in the program scribbles it, and the screen draws `HEALTH 201`.

   So the pinned pages start at `$D000`, and the boundary is a measurement, not an assumption: the
   probe publishes the linker's `_DATA` extent and every page's address **as the code computes
   it**, and the emulator gate asserts the pages are above the data and below the stack. The
   layout's proof is the same as the Game Boy's - a dealt game read off the cartridge is health
   20, deck 40, room 4, and the deck's and room's 44 packed card bytes add to **4 964** - beside a
   screenshot decoded cell by cell.

     $C000-?       _DATA, _BSS, _HEAP: the linker's, zeroed by the crt0 at boot, extent published
     $D000-$D0FF   staged_sat - the 256 staged sprite bytes the SAT upload sends
     $D100-$D2FF   the layout probe (ui.c): the layout as this compiler built it, including the
                   page's own field offsets at a fixed byte, and the frame's account
     $D300-$D9FF   the staged name table: 32x28 cells, two bytes each (screen.c)
     $DA80-$DAFF   the calling-convention probe (calltest.c): what its function was handed
     $DB00-$DCFF   the game state (ui.c), pinned on both halves
     $DD00-$DDEFF free
     $DDF0-$DFFF   the stack: SP starts at $DFF0 and grows down
*/

#ifndef GG_LAYOUT_H
#define GG_LAYOUT_H

#include <stdint.h>

#include "gg_hardware.h" /* the geometry: VIS_COLS, VIS_ROWS, the name table's size */
#include "src/game/game.h"

/* How a page of work RAM is named on this link - and why it is not SDCC's `__at`.

   The sibling SDCC port's `__at` pages took: measured `probe_addr` $D100, `map_addr` $D300,
   `game_addr` $D800, each beside the page the emulator read. This port wrote the same shape -
   `__at(0xD100) layout_probe_t probe;` with the matching `extern` in ui.h - and the cartridge
   answered that the object is at **$0000**: `probe.magic`, `off`, `probe_addr` and every field of
   the report read 0, while a spin loop incrementing `probe.frames` counted away, and the page at
   $D100 - written in a bring-up step through a literal address - read back the magic `0x4747`, the
   linker's `$C000` extent and its 7-byte length, and the counter. The placement did not take, the
   objects landed in the program's own image where a write is ignored, and the build said nothing:
   no warning, no link error, and the screens' tiles were correct in `frame({op:'verify'})`.

   So the pages are **addresses the code spells**, and every access is a cast of the constant to a
   pointer. A literal address cannot be ignored by a compiler, relocated by a link, folded to zero in
   a module that only declares a symbol, or resolved to the wrong object: there is one spelling and
   it is the number the emulator reads the page at. That is what makes the emulator's check the real
   one - read $D300 and the bytes are the staged map, the map the flush uploaded, and the state's 44
   packed card bytes add to 4 964.

   Two consequences the rest of the port honours:

   - these pages are in no area at all, so the crt0's `_DATA` clear does not reach them and they
     start as the RAM's power-up fill: the program clears what it reads (`probe_clear`, `fill_all`,
     the SAT's parked slots, and `game_create` writing every byte of the state);
   - the linker's extent is a measurement, not a comment: `gg_linkinfo_init` asks `sdld` for
     `s__DATA` and `l__DATA`, the probe publishes them, and the gate asserts the pages sit above the
     data and below the stack. Measured on this build: `_DATA` starts at $C000 and runs 7 bytes. */
#ifdef __SDCC
/* A pointer to the page, and the object on it, spelled from the constant. */
#define GG_PAGE_P(type, address) ((type *)(uint16_t)(address))
#define GG_PAGE(type, address) (*(type *)(uint16_t)(address))

/* The names the sources use, meaning the pages. On the cartridge build these are the constants:
   `screen_map_cells[i]` is an indexed write at $D300 + i, and `&game` folds to $DB00. */
#define screen_map_cells GG_PAGE_P(uint8_t, MAP_RAM)
#define staged_sat GG_PAGE_P(uint8_t, SAT_RAM)
#define probe GG_PAGE(layout_probe_t, PROBE_RAM)
#define game GG_PAGE(game_state_t, STATE_RAM)
#define ct GG_PAGE(layout_calltest_t, CALLTEST_RAM)
#endif

/* The staged sprite attribute table: the SAT layout the VDP wants, staged in RAM and uploaded
   once a frame. The layout is not one 256-byte block in VRAM - the Y bytes go to `$3F00` and the
   (X, tile) pairs to `$3F80` - so the staging mirrors **the VDP's** layout and the upload is two
   runs of port writes. A slot is hidden by Y = `$E0`, never by `$D0`: the renderer stops scanning
   slots the moment it sees a `$D0`, so a hidden slot in front of a live one would hide the rest. */
#define SAT_RAM 0xD000u
#define SAT_RAM_BYTES 256u

/* The staged name table: 32 columns x 28 rows, two bytes a cell - the tile index and the
   attribute byte - in the VDP's order, so a row is 64 contiguous bytes and the upload of a row is
   one address set and 64 writes. The screens write this and the flush sends it; the VDP is never
   the source of truth, which is what makes the whole matrix testable on a host. */
#define MAP_RAM 0xD300u
#define MAP_RAM_BYTES 1792u /* 32 * 28 * 2 */

/* The probe's page, and the room reserved for it: a probe that outgrows its page is a
   `_Static_assert` failure in the build, which is the right place to find it. */
#define PROBE_RAM 0xD100u
#define PROBE_PAGE_BYTES 512u
#define PROBE_MAGIC 0x4747u /* 'GG' */

/* The calling-convention probe's page: one page, pinned, for a module that reports into it. Its
   fields are **not** in the layout probe, and that is the rule the sibling port's state history
   taught: on this link a data global crosses a module boundary only as a pinned address, so a
   module's own report lives on its own page, at an address the gate knows. */
#define CALLTEST_RAM 0xDA80u

typedef struct {
    uint8_t a[2]; /* what arrived as the uint16_t: the caller spells 0x1234 */
    uint8_t b[4]; /* what arrived as the uint32_t: the caller spells 0x000000DE */
    uint8_t p[2]; /* what arrived as the game_state_t *: the caller spells the state's page */
    uint8_t done; /* the call happened, so this page is a measurement, not a power-up fill */
} layout_calltest_t;

/* The game state, pinned. The sibling SDCC port's measured trap is the reason, and it is a
   warning this port takes seriously rather than re-derives: **a plain cross-translation-unit data
   global is not resolved by that link** - the module that defines it plays its own `.bss` object
   and the modules that reference it play an object at `$0000`, the cartridge's own program bytes.
   The screens then draw `HEALTH 201/20 DECK 255` (201 is `0xC9`, a `ret`; 255 is the `0xFF`
   padding) while every predicate answers, `verified: true` holds, and the game is not there.

   So the state is annotated on **both** halves - the definition in `ui.c` and the `extern` in
   `ui.h` - which makes the address a compile-time constant in every module, and `play.c` reaches
   it through a **constant cast to a pointer**, never `&symbol` in a module that only *declares*
   the symbol: on the sm83 that expression folds to a literal zero. `probe.state_ptr` (play.c's
   cast) beside `probe.game_addr` (ui.c's `&game`) is the check that the two halves are one
   object; the day they disagree, the link gave the program two objects for one name. */
#define STATE_RAM 0xDB00u
#define STATE_RAM_BYTES 256u

/* The state's byte offsets, as numbers, because the emulator reads them as numbers. They are
   **published by the cartridge** - `probe.off`, below - and the gate compares what it publishes
   with this list; a documented offset the compiler disagrees with is a check that reads the wrong
   byte and prints a plausible number. The list is the two handhelds', unchanged: the state is 75
   bytes on both, because SDCC's 8-bit ports make an `enum` one byte. The SNES is **not** the same
   layout - 816-tcc sizes an `enum` as an `int`, so its state is 76 bytes (`snes/tools/abi_probe.sh`
   measures it) - and its port reads the state through the struct, so it never needs these numbers.
   `common/src/game/scoundrel_abi.h` states both layouts and asserts each on the compiler that owns
   it; the probe re-measures this one on the silicon, and `gg_probe.mjs` compares the two. */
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

/* The two `sizeof` facts that used to be asserted here are asserted in `scoundrel_abi.h`, under the
   same `__SDCC` guard, for all three cartridges - plus the widths the formatters print, plus the
   offset chain. `SC_ASSERT` is the C89 typedef-array form, because `_Static_assert` is not available
   to every compiler that builds this engine. */

/* The cartridge's report of its own layout, filled in at boot and pinned where the emulator can
   read it. Its numbers are the compiler's, not a comment's: `sizeof` taken on the target, and
   every field's address taken off the object, so a probe that disagrees with the OFF_* list is a
   build the checks fail out loud.

   `off_probe` is at the front of the page, right after `magic`, where an array needs no padding on
   any compiler, and **every field the gate asserts is read through it**. The reason is the
   sibling port's, and it is not hypothetical: SDCC packs a struct and a host compiler pads it, so
   the first `uint16_t` after an odd number of bytes sits one byte lower on the cartridge than in
   a host `offsetof` table, and a table written in a comment goes stale the day a field is added.
   Entries are 16-bit, because an 8-bit table truncated a `probe_size` of 267 to 11 on that port
   and every field after it was read in the wrong place, which is what made a working page read as
   a scribbled one for a whole session.

   The indices, in order:

     0 frames            1 paints             2 idle_frames     3 widest
     4 map_flush_bytes   5 sat_flushes        6 rows_dirty      7 rows_sent
     8 map_start_line    9 map_end_line      10 flush_entry_line 11 sat_entry_line
    12 flush_outside    13 tile_bytes        14 palette_bytes   15 probe_size
    16 state_size        17 status_size      18 map_ram         19 map_bytes
    20 sat_ram           21 probe_addr       22 map_addr        23 sat_addr
    24 game_addr         25 state_ptr         26 state_boot_match
    27 state_ptr_size    28 data_start       29 data_len        30 off (the state's offsets)
    31 state_health      32 state_deck_length 33 state_room_length
    34 state_seed        35 state_deck_sum    36 state_room_sum
    37 state_status      38 state_attached    39 state_engaged
    40 state_score       41 vblank_line       42 pad_last
    43 first_arg         44 have_snapshot     45 why             46 why_index
    47 map_dropped       48 sat_bytes         49 frames_ms_sum   50 map_overflow_bytes
    51 state_attached_byte  52 vblank_waits      53 vblank_spins     54 vblank_spin_last
    55 vblank_spin_max     56 vblank_status       57 sat_dirty
*/
#define PROBE_OFF_COUNT 58u

typedef struct {
    uint16_t magic;
    uint16_t off_probe[PROBE_OFF_COUNT];

    /* The sizes, as **this** compiler measured them: the number that says how big the page the
       gate reads has to be, and the number that says the OFF_* list is the cartridge's layout. */
    uint16_t probe_size;
    uint16_t state_size;
    uint16_t status_size;
    uint16_t off[14]; /* the OFF_* list, in its order */

    /* The addresses the code really uses, as it computes them. A placement annotation SDCC
       chooses to ignore leaves no trace in the object, so these are the only way to know that the
       map the gate reads at MAP_RAM is where `screen_map_cells` is. */
    uint16_t map_ram;
    uint16_t map_bytes;
    uint16_t sat_ram;
    uint16_t probe_addr;
    uint16_t map_addr;
    uint16_t sat_addr;
    uint16_t game_addr; /* ui.c's `&game` */
    uint16_t state_ptr; /* play.c's `(uint16_t)(uintptr_t)GS`, the pinned constant cast to a pointer */
    uint8_t state_boot_match; /* the two spellings name one object */
    uint8_t state_ptr_size;   /* sizeof(void *), which on this target is 2 */

    /* Where the linker put its data, measured: `gg_crt0.s` zeroes `_DATA` from `$C000`, and every
       pinned page above says it is clear of it. A page inside the data belongs to the linker. */
    uint16_t data_start;
    uint16_t data_len;

    /* The frame's account. The Game Gear has no blanking window the way the Game Boy does - a
       data-port write is not queued and not windowed - so what matters here is whether the
       update **finished inside the blanking**, and that is measured off the VDP's own counters:
       the scanline the flush entered on, the scanline the last byte left on, and a counter of the
       frames whose last byte landed after the beam was back in the picture. The cost in cycles is
       (end_line - start_line) * 228 + (end_cycle - start_cycle); the gate reads the pair. */
    uint16_t frames;
    uint16_t paints;      /* frames that sent map bytes */
    uint16_t idle_frames; /* frames that sent nothing: the redraw diff working */
    uint16_t widest;      /* widest text line the screens ever asked for */
    uint16_t map_flush_bytes;
    uint16_t sat_flushes;
    uint16_t sat_bytes;
    uint16_t rows_dirty; /* rows the staged map still owes the VDP: 0 = the screen is whole */
    uint16_t rows_sent;  /* rows the last flush sent */
    uint16_t tile_bytes; /* tile bytes uploaded (boot: the whole bank) */
    uint16_t palette_bytes;
    uint8_t map_start_line;
    uint8_t map_end_line;
    uint8_t flush_entry_line; /* where vblank_wait came back */
    uint8_t sat_entry_line;   /* where the SAT upload ran */
    uint16_t map_dropped;     /* rows marked dirty again because the flush ran out of blanking */
    uint16_t map_overflow_bytes; /* bytes a flush could not send, summed */
    uint16_t flush_outside;   /* frames whose last map byte left the blanking */

    /* What the engine built, published where the emulator can read it. The screens draw the
       state through the pinned constant; these are the same fields read the other way, by the
       module that creates the game. A screen that says "HEALTH 201" beside a `state_health` of 20
       is the drawing path reading somewhere else, and a diagnostic that shares the drawing's
       defect is worth nothing - so the gate reads these, and the screenshot, and the rules. */
    uint16_t state_health;
    uint16_t state_deck_length;
    uint16_t state_room_length;
    uint16_t state_seed;   /* the seed's low 16 bits the game was dealt from: every entry on this
                                  page is 16-bit, which is why the page answers a low half while the
                                  panel prints the engine's whole `uint32_t` (`sb_uint`, screen.c) */
    uint16_t state_deck_sum; /* the sum of the live deck's packed card bytes. With state_room_sum it
                                is the statement "the cartridge is playing a dealt game": a dealt
                                deck of 44 cards is 4 964, and a page nobody wrote is 44 copies of
                                whatever RAM came up with - measured on the sibling port, 60 890,
                                which is 44 bytes of 0xFF. */
    uint16_t state_room_sum;
    uint16_t state_status;
    uint16_t state_attached; /* player.attached_count, spelled as the member */
    uint16_t state_attached_byte;
                               /* the same field, spelled as the byte at the published offset, beside
                                  it because they are two spellings of one field and a port that
                                  disagrees between them is a screen drawing the wrong number. The
                                  sibling SDCC port measured exactly that - the member read one byte
                                  above the offset the same compiler published - so this target is
                                  asked the same question, and the pair is where the answer is. */
    uint16_t state_engaged;
    uint16_t state_score;    /* the two's-complement bits of the score a run ends on */

    /* Why the last frame repainted, and what the frame loop passed: 0 = the diff found nothing,
       1 = no snapshot yet (a boot or a screen change), 2 = a byte of the view snapshot moved,
       3 = the message moved. The counters say a screen is repainting; these say why, which is the
       difference between a bug to fix and a mystery. */
    uint8_t why;
    uint8_t why_index;
    uint8_t first_arg;
    uint8_t have_snapshot;

    /* The frame's own readings: the scanline the vblank flag was seen on, and the pad byte the
       frame acted on, so a scripted press can be traced to the frame that took it. */
    uint8_t vblank_line;
    uint8_t pad_last;

    /* The diff's inputs, published: the 24-byte view snapshot the screens compare, the message
       and its copy, and the row dirty list. This is what found the sibling port's busiest defect
       - a ROM repainting a screen that had not changed, five emulated frames a pass, while the
       host suite's idle test passed - and `why` said "no snapshot" with a flag that had been
       overwritten by the sprite upload. */
    uint8_t snap[24];
    uint8_t message[48];
    uint8_t snap_message[48];
    uint8_t row_dirty[28];

    /* The last frame's cost, in the unit the gate quotes: 60 Hz frames are not integral ms, so
       the pair is a sum over a run and a count, and a per-frame mean comes out of them. */
    uint16_t frames_ms_sum;

    /* The frame boundary's own account, from gg_runtime.c: the calls, the polls in total, the last
       and the worst call, and the `$BF` byte the status-flag path would have polled. These are the
       proof that the frame loop keeps time. `vblank_spins` is a **running total**, not a per-frame
       number, and it is a `uint16_t`, so it wraps: what a frame costs is the difference between two
       reads over a window of `vblank_waits` - measured 32 047 -> 61 606 over 400 idle frames, 74
       polls a frame - and a ratio of the two fields is a number for one window, never a rate. The
       per-frame numbers are `vblank_spin_last` and `vblank_spin_max`, and a `vblank_spin_last`
       sitting at the bound is a V-counter that stopped, which the port reports instead of parking
       the CPU. `vblank_status` is the evidence for why the flag is not the boundary on this
       hardware: bits 5 and 6 set, bit 7 clear, every frame, on a Game Gear image. */
    uint16_t vblank_waits;
    uint16_t vblank_spins;
    uint16_t vblank_spin_last;
    uint16_t vblank_spin_max;
    uint8_t vblank_status;

    /* The staged sprite table's own flag: 1 = the VDP is missing bytes the screens staged, which the
       next frame uploads, so an idle stretch reads 0 and a cursor move reads the frame that owes it. */
    uint8_t sat_dirty;
} layout_probe_t;

/* A host build - the suites - compiles the same sources, where a page is just an object with an
   address the compiler chose. The names are the same, so screen.c, play.c, ui.c and calltest.c are
   one source for both, and `MAP_RAM` in the cartridge is the host's `&screen_map_cells`: a fact about
   the build, published by the probe and never assumed by a check. */
#ifndef __SDCC
extern uint8_t screen_map_cells[MAP_RAM_BYTES];
extern uint8_t staged_sat[SAT_RAM_BYTES];
extern layout_probe_t probe;
extern game_state_t game;
extern layout_calltest_t ct;
#endif

/* The five owners of work RAM do not overlap. These are the layout facts SDCC folds at compile
   time: the constants, and the two `sizeof`s. They are **not** the ones that break - a placement
   annotation the compiler ignores, a page the linker's data is allocated across, and a field
   offset are link-time facts invisible to an assert, and each of those was found on the sibling
   port by reading the cartridge. The probe is the check for those; these are the guard rail. */
_Static_assert(SAT_RAM + SAT_RAM_BYTES <= PROBE_RAM, "the SAT page ends below the probe");
_Static_assert(PROBE_RAM + PROBE_PAGE_BYTES <= MAP_RAM, "the probe's page ends below the map");
_Static_assert(sizeof(layout_probe_t) <= PROBE_PAGE_BYTES, "the probe fits the page reserved for it");
_Static_assert(MAP_RAM + MAP_RAM_BYTES <= CALLTEST_RAM, "the staged map ends below the calltest page");
_Static_assert(CALLTEST_RAM + sizeof(layout_calltest_t) <= STATE_RAM,
               "the calltest page ends below the state");
_Static_assert(STATE_RAM + sizeof(game_state_t) <= 0xDDF0u,
               "the state ends below the stack: SP starts at $DFF0 and grows down, and a frame's "
               "locals are at most a few dozen bytes");
_Static_assert((SAT_RAM & 0xFFu) == 0u, "the SAT page is page aligned, so its end is knowable");
_Static_assert((PROBE_RAM & 0xFFu) == 0u, "the probe is page aligned");
_Static_assert((MAP_RAM & 0xFFu) == 0u, "the map is page aligned");
_Static_assert((STATE_RAM & 0xFFu) == 0u, "the state is page aligned");
_Static_assert(SAT_RAM >= 0xD000u,
               "every pinned page is above the linker's data, whose extent the probe publishes: a "
               "pinned page inside it belongs to the linker, and the map upload writes tile "
               "numbers straight through whatever the linker placed there");

/* The visible grid, in the same names the screens use, and the arithmetic that says the layout
   fits the LCD: 20 columns by 18 rows, the whole window, at name-table column 6, row 3. */
_Static_assert(VIS_COLS * 8u == 160u && VIS_ROWS * 8u == 144u, "the grid is the window");
_Static_assert(VIS_COL0 + VIS_COLS <= MAP_COLS, "the visible columns are inside the name table");
_Static_assert(VIS_ROW0 + VIS_ROWS <= MAP_ROWS, "and so are the rows");

#endif /* GG_LAYOUT_H */
