/* gb_layout.h - where the cartridge's work RAM goes, stated once.

   The SNES port pins its RAM the same way (snes/src/ui/snes/ui.h: RAM_BASE, STATE_OFF, the tile
   buffer, the sprite cache). The Game Boy asks for the same discipline for a sharper reason: the
   runtime already pins `shadow_oam` at $C100, because an OAM DMA latches only the **page** of its
   source address and copies 160 bytes from `$XX00` - so the runtime's array has to be page aligned,
   and everything the linker places next starts at $C1A0. A second pinned array that guesses at a
   free address lands exactly there, and the collision is silent: two owners, one memory, and a
   screen drawn over the game's state.

   So every WRAM array big enough to matter is pinned here, page by page, and the small statics are
   left to the linker, which packs them in the pages that stay free.

     $C000-$C1FF  WRAM0: the linker's .data/.bss (the text buffers, the snapshot, the counters - a
                  few hundred bytes; the runtime's OAM shadow takes the top of this page range)
     $C100-$C19F  shadow_oam - the runtime's, page aligned for the DMA (gb_runtime.c)
     $C200-$C5FF  the staged BG map: 32x32 tile numbers (screen.c)
     $C700-$C74C  the game state (ui.c)

   A scripted playthrough reads the state at GAME_RAM; a legal state there (full health, a full
   deck, nothing engaged) is what proves the layout, because a colliding map write trashes it.
*/

#ifndef GB_LAYOUT_H
#define GB_LAYOUT_H

#include <stdint.h>

#include "src/game/game.h"

/* The OAM mirror, pinned by the runtime. The DMA reads the page it lives on, so it is $C100 and
   not one byte lower: gb_runtime.c owns it, this names it. */
#define OAM_SHADOW_RAM 0xC100u

/* The staged BG map: the 32x32 tile map the screens write and screen_flush uploads. */
#define MAP_RAM 0xC200u
#define MAP_RAM_BYTES (32u * 32u)

/* The game state. Above the map, and on a page of its own with room to grow. */
#define GAME_RAM 0xC700u

/* SDCC's placement annotation, and nothing, on a host build: the suites compile these same
   sources, and a host C compiler has no use for a fixed address.

   The test is `__SDCC`, which is the macro SDCC's preprocessor defines (probed: it defines
   `__SDCC`, and not `SDCC` nor `SDCC_sm83`). Getting this test wrong is not a compile error - the
   annotation silently becomes nothing, the arrays float into .bss, and the layout above is a
   document about a layout the cartridge does not use. */
#if defined(__SDCC)
#define GB_AT(address) __at(address)
#else
#define GB_AT(address)
#endif

/* The three owners of WRAM do not overlap, and each is a whole number of pages except the state,
   which is 76 bytes and stays on the page it starts. */
_Static_assert(MAP_RAM >= OAM_SHADOW_RAM + 160u, "the map starts above the OAM shadow");
_Static_assert(GAME_RAM >= MAP_RAM + MAP_RAM_BYTES, "the state starts above the map");
_Static_assert(GAME_RAM + sizeof(game_state_t) <= 0xC800u, "the state stays inside its page");
_Static_assert(GAME_RAM + sizeof(game_state_t) <= 0xD000u, "the state stays in WRAM");
_Static_assert((MAP_RAM & 0xFFu) == 0u, "the map is page aligned, so its end is knowable");
_Static_assert((GAME_RAM & 0xFFu) == 0u, "the state is page aligned, so the DMA cannot reach it");

#endif /* GB_LAYOUT_H */
