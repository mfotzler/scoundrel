/* ui.h - the port's entry point, and the loop that never returns. */

#ifndef GB_UI_UI_H
#define GB_UI_UI_H

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h"

/* The game, at the fixed WRAM address the layout header names (gb_layout.h: the WRAM contract,
 * page by page). A scripted playthrough reads the engine's fields there - health at GAME_RAM, the
 * room at GAME_RAM+16, the deck at GAME_RAM+21, the score at GAME_RAM+67, the state's layout as
 * the compiler built it at PROBE_RAM - which is the Game Boy answer to the SNES port's fixed RAM:
 * a manifest needs the state to be somewhere knowable, and the probe is what makes "knowable"
 * mean checked. */
extern GB_AT(GAME_RAM) game_state_t game;

/* The layout report (gb_layout.h): the state's sizes, every field's offset, the pinned pages, and
 * the frame count. Filled in at boot, read by the emulator checks, used by nothing in the game. */
extern GB_AT(PROBE_RAM) layout_probe_t probe;

/* The frame's sprite bytes, pinned at OAM_SRC_RAM: the OAM DMA's source page. The runtime's
 * `shadow_oam` at $C100 is not used, because SDCC allocates .bss across that page. */
extern GB_AT(OAM_SRC_RAM) uint8_t oam_src[OAM_SRC_BYTES];

/* Publish the frame count. Called once per frame from ui_run, after the drawing. */
void ui_probe_report(void);

/* Boot the LCD, put the tile pool in VRAM, and run the game. */
void ui_run(void);

#endif /* GB_UI_UI_H */
