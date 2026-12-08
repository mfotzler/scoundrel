/* ui.h - the port's entry point, and the loop that never returns. */

#ifndef GB_UI_UI_H
#define GB_UI_UI_H

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h"

/* The game, in the linker's data: the state is deliberately not pinned (gb_layout.h: `__at` is
 * sound only for a variable one translation unit touches, and annotated pairs leave the modules
 * with two objects). The pointer is the only way in - play.c plays through it, the screens draw
 * through it - and a scripted playthrough asks the cartridge for the numbers, from the probe's
 * `state_health` and its neighbours, which play.c fills through that same pointer. That is the
 * Game Boy answer to the SNES port's fixed RAM: the addresses the manifest reads are the ones the
 * cartridge publishes and the emulator can check, and the probe is what makes them checked. */
extern game_state_t game;

/* The layout report (gb_layout.h): the state's sizes, every field's offset, the pinned pages, and
 * the frame count. Filled in at boot, read by the emulator checks, used by nothing in the game. */
extern GB_AT(PROBE_RAM) layout_probe_t probe;

/* Publish the frame count. Called once per frame from ui_run, after the drawing. */
void ui_probe_report(void);

/* Boot the LCD, put the tile pool in VRAM, and run the game. */
void ui_run(void);

#endif /* GB_UI_UI_H */
