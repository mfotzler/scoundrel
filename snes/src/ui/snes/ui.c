/*---------------------------------------------------------------------------------
    Scoundrel SNES UI — screen state machine, rendering, input mapping.

    No game rules live here: every rule question is asked of the engine in
    ../../game. main.c supplies the hardware loop; this file is testable
    headlessly against the mock SDK in ../../test/mock.

    Frame cost matters on real hardware: the PVSnesLib VBlank handler flushes
    the whole text map to VRAM whenever it is marked dirty, so the UI redraws
    only when the visible state actually changes, and it writes tiles directly
    into the map instead of going through consoleDrawText (which runs vsprintf
    for every single line).

    Cards are sprites, not text. The VBlank ISR copies the sprite table to the
    PPU for free, so a card costs sixteen 16x16 sprites (4x4 tiles: frame plus
    a 2x2 face) and moving the cursor is a single coordinate write. Tile numbers
    come from snes/assets/art.h, generated with the sheet by tools/make_art.py.

    The dungeon the cards are played in is the text layer itself. Its wall tiles
    are the font's own never-printed glyphs - the same 16 KB block BG1 addresses,
    because a map cell names its tile with eight bits and the font owns all 256
    of those numbers - uploaded right after the font by ui_init, over the
    font's ASCII 160..255. They share the palette the text prints in (its index
    0 is the mortar between the bricks, index 1 the ink), and they share
    scr_txt_font_map: ui.c paints the wall into it and the screens print their
    lines over it, so a cell is either a glyph or a piece of wall and the text
    never floats on a flat color the wall has to cover.

    Controls:
      D-pad   move the card cursor
      A       engage the selected card
      X       engage the selected monster using the equipped weapon
      B       avoid the room
      Start   start / restart
---------------------------------------------------------------------------------*/
#include <string.h>

/* Every project header is named from the project root, which is the directory both builds compile
   from: the SDK's rules (which add the root to the include path) and romdev, whose build flattens
   the sources into one directory and so cannot follow a `../` out of it. */
#include "src/game/cards.h"
#include "src/game/deck.h"
#include "src/game/game.h"
#include "assets/art.h"
#include "assets/wall.h"
#include "ui.h"

/* scr_txt_font_map layout is the one the text console uses: two bytes per
   tile — tile index, then the attribute byte. The font's first glyph is
   space, so a character's tile index is its ASCII code minus 32. The
   attribute must match consoleInitDefaultText(palnum): (palnum << 4) |
   priority bit. */
#define TXT_PALNUM 0
#define TXT_ATTR (u8)((TXT_PALNUM << 4) | (1 << 5))
#define MAP_ROW 64 /* bytes per map row: 32 tiles * 2 bytes */
#define FIRST_GLYPH 32
#define MESSAGE_SIZE 40

/* The wall tiles and the palette the text is printed in, linked in by
   snes/dungeon_data.asm from assets/dungeon.pic (tools/make_art.py writes it).
   The tiles go in behind the font in the block BG1 addresses; the palette is
   the one TXT_PALNUM selects, so it is uploaded here and not by main.c. */
extern unsigned char dungeon_til[];

/* Text column under each card (8 px per text column). The band layout itself
   is declared in ui.h, where the headless tests can see it. */
#define SLOT_X(i) (1 + (i) * 8)
#define SPRITE_CURSOR_X (CARD_X(cursor) + 24)
#define SPRITE_CURSOR_Y (CARD_Y + 64)

/* CRT burn-in mitigation. What ghosts into a CRT tube is a color that never
   changes, and the pale gold the card backgrounds are filled with sits in one
   place for hours. Moving the pixels was the first attempt - the whole band
   drifting a pixel or two every few seconds - and it looked like a game with a
   loose frame. So the color moves instead: the parchment fades out and back in
   through its own palette entry, one CGRAM write per palette whenever the step
   changes, and no pixel on screen moves anywhere. The fade's numbers live in
   ui.h, where the headless tests can walk the fade step by step. */
static const u16 parch_base[ART_PAL_COUNT] = {ART_PARCH_MAIN, ART_PARCH_CLUB,
                                              ART_PARCH_RADIANT};
static u8 parch_level = PARCH_STEPS;

/* The 4x4 grid of one card. Three border tiles cover every card because the
   hardware flips sprites: the corner tile is the top-left corner and hflip /
   vflip give the other three, the top edge is drawn as-is on the top row and
   vflipped for the bottom edge, the left edge likewise hflipped for the right
   edge. The 2x2 block in the middle is the face (slots 5, 6, 9, 10) and face_at
   says which of its four tiles each slot shows, in reading order. */
static const u8 frame_tiles[CARD_TILES] = {
    ART_TILE_FRAME_CORNER, ART_TILE_FRAME_TOP, ART_TILE_FRAME_TOP,
    ART_TILE_FRAME_CORNER, ART_TILE_FRAME_LEFT, 0, 0, ART_TILE_FRAME_LEFT,
    ART_TILE_FRAME_LEFT, 0, 0, ART_TILE_FRAME_LEFT, ART_TILE_FRAME_CORNER,
    ART_TILE_FRAME_TOP, ART_TILE_FRAME_TOP, ART_TILE_FRAME_CORNER};

static const u8 frame_flip_h[CARD_TILES] = {0, 0, 0, 1, 0, 0, 0, 1,
                                            0, 0, 0, 1, 0, 0, 0, 1};
static const u8 frame_flip_v[CARD_TILES] = {0, 0, 0, 0, 0, 0, 0, 0,
                                            0, 0, 0, 0, 1, 1, 1, 1};

static const signed char face_at[CARD_TILES] = {-1, -1, -1, -1, -1, 0, 1, -1,
                                                -1, 2, 3, -1, -1, -1, -1, -1};

static game_state_t game;
static u8 screen;
static u8 cursor;
static u16 frame;
static u8 showcase[ROOM_SIZE]; /* title/game-over decoration */
static char message[MESSAGE_SIZE];
static char weapon_line[MESSAGE_SIZE];
static char text[MESSAGE_SIZE];

/* Snapshot of everything the screens show. A frame redraws only when this
   differs from what is already on screen, so idle frames cost nothing. */
typedef struct {
    u8 screen;
    u8 cursor;
    u8 status;
    u8 health;
    u8 deck_length;
    u8 room_length;
    u8 room[ROOM_SIZE];
    u8 weapon_card;
    u8 attached_count;
    u8 attached[MAX_ATTACHED];
    u8 must_complete_room;
    u8 engaged_count;
    u16 score;
    char message[MESSAGE_SIZE];
} view_t;

static view_t view;
static view_t shown;

/* ---------------------------------------------------------------- helpers */

/* Paint the dungeon wall into the text map: every cell is the piece of wall the
   art says it is, with the attribute the wall cells carry. The screens then
   print their lines over it, which is why the text is legible on a stone wall:
   a glyph cell *replaces* its wall cell, and a space is drawn in the color of
   the mortar between the bricks.

   The card band is the exception. Rows 4..13 belong to the card sprites, which
   the text layer shows *through*, so those rows are printed with blank glyphs
   instead of wall: a wall cell under a card costs nothing while the card is
   there and shows the wall through every gap around it.

   It costs a loop over the map per screen redraw - the same 2 KB the VBlank
   handler flushes anyway, and never on a frame that did not change. */
static void paint_wall(void) {
    u16 i;
    u16 band = (u16)(CARD_Y / 8) * ART_MAP_COLS;
    u16 band_end = (u16)(CARD_Y / 8 + CARD_BAND_ROWS) * ART_MAP_COLS;

    for (i = 0; i < ART_MAP_SIZE; i++) {
        if (i >= band && i < band_end) {
            scr_txt_font_map[i * 2] = 0; /* the font's first glyph: a space */
            scr_txt_font_map[i * 2 + 1] = TXT_ATTR;
        }
        else {
            scr_txt_font_map[i * 2] = art_wall_map[i];
            scr_txt_font_map[i * 2 + 1] = ART_WALL_ATTR;
        }
    }
}

static void clear_screen(void) {
    paint_wall();
}

static void put_text(u8 x, u8 y, const char *s) {
    u8 i = 0;
    /* The right margin is part of the layout, so it is enforced here: text
       written into column 31 is clipped by the 32-column map and reads as
       broken letters on a real screen. */
    while (s[i] != 0 && x + i < TEXT_COLS - 1) {
        scr_txt_font_map[y * MAP_ROW + (x + i) * 2] = (u8)(s[i] - FIRST_GLYPH);
        scr_txt_font_map[y * MAP_ROW + (x + i) * 2 + 1] = TXT_ATTR;
        i++;
    }
}

/* Centered line. The title and results screens are centered blocks, and
   centering is also what keeps a long line inside the 32 columns: a line
   placed by hand at a fixed x runs off the right edge as soon as it grows,
   which is exactly what the rule lines on the title screen did. */
static void put_center(u8 y, const char *s) {
    u8 len = 0;
    while (s[len] != 0) {
        len++;
    }
    put_text((u8)((TEXT_COLS - len) / 2), y, s);
}

/* ---------------------------------------------------------------- sprites */

/* The face of a card, 32x32 px = 4 consecutive tiles. The deck has 44 cards and
   the sprite layer addresses 128 tiles, so 30 drawings cover them, and the two
   that are shared are shared on purpose: the clubs are the monster tiles
   through the violet palette, and the rank 10 potion is the rank 9 bottle
   through the radiant gold one. A 4bpp tile carries no colors of its own, so
   the palette offset in the OAM entry is what makes them different cards. */
static u8 face_tile(u8 card) {
    u8 rank = card_rank(card);
    switch (card_suit(card)) {
    case SUIT_HEARTS:
        if (rank > 2 + ART_POTION_FACES - 1) {
            rank = 2 + ART_POTION_FACES - 1; /* the 10 is the 9 in gold */
        }
        return (u8)(ART_TILE_POTION + (rank - 2) * ART_FACE_STRIDE);
    case SUIT_DIAMONDS:
        return (u8)(ART_TILE_WEAPON + (rank - 2) * ART_FACE_STRIDE);
    default:
        return (u8)(ART_TILE_MONSTER + (rank - 2) * ART_FACE_STRIDE);
    }
}

static u8 card_palette(u8 card) {
    if (card_suit(card) == SUIT_CLUBS) {
        return ART_PAL_CLUB;
    }
    if (card_suit(card) == SUIT_HEARTS && card_rank(card) > 2 + ART_POTION_FACES - 1) {
        return ART_PAL_RADIANT;
    }
    return ART_PAL_MAIN;
}

static void draw_card_sprites(u8 slot, u8 card) {
    u8 i;
    u8 pal = card_palette(card);
    for (i = 0; i < CARD_TILES; i++) {
        u16 id = SPRITE_ID(slot * CARD_TILES + i);
        u16 tile = frame_tiles[i];
        if (face_at[i] >= 0) {
            tile = (card == CARD_NONE)
                       ? (u16)ART_TILE_BLANK
                       : (u16)(face_tile(card) + (u16)face_at[i]);
        }
        oamSet(id, (u16)(CARD_X(slot) + (i % 4) * 16),
               (u16)(CARD_Y + (i / 4) * 16), 3, frame_flip_h[i], frame_flip_v[i],
               SPRITE_TILE(tile), pal);
        oamSetEx(id, OBJ_LARGE, OBJ_SHOW);
    }
}

static void draw_sprites(void) {
    u8 i;
    for (i = 0; i < ROOM_SIZE; i++) {
        u8 card = showcase[i];
        if (screen == SCREEN_ROOM) {
            card = (i < game.room_length) ? game.room[i] : CARD_NONE;
        }
        draw_card_sprites(i, card);
    }
    if (screen == SCREEN_ROOM) {
        oamSet(SPRITE_ID(SPRITE_CURSOR), SPRITE_CURSOR_X, SPRITE_CURSOR_Y, 3, 0, 0,
               SPRITE_TILE(ART_TILE_CURSOR), 0);
        oamSetEx(SPRITE_ID(SPRITE_CURSOR), OBJ_LARGE, OBJ_SHOW);
    }
    else {
        oamSetEx(SPRITE_ID(SPRITE_CURSOR), OBJ_LARGE, OBJ_HIDE);
    }
}

static const char *suit_name(u8 suit) {
    switch (suit) {
    case SUIT_HEARTS:
        return "H";
    case SUIT_DIAMONDS:
        return "D";
    case SUIT_SPADES:
        return "S";
    default:
        return "C";
    }
}

static const char *card_kind(u8 card) {
    if (is_potion(card)) {
        return "POTION";
    }
    if (is_weapon(card)) {
        return "WEAPON";
    }
    return "MONSTER";
}

static void describe_weapon(void) {
    const player_t *p = &game.player;
    if (p->weapon_card == CARD_NONE) {
        strcpy(weapon_line, "WEAPON: none");
        return;
    }
    sprintf(weapon_line, "WEAPON: %d%s absorbs %d", card_rank(p->weapon_card),
            suit_name(card_suit(p->weapon_card)), card_rank(p->weapon_card));
}

/* ------------------------------------------------------------- rendering */

static void draw_title(void) {
    clear_screen();
    /* rows 4..13 belong to the card sprites, so the title block stays above them
       and the prompt below */
    put_center(1, "SCOUNDREL");
    put_center(2, "A CARD CRAWL IN THE DUNGEON");
    put_center(15, "PRESS START TO PLAY");
    put_center(21, "HEARTS HEAL  DIAMONDS ARM YOU");
    put_center(22, "SPADES AND CLUBS WILL HURT YOU");
    put_center(26, "SNES PORT");
}

static void draw_room(void) {
    u8 i;
    u8 card;
    u8 usable;

    clear_screen();
    sprintf(text, "HEALTH %d/%d", game.player.health, MAX_HEALTH);
    put_text(1, 1, text);
    sprintf(text, "DECK %d", game.deck_length);
    put_text(20, 1, text);
    describe_weapon();
    put_text(1, 2, weapon_line);

    if (game.player.attached_count > 0) {
        /* Five entries fit the row (columns 9..27 at 4 columns each); the
           rest collapses into a count, so a deck full of attached monsters
           cannot run off the edge. */
        u8 listed = game.player.attached_count;
        put_text(1, 3, "USED ON:");
        if (listed > ATTACHED_LISTED) {
            sprintf(text, "+%d", listed - ATTACHED_LISTED);
            put_text(29, 3, text);
            listed = ATTACHED_LISTED;
        }
        for (i = 0; i < listed; i++) {
            sprintf(text, "%d%s", card_rank(game.player.attached[i]),
                    suit_name(card_suit(game.player.attached[i])));
            put_text((u8)(9 + i * 4), 3, text);
        }
    }

    /* rows 4..11 are the card sprites, rows 12..13 the cursor sprite; the slot
       numbers go right under them and the cursor points up at the chosen card */
    for (i = 0; i < ROOM_SIZE; i++) {
        if (i < game.room_length) {
            card = game.room[i];
            sprintf(text, "%d%c", card_rank(card), "HDSC"[card_suit(card)]);
            put_text((u8)(SLOT_X(i) + 2), 14, text);
            sprintf(text, "%s%d%s", i == cursor ? ">" : " ", i + 1, i == cursor ? "<" : " ");
            put_text((u8)(SLOT_X(i) + 2), 15, text);
        }
    }

    card = game.room[cursor];
    sprintf(text, "%s %d%s", card_kind(card), card_rank(card), suit_name(card_suit(card)));
    put_text(1, 17, text);

    usable = is_monster(card) && is_weapon_usable(&game, card);
    if (usable) {
        /* Centered: this is the widest line the room screen prints (30 columns
           with a 12-point damage), so it gets no left margin to spare. */
        sprintf(text, "X FIGHT WITH WEAPON: %d DAMAGE",
                card_rank(card) - card_rank(game.player.weapon_card));
        put_center(19, text);
    }
    put_text(1, 21, "A ENGAGE   B AVOID   START NEW");
    if (game.must_complete_room) {
        put_center(23, "YOU MUST COMPLETE THIS ROOM");
    }
    if (message[0] != 0) {
        put_center(25, message);
    }
    put_text(1, 26, "H=POTION D=WEAPON S/C=MONSTER");
}

static void draw_over(void) {
    clear_screen();
    /* same band rule as the room screen: rows 4..13 are the card sprites */
    if (game.status == GAME_WON) {
        put_center(1, "YOU ESCAPED THE DUNGEON");
    }
    else {
        put_center(1, "YOU WERE SLAIN");
    }
    sprintf(text, "SCORE %d", game.score);
    put_center(15, text);
    sprintf(text, "HEALTH LEFT %d", game.player.health);
    put_center(16, text);
    sprintf(text, "MONSTERS LEFT %d", monster_sum(game.deck, game.deck_length));
    put_center(17, text);
    put_center(19, "PRESS START TO PLAY AGAIN");
}

static void draw_screen(void) {
    if (screen == SCREEN_TITLE) {
        draw_title();
    }
    else if (screen == SCREEN_ROOM) {
        draw_room();
    }
    else {
        draw_over();
    }
    draw_sprites();
}

/* ------------------------------------------------------- change detection */

static void capture_view(view_t *v) {
    memset(v, 0, sizeof(view_t)); /* zeroes padding so memcmp is reliable */
    v->screen = screen;
    v->cursor = cursor;
    v->status = (u8)game.status;
    v->health = game.player.health;
    v->deck_length = game.deck_length;
    v->room_length = game.room_length;
    memcpy(v->room, game.room, ROOM_SIZE);
    v->weapon_card = game.player.weapon_card;
    v->attached_count = game.player.attached_count;
    memcpy(v->attached, game.player.attached, MAX_ATTACHED);
    v->must_complete_room = game.must_complete_room;
    v->engaged_count = game.engaged_count;
    v->score = (u16)game.score;
    memcpy(v->message, message, MESSAGE_SIZE);
}

/* ----------------------------------------------------------------- input */

static void new_game(void) {
    uint32_t seed = (uint32_t)frame * 2654435761u + 12345u;
    create_game(&game, seed);
    cursor = 0;
    message[0] = 0;
    screen = SCREEN_ROOM;
}

static void move_cursor(s8 step) {
    s16 next = (s16)cursor + step;
    if (next < 0) {
        next = game.room_length - 1;
    }
    if (next >= game.room_length) {
        next = 0;
    }
    cursor = (u8)next;
}

static void engage(u8 use_weapon) {
    u8 card = game.room[cursor];
    u8 health_before = game.player.health;
    int result;

    /* The wear limit is about fighting monsters, and the engine says so: a
       worn out weapon may still be picked up, and a potion is still a potion.
       Refusing those here would make the UI stricter than the rules are. */
    if (use_weapon && is_monster(card) && !is_weapon_usable(&game, card)) {
        strcpy(message, "THAT WEAPON IS TOO WORN OUT");
        return;
    }
    result = engage_card(&game, cursor, use_weapon);
    if (result != 0) {
        strcpy(message, "YOU CANNOT DO THAT");
        return;
    }

    if (is_potion(card)) {
        strcpy(message, "YOU DRANK THE POTION");
    }
    else if (is_weapon(card)) {
        strcpy(message, "YOU EQUIPPED A NEW WEAPON");
    }
    else {
        /* The damage this card dealt. The engine floors damage at 0 and the
           health bar already carries the damage of earlier cards, so the
           damage taken since full health is not this card's number. */
        sprintf(message, "THE %d%s HITS YOU FOR %d", card_rank(card), suit_name(card_suit(card)),
                health_before - game.player.health);
    }

    if (cursor >= game.room_length) {
        cursor = game.room_length ? (u8)(game.room_length - 1) : 0;
    }
    /* The third card of a room closes it, and the player never presses for it: the rules make
       completing a room its own action, and the UI takes it in the same input that engaged the
       card, so the room on screen is already the next one and the message is still this card's. */
    if (can_complete_room(&game)) {
        complete_room(&game);
    }
    if (game.status != GAME_IN_PROGRESS) {
        screen = SCREEN_OVER;
    }
}

static void avoid(void) {
    if (game.engaged_count > 0) {
        /* All or nothing: a card of the room is engaged, so the room must be completed. The engine
           refuses this too, but the reason it gives ("avoided twice") is not the reason here. */
        strcpy(message, "TOO LATE TO AVOID NOW");
        return;
    }
    if (avoid_room(&game) != 0) {
        strcpy(message, "YOU CANNOT AVOID TWICE IN A ROW");
        return;
    }
    strcpy(message, "YOU SLIPPED PAST THE ROOM");
    cursor = 0;
}

static void handle_input(u16 pad) {
    if (screen == SCREEN_TITLE) {
        if (pad & KEY_START) {
            new_game();
        }
        return;
    }
    if (screen == SCREEN_OVER) {
        if (pad & KEY_START) {
            screen = SCREEN_TITLE;
        }
        return;
    }

    if (pad & KEY_START) {
        new_game();
        return;
    }
    if (pad & (KEY_LEFT | KEY_UP)) {
        move_cursor(-1);
    }
    if (pad & (KEY_RIGHT | KEY_DOWN)) {
        move_cursor(1);
    }
    if (pad & KEY_A) {
        engage(0);
    }
    else if (pad & KEY_X) {
        engage(1);
    }
    else if (pad & KEY_B) {
        avoid();
    }
}

/* The palette entry the parchment lives at is one per sprite palette; writing it
   is the whole fade, and it costs no VRAM transfer and no sprite rewrite. */
static void parch_write(u8 level) {
    u8 i;
    for (i = 0; i < ART_PAL_COUNT; i++) {
        /* The color is the palette's own, scaled in 16ths: the PPU packs five
           bits per channel, and so is this arithmetic. */
        u16 base = parch_base[i];
        u16 color = (u16)((u16)((base & 0x1F) * level / 16) |
                          (u16)(((base >> 5) & 0x1F) * level / 16 << 5) |
                          (u16)(((base >> 10) & 0x1F) * level / 16 << 10));
        setPaletteColor((u8)(ART_PAL_CGRAM + i * ART_PALETTE_COLORS + ART_PARCH_COLOR),
                        color);
    }
}

/* The fade is a triangle: PARCH_RANGE steps down from full brightness to PARCH_DIM,
   the same steps back up, and PARCH_PERIOD frames per step - about eight seconds a
   cycle. Both ends hold for a step, so the wrap is a plateau and not a jolt. */
static u8 parch_level_at(u16 ticks) {
    u8 tick = (u8)(ticks % (PARCH_RANGE * 2 + 2));
    return tick <= PARCH_RANGE ? (u8)(PARCH_STEPS - tick)
                              : (u8)(PARCH_DIM + (tick - PARCH_RANGE - 1));
}

/* ------------------------------------------------------------------- api */

void ui_init(void) {
    screen = SCREEN_TITLE;
    frame = 0;
    cursor = 0;
    message[0] = 0;
    weapon_line[0] = 0;
    /* the title and game-over screens show the four scariest cards */
    showcase[0] = card_make(SUIT_HEARTS, 10);
    showcase[1] = card_make(SUIT_DIAMONDS, 10);
    showcase[2] = card_make(SUIT_SPADES, 14);
    showcase[3] = card_make(SUIT_CLUBS, 14);
    memset(&game, 0, sizeof(game));
    /* The wall belongs to the text layer, so its art comes with the UI. Its
       tiles are the font's never-printed glyphs - uploaded into the font's own
       block, at its tile ART_BG_TILE_BASE, AFTER the console uploaded the font
       (main.c does the console first), because that overwrite is the whole
       design. The palette goes in at CGRAM entry 0 - the palette the text
       prints in, where index 0 is what a space is drawn in. The sizes are
       art.h's literals, not `&end - &start` (see the note in art.h), and the
       screen is still off here, so the two transfers cost nothing. */
    dmaCopyVram(dungeon_til, ART_BG_TILE_VRAM, ART_BG_TILE_BYTES);
    dmaCopyCGram((const u8 *)art_wall_palette, ART_BG_PAL_CGRAM, ART_BG_PAL_BYTES);
    parch_level = PARCH_STEPS; /* the parchment starts at full brightness */
    parch_write(PARCH_STEPS);
    draw_screen();
    capture_view(&shown);
    scr_txt_dirty = 1;
}

void ui_frame(u16 pad) {
    u8 level;

    handle_input(pad);
    frame++;

    /* The parchment breathes, and only when the step changes - the cards and
       the text never move. */
    level = parch_level_at(frame / PARCH_PERIOD);
    if (level != parch_level) {
        parch_level = level;
        parch_write(level);
    }

    capture_view(&view);
    if (memcmp(&view, &shown, sizeof(view_t)) != 0) {
        shown = view;
        draw_screen();
        /* Ask the VBlank handler to flush the map to VRAM. Only frames that
           changed something pay for the transfer. */
        scr_txt_dirty = 1;
    }
}

u8 ui_screen(void) {
    return screen;
}

u8 ui_cursor(void) {
    return cursor;
}

const game_state_t *ui_game(void) {
    return &game;
}
