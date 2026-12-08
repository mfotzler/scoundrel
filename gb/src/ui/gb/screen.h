/* screen.h - what the Game Boy shows, and the knobs the tests turn.

   The rules are not in here. Every value on the screen is read from a `game_state_t` through the
   engine's fields and predicates, and every button press becomes an engine call in ui.c; this
   module draws what the state says and nothing more. That is the SNES port's boundary, kept.

   Everything is staged in RAM - `screen_map()`'s tile map, `screen_oam()`'s sprite table - and
   reaches the hardware only inside `screen_flush()`, the one place allowed to touch VRAM. Redraw
   is diffed: `screen_redraw()` compares a snapshot of every field the screens show and paints
   nothing when none of them moved, so a frame of a player doing nothing costs the OAM DMA and no
   tile writes. The suite asserts exactly that, on the byte counts.
*/

#ifndef GB_UI_SCREEN_H
#define GB_UI_SCREEN_H

#include <stdint.h>

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h" /* GB_AT and MAP_RAM, for the staged map's declaration */

/* The visible window is 20x18 tiles; the map is 32x32 and only that corner is ever uploaded. */
#define GB_COLS 20u
#define GB_ROWS 18u
#define GB_SCREEN_PX_W (GB_COLS * 8u)  /* the visible screen, in pixels: the map's visible corner */
#define GB_SCREEN_PX_H (GB_ROWS * 8u)
#define GB_MAP_COLS 32u
#define GB_MAP_ROWS 32u

/* A card is 5 tiles wide and 5 tall: rank in two glyph cells, a suit silhouette in one, a frame
 * around them. Four of them fill the screen exactly, 4 * 5 = 20 columns, so there is no camera,
 * no scroll and no packing to solve. */
#define CARD_TILE_W 5u
#define CARD_TILE_H 5u
#define CARD_BAND_ROW 5u          /* the tile row the cards start on */

/* Rows, so the layout is one list a reader can picture. */
#define ROW_HEALTH 0u             /* HEALTH 20/20 DECK 40 - the widest line, exactly 20 */
#define ROW_WEAPON 1u             /* WEAPON 11C TAKEN 13 */
#define ROW_POTION 2u             /* POTION READY      NEED <5 */
#define ROW_MODE 10u            /* the weapon-mode strip, the one line the UI owns */
#define ROW_ROOM 11u              /* ENGAGED: 5H 7S 9D - the room's engagement list */
#define ROW_MESSAGE 12u           /* two lines, wrapped at the screen width */
#define ROW_HELP 15u              /* the key legend */

/* The cursor is four 8x8 sprites, one at each corner of the pointed card: 40 sprites and 10 per
 * scanline is the budget, and this spends 4 of each. */
#define CURSOR_SPRITES 4u

typedef enum {
    SCREEN_TITLE = 0,
    SCREEN_ROOM = 1,
    SCREEN_GAME_OVER = 2          /* screen_result() says which ending */
} screen_t;

/* Once at boot: blank the map, park the sprites, and put the tile pool in VRAM with the LCD off
 * (4 KB, the only mid-frame-sized transfer the port makes, and it is not mid-frame). */
void screen_init(const uint8_t *tile_data, uint16_t tile_bytes);

screen_t screen_current(void);
uint8_t screen_result(void);      /* GAME_WON / GAME_LOST once the game is over */

/* Switch screens and paint the new one from `state`. The screens never keep a copy of the state:
 * the caller hands it in, every time, which is what keeps a screen from showing a stale room. */
void screen_show(screen_t which, const game_state_t *state, uint16_t seed);

/* Paint the state's numbers, cards, weapon, engagement list and message. Returns 1 when
 * something the screens show moved and the map was rewritten, 0 when nothing did (the frame is
 * sprites only). `first` forces a full paint. */
uint8_t screen_redraw(const game_state_t *state, uint8_t first);

/* Publish the staged frame: vblank, the OAM DMA, then - only if the map was painted - the 18
 * visible rows. */
void screen_flush(void);

/* What the player is pointing at, in room slots. */
uint8_t screen_room_cursor(void);
void screen_room_cursor_set(uint8_t slot);

/* The weapon-mode toggle: Select flips it and A then engages with the weapon. The UI owns this -
 * it is not a rule, and engage_card() takes the choice as an argument - so the screen is told,
 * and shows a strip under the cards while it is on. */
void screen_weapon_mode(uint8_t on);
uint8_t screen_weapon_mode_on(void);

/* The message line: every action's outcome and every refusal, wrapped to the screen width by
 * the screen (a refusal has to say why). The text is stored verbatim for the tests to pin. */
void screen_say(const char *text);
const char *screen_message(void);

/* ── diagnostics: for the host suite, and for a debugger reading WRAM ─────────────────── */
/* The staged map itself, pinned at MAP_RAM. It is declared here with the annotation and the exact
   size, as gb_runtime.h declares `shadow_oam` (`extern __at (0xC100) uint8_t shadow_oam[160];`),
   and defined in screen.c with the same annotation and the same size. SDCC rejects the pair when
   they disagree - "extern definition for `screen_map_tiles' mismatches with declaration" - and an
   unsized `extern uint8_t a[];` against an annotated definition is one of the ways to disagree.
   The layout probe reports the address the code uses, which is how the emulator check knows the
   pin took. */
extern GB_AT(MAP_RAM) uint8_t screen_map_tiles[MAP_RAM_BYTES];
const uint8_t *screen_map(void);   /* GB_MAP_COLS * GB_MAP_ROWS tile numbers, staged */
const uint8_t *screen_oam(void);   /* 160 staged sprite bytes, 4 per sprite: Y X tile attr */
uint16_t screen_map_bytes(void);   /* tile bytes VRAM took on the last flush (0 when idle) */
uint16_t screen_oam_flushes(void); /* OAM DMA count since boot */
uint16_t screen_tile_bytes(void);  /* tile-data bytes uploaded (boot: the whole pool) */
/* A card's suit as a tile: TILE_SPADE, TILE_HEART, TILE_DIAMOND, TILE_CLUB. The suite reads the
 * faces back with it, so the mapping the screens use is not a secret they keep from the tests. */
uint8_t suit_tile(uint8_t card);

uint8_t screen_widest(void);

/* How many lines asked for more columns than the screen has. A line that overflows is not
 * truncated with a sign: the text simply stops, which reads as a typo in the wording. The suite
 * runs the screens over many states and asserts this stays 0, so a longer string added later
 * fails a test instead of quietly losing its last word. */
uint8_t screen_line_overflow(void);       /* widest text line the screens ever asked for */

/* The row's text, read back out of the tile numbers: the suite pins wording with it, and it
 * proves the glyph mapping round-trips (a tile that is not a glyph reads as '.'). One buffer,
 * so compare one row at a time. */
const char *screen_line_text(uint8_t row);

#endif /* GB_UI_SCREEN_H */
