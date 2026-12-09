/* screen.h - what the Game Gear shows, and the knobs the tests turn.

   The rules are not in here. Every value on the screen is read from a `game_state_t` through the
   engine's fields and predicates, and every button press becomes an engine call in ui.c; this
   module draws what the state says and nothing more. That is the SNES port's boundary, kept, and
   the Game Boy port's, kept again.

   Everything is staged in RAM - `screen_map_cells`, the 32×28 name table two bytes a cell, and
   `staged_sat`, the sprite attribute table in the layout the VDP reads: Y at [slot], the (X, tile)
   pairs at [0x80 + slot*2], the order and strides of $3F00 and $3F80 - and
   reaches the hardware
   only inside `screen_flush()`, the one place allowed to touch VRAM. Redraw is diffed:
   `screen_redraw()` compares a snapshot of every field the screens show and paints nothing when
   none of them moved, so a frame of a player doing nothing costs the sprite upload and no tile
   writes. The suite asserts exactly that, on the byte counts.

   The window is the geometry this port is built around: a 256×192 framebuffer of which the Game
   Gear's LCD shows the centred 160×144, so the layout is 20 columns by 18 rows at name-table
   column 6, row 3 - the same grid the Game Boy port lays out, which is why every wording
   assertion in the suite carries over unchanged.
*/

#ifndef GG_UI_GG_SCREEN_H
#define GG_UI_GG_SCREEN_H

#include <stdint.h>

#include "gg_hardware.h"
#include "src/game/game.h"
#include "src/ui/gg/gg_layout.h" /* the page addresses: on the cartridge these names are the pages */

/* The map upload's per-frame budget, in the unit the hardware settles this: rows, of 64 bytes
   each.

   On the Game Gear a data-port write is honoured at every scanline - there is no PPU window that
   discards it, the way the Game Boy's STAT modes do - so nothing is queued and nothing is dropped.
   What an update that runs long costs is **tearing**: the beam overtakes the writes and draws a
   screen new at the top and old at the bottom, for one frame. The budget bounds that, and its
   number is measured off the cartridge, not chosen.

   The measurement, from the probe page on a played game: the frame's sprite-plane upload leaves the
   flush entering the map rows at line **207**, and the rows leave at a rate of about **0.30
   scanlines per port write** - the flush that sent two rows ran 207 to 246, 39 lines for 128
   writes, and the frame's 18 sprite-and-address writes ran 193 to 207. The blanking is lines
   192..261, so from 207 there are 54 lines of room: about 180 writes. Two rows cost 134. Four rows
   cost 268 - 80 lines - and the cartridge said so: with a four-row budget `flush_outside`, the
   count of frames whose last byte landed back in the picture, grew by four on every screen change,
   4 at the boot, 8 after the room was dealt, 20 after a run that ended in three fights.

   Two rows is the budget that clears it: 134 writes, 39 lines, the last byte at 246 with the
   blanking ending at 261, and `flush_outside` stops growing. A screen change - the whole 18-row
   window, which is what a room deal is - then takes nine frames to arrive, which on a game where
   every frame is a decision is invisible, and a row the budget leaves behind stays on the dirty
   list and goes next frame, which `map_dropped` counts. The host suite's streamed-repaint test is
   what proves the stream finishes; the probe's scanline pair is what proves it fits. */
#define ROWS_PER_FLUSH 2u

/* The sprite upload's cost, in port writes: the whole table - 64 Y bytes at $3F00, then 64 (X, tile)
   pairs at $3F80. That is the boot's, with the display off, and what parks all 64 slots. */
#define SAT_WRITES 192u

/* What a frame spends on the sprite plane when the cursor moved: the live slots, Y plus the (X,
   tile) pair, three writes a slot. The port draws four sprites, so 12 writes against the whole
   table's 192 - and 0 when nothing moved, because the table is staged and the 60 parked slots never
   need refreshing. Measured, those 18 writes of the address setup and the Y/pair runs cost 14
   scanlines (193 to 207), which is a fifth of the blanking the map rows spend, so the frame pays it
   only when there is a cursor to move. */
#define SAT_WRITES_LIVE (CURSOR_SPRITES * 3u)

/* A card is 5 tiles wide and 5 tall: rank and suit letter in the top row, a 16x16 centre icon
 * below it, a frame around them. Four of them fill the window's 20 columns exactly, so there is
 * no camera, no scroll and no packing to solve. */
#define CARD_TILE_W 5u
#define CARD_TILE_H 5u
#define CARD_BAND_ROW 5u /* the tile row the cards start on */

/* Rows, so the layout is one list a reader can picture - and the same list the Game Boy port
 * keeps, because the window is the same size. */
#define ROW_HEALTH 0u  /* HEALTH 20/20 DECK 40 - the widest line, exactly 20 */
#define ROW_WEAPON 1u  /* WEAPON JS TAKEN 13 - a card named as its face names it */
#define ROW_POTION 2u  /* POTION READY      NEED <5 */
#define ROW_MODE 10u   /* the weapon-mode strip, the one line the UI owns */
#define ROW_ROOM 11u   /* ENGAGED: 5H 7S 9D - the room's engagement list */
#define ROW_MESSAGE 12u /* two lines, wrapped at the screen width */
#define ROW_HELP 15u   /* the key legend */

/* The cursor is four 8x8 sprites, one at each corner of the pointed card. The VDP's limit is 8
 * sprites on a scanline and 64 slots, and this spends 4 slots on 2 rows - 2 per row. */
#define CURSOR_SPRITES 4u

typedef enum {
    SCREEN_TITLE = 0,
    SCREEN_ROOM = 1,
    SCREEN_GAME_OVER = 2 /* screen_result() says which ending */
} screen_t;

/* Once at boot: blank the map, park the sprite slots, and put the tile bank and the palette in the
 * VDP with the display off (8 KB and 64 bytes: the only transfers of their size the port makes,
 * and none of them is inside a frame). */
void screen_init(const uint8_t *tile_data, uint16_t tile_bytes, const uint8_t *palette);

screen_t screen_current(void);
uint8_t screen_result(void); /* GAME_WON / GAME_LOST once the game is over */

/* Switch screens and paint the new one from `state`. The screens never keep a copy of the state:
 * the caller hands it in, every time, which is what keeps a screen from showing a stale room. */
void screen_show(screen_t which, const game_state_t *state, uint16_t seed);

/* Paint the state's numbers, cards, weapon, engagement list and message. Returns 1 when something
 * the screens show moved and the map was rewritten, 0 when nothing did (the frame is sprites
 * only). `first` forces a full paint. */
uint8_t screen_redraw(const game_state_t *state, uint8_t first);

/* Publish the staged frame: the vblank, the sprite attribute table, then the name table's dirty
 * rows. The one place in the port that writes VRAM. */
void screen_flush(void);

/* What the player is pointing at, in room slots. */
uint8_t screen_room_cursor(void);
void screen_room_cursor_set(uint8_t slot);

/* The weapon-mode toggle: button 2 flips it and button 1 then engages with the weapon. The UI owns
 * this - it is not a rule, and engage_card() takes the choice as an argument - so the screen is
 * told, and shows a strip under the cards while it is on. */
void screen_weapon_mode(uint8_t on);
uint8_t screen_weapon_mode_on(void);

/* The message line: every action's outcome and every refusal, wrapped to the screen width by the
 * screen (a refusal has to say why). The text is stored verbatim for the tests to pin. */
void screen_say(const char *text);
const char *screen_message(void);

/* ── diagnostics: for the host suite, and for a debugger reading work RAM ─────────────────── */
/* The staged name table and the staged sprite attribute table are declared in gg_layout.h: on the
   cartridge they are the pages at MAP_RAM and SAT_RAM, spelled from the constants, and on a host
   build they are the arrays the suite owns. The layout probe publishes the addresses the code
   computes, and the emulator reads the pages at those numbers. */
#include "src/ui/gg/gg_layout.h"

/* The staged cell's tile, in visible coordinates: column 0 is name-table column 6, row 0 is
 * name-table row 3. This is the translation a test wants - a face asserts a tile number, not a
 * byte offset - and the only place that does it. */
uint8_t screen_map_tile(uint8_t row, uint8_t col);
uint8_t screen_sat_y(uint8_t slot);
uint8_t screen_sat_x(uint8_t slot);
uint8_t screen_sat_tile(uint8_t slot);
const uint8_t *screen_map(void); /* the staged name table, bytes, as the VDP will get it */
const uint8_t *screen_sat(void); /* the staged sprite attribute table, 256 bytes */
uint8_t screen_rows_dirty(void); /* rows the staged map still owes the VDP: 0 = the screen is whole */
uint16_t screen_map_bytes(void); /* map bytes VRAM took on the last flush (0 when idle) */
uint16_t screen_sat_flushes(void); /* frames that uploaded the sprite plane: the frame-rate proof */
uint8_t screen_sat_dirty(void);    /* the staged table has bytes the VDP does not have yet */
uint16_t screen_sat_bytes(void);  /* port writes they cost: 192 apiece */
uint16_t screen_tile_bytes(void);  /* tile bytes uploaded (boot: the whole bank) */
uint16_t screen_palette_bytes(void);

/* A card's suit as a tile: TILE_SPADE, TILE_HEART, TILE_DIAMOND, TILE_CLUB. The suite reads the
 * faces back with it, so the mapping the screens use is not a secret they keep from the tests. */
uint8_t suit_tile(uint8_t card);

/* A card's suit as the letter the screens spell the top row with: 'H', 'D', 'S', 'C'. The face
 * reads "2H", "10S", "KC" - the same letters the legend, the HUD and the engagement list use, so a
 * card says its kind in the alphabet the player is already reading. */
char suit_letter(uint8_t card);

/* A card's rank as its face spells it: 'A', "2".."10", 'J', 'Q', 'K'. The court cards are letters
   because a face is read at a glance and a 13 is a number to look up. */
void card_rank_face(uint8_t card, char *out, uint8_t cap);

/* A card named the way a face names it: rank as A / 2..10 / J / Q / K, then the suit's letter -
   "10S", "AC", "--" for no card. Every line that points at a card says it this way, so the weapon
   strip, the engagement list, the card that ended a run and the face in the room all spell the same
   card. The suite reads the faces back with the same rule. */
void card_face(uint8_t card, char *out, uint8_t cap);

/* That letter as the tile that draws it **in the kind's colour**: hearts red, diamonds gold,
 * spades ink, clubs green. The background has one palette, so a colour is a tile, and these four
 * are the glyph set's own H, D, S, C drawn in the colour of the kind the rules give the suit. */
uint8_t suit_letter_tile(uint8_t card);

/* A card's centre icon as its BASE tile: the 16x16 icon is four tiles - base, base+1, base+2,
 * base+3, in the order top-left, top-right, bottom-left, bottom-right. A suit for a monster, the
 * weapon, the potion. The suite reads the faces back through this, all four cells. */
uint8_t centre_tile(uint8_t card);

uint8_t screen_widest(void);
uint8_t screen_line_overflow(void); /* lines that asked for more columns than the window has */

/* The row's text, read back out of the tile numbers: the suite pins wording with it, and it proves
 * the glyph mapping round-trips (a tile that is not a glyph reads as '.'). One buffer, so compare
 * one row at a time. */
const char *screen_line_text(uint8_t row);

#endif /* GG_UI_GG_SCREEN_H */
