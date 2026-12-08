/* ui.h - the port's entry point, and the loop that never returns. */

#ifndef GB_UI_UI_H
#define GB_UI_UI_H

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h"

/* The game, at the fixed WRAM address the layout header names (gb_layout.h: the WRAM contract,
 * page by page). A scripted playthrough reads the engine's fields there - health at $C700, the
 * room at $C710, the deck at $C715, the score at $C744 - which is the Game Boy answer to the SNES
 * port's fixed RAM: a manifest needs the state to be somewhere knowable. */
extern GB_AT(GAME_RAM) game_state_t game;

/* Boot the LCD, put the tile pool in VRAM, and run the game. */
void ui_run(void);

#endif /* GB_UI_UI_H */
