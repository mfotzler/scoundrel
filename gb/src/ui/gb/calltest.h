/* calltest.h - see calltest.c: a probe of the calling convention across a module boundary. */

#ifndef GB_UI_CALLTEST_H
#define GB_UI_CALLTEST_H

#include <stdint.h>

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h"

/* The report lives on its own pinned page: gb_layout.h's `layout_calltest_t` is its layout, and the
 * emulator reads it at `CALLTEST_RAM`. No header declares the object, because nothing outside
 * calltest.c names it - on this link a module that only declares a data global reads it from address
 * $0000, so a shared name here would be a report copied out of the cartridge's own program. */

void calltest(uint16_t a, uint32_t b, game_state_t *p);

#endif
