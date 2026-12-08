#ifndef SCOUNDREL_UI_H
#define SCOUNDREL_UI_H

#include <snes.h>

/* Named from the project root: see the note in ui.c. */
#include "src/game/game.h"

#define SCREEN_TITLE 0
#define SCREEN_ROOM 1
#define SCREEN_OVER 2

/* Card band layout, declared here so the headless tests assert the positions
   the UI actually uses: 4 cards of 4x4 16x16 tiles (64x64 px) at y 32..95
   filling the screen width, the cursor sprite in the gap below them (rows
   12..13), and the slot labels under that. Nothing the sprites draw is
   covered by text. */
#define CARD_TILES 16                   /* 4x4 tiles per card */
#define CARD_FACE 5                     /* the 2x2 face sits at 5,6,9,10 */
#define CARD_X(i) ((i) * 64)
#define CARD_Y 32
#define CARD_BAND_ROWS 10               /* text rows 4..13 belong to the sprites */
#define SPRITE_CURSOR (ROOM_SIZE * CARD_TILES)
#define SPRITE_COUNT (SPRITE_CURSOR + 1)
/* The sprite tile grid is 16 tiles wide, so a 16x16 tile is not four
   consecutive tiles: the hardware reads grid slots p, p+1, p+16, p+17. Eight
   16x16 tiles share a pair of grid rows, so tile N is addressed by
   p = (N/8)*32 + (N%8)*2. That p is the gfxoffset to pass to oamSet: the SDK's
   own AnimatedSprite example uses sprTiles = {0,2,4,...,14,32} for exactly this
   layout, and snes/tools/check_art.py proves the .pic layout against gfx4snes. */
#define SPRITE_TILE(n) (u16)(((n) >> 3) * 32 + ((n) & 7) * 2)
/* OAM ids are byte offsets into a table of 4-byte entries, not sprite numbers:
   sprite n is id n*4. Passing plain numbers writes half an entry into the
   neighbouring sprite, which is what scattered the cards on screen. Every
   PVSnesLib example that uses more than one sprite multiplies by 4 (the
   breakout and superscope examples use `i * 4` / `i << 2`). */
#define SPRITE_ID(n) (u16)((n) * 4)

/* The text layer is the 32x32 tile map: 32 columns of 8 px, 32 rows of 8 px.
   Lines keep a one-column margin on both sides, so the widest line the UI
   prints is 30 columns; the headless tests assert nothing reaches the last
   column, which is what "text falling off the side" looks like on screen. */
#define TEXT_COLS 32
#define TEXT_MAX_LINE 30
/* Attached monsters are listed five to a row (columns 9..27); the rest is a
 * count, so the row cannot run off the edge with a deck full of them. */
#define ATTACHED_LISTED 5

/* The parchment fade, in ui.h for the same reason the card band is: the headless
   tests walk the fade step by step and must count the same steps the UI does.
   The fade is the CRT burn-in mitigation - the pale gold the card backgrounds
   are filled with breathes out and back in through its palette entry, once every
   PARCH_PERIOD frames, down to PARCH_DIM/16 of its brightness and back. */
#define PARCH_PERIOD 8   /* frames per fade step */
#define PARCH_STEPS 16   /* the fade's resolution, in 16ths of brightness */
#define PARCH_DIM 6      /* the dimmest step the fade reaches */
#define PARCH_RANGE (PARCH_STEPS - PARCH_DIM)

/* One UI step: apply one frame of controller input, then render.
 * The UI owns no rules — every decision goes to the engine in ../../game. */
void ui_init(void);
void ui_frame(u16 pad);

/* Accessors for the headless UI tests. */
u8 ui_screen(void);
u8 ui_cursor(void);
const game_state_t *ui_game(void);

#endif
