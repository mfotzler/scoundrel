/* play.h - the UI's decisions: what a button does, what the screen says about it.

   Split from ui.c on purpose. Everything a player can do - start a game, move the cursor, engage
   with or without the weapon, avoid, toggle the weapon mode, and the message each of those leaves
   - is here, written against the shim, with no hardware in it. That is what lets the host suite
   (`gamegear/test/test_ui.c`) play the game end to end and assert on the tiles it draws; the
   cartridge side (ui.c) is left with the VDP, the pads and the PSG, which is all of it that cannot
   be tested without a Game Gear.

   The rules are not here either: every action is an engine call (engage_card, avoid_room,
   complete_room), and every permission is an engine predicate. The one thing the UI decides for
   itself is which refusals to announce before the engine is reached, and why.
*/

#ifndef GG_UI_PLAY_H
#define GG_UI_PLAY_H

#include <stdint.h>

#include "src/game/game.h"

/* Take the state to play with. The cartridge hands in the one ui.c owns (ui.h: pinned, and the
 * probe publishes what it holds); a test hands in a plain struct. The pointer is the only way in:
 * nothing here hardcodes an address, which is what lets the suites run the same file on a host, and
 * is why the probe's state numbers are read through the pointer the screens draw from. */
void play_boot(game_state_t *state);

/* The pad as it is this frame, in the packed layout (gg_shim.h: UP DOWN LEFT RIGHT B1 B2 START).
 * Edges are detected here, so a held button fires once. */
void play_pad(uint8_t pad);

/* End of frame: repaint if the view moved, publish the frame. Advances the frame counter the seed
 * is taken from. */
void play_frame(void);

game_state_t *play_state(void);
uint16_t play_seed(void);
uint16_t play_frames(void);
uint8_t play_weapon_mode(void);

#endif /* GG_UI_PLAY_H */
