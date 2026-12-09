/* test_ui.c - the screens and what a button does, run on the mock hardware.

   The SNES port's test_ui.c, with the PPU replaced by the shim's recorder: the same screen.c and
   play.c the cartridge compiles, driven through play_boot / play_pad / play_frame, and the same
   kinds of assertions - wording on tiles, sprite bytes, transferred byte counts, sounds.

   Three assertions have no SNES equivalent, because the hardware asked for them: a frame has one
   vblank and a bounded number of bytes to write inside it; a sprite reads its bitmap from the
   block the sprites share with the BG, so a sprite tile at 128 or above is not the tile the map
   calls 128; and a line of 21 columns on a 20 column screen has no room to be wrong.
*/

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "assets/art.h"
#include "src/game/game.h"
#include "src/ui/gb/gb_shim.h"
#include "src/ui/gb/play.h"
#include "src/ui/gb/screen.h"
#include "test.h"
#include "test/mock/mock.h"

/* The row budget comes from screen.h: the suite asserts against the port's number, not a copy of
   it, which is how an "8 rows" comment outlived the 8-row budget by a whole build. */

static game_state_t state;

/* Start a game the way a player does: boot, read the title, press START. */
static void start_game(uint32_t seed)
{
    mock_reset();
    create_game(&state, seed);
    play_boot(&state);
    play_pad(GB_PAD_START);
    play_frame();
    play_pad(0);
    play_frame();
}

/* One frame's pad edge, then release: a held button fires once, and the suite should not leave
   buttons stuck down between the frames it does not care about. */
static void tap(uint8_t button)
{
    play_pad(button);
    play_frame();
    play_pad(0);
    play_frame();
}

static int line_has(uint8_t row, const char *needle)
{
    return strstr(screen_line_text(row), needle) != NULL;
}

/* the four cursor sprites as the DMA left them in OAM: the box around the chosen card. The tile
   bytes alone do not say a box is on the screen - the guard hides the cursor by moving it off the
   top, Y = 0, and leaves the tiles where they were - so the positions are part of the predicate,
   which is what the negative checks (the game-over panel, the title) need. */
static int cursor_is_a_box(void)
{
    const uint8_t *oam = mock_oam();
    return oam[0] != 0u && oam[4] != 0u && oam[8] != 0u && oam[12] != 0u
        && oam[2] == TILE_CURSOR_TL && oam[6] == TILE_CURSOR_TR && oam[10] == TILE_CURSOR_BL
        && oam[14] == TILE_CURSOR_BR;
}

/* ── boot: the screens come up on the hardware, not just in a struct ─────────────────── */

static void test_boot_paints_the_title(void)
{
    mock_reset();
    create_game(&state, 1234u);
    play_boot(&state);
    play_frame();

    CHECK_EQ(1u, mock_lcd_on());
    CHECK_EQ(TILES_BYTES, mock_tile_bytes());
    CHECK_EQ(SCREEN_TITLE, screen_current());
    CHECK(line_has(5u, "SCOUNDREL"));
    CHECK(line_has(16u, "PRESS START"));
    CHECK(mock_bgp() != 0u);
    CHECK_EQ(0u, screen_line_overflow());
    /* The pool goes in while the LCD is off: VRAM is free then, and 4 KB is not a vblank's work. */
    CHECK(mock_vblanks() >= 1u);
}

static void test_title_shows_the_seed(void)
{
    mock_reset();
    create_game(&state, 1234u);
    play_boot(&state);
    play_frame();
    CHECK(line_has(9u, "SEED"));
    CHECK(line_has(12u, "HEARTS"));
    CHECK(line_has(14u, "HURT"));
    /* The **digits**, not only the label. The seed is the engine's `uint32_t` - a bit pattern the
       shuffle is a function of - and these two lines are the only places a player ever reads it, so
       the number has to be the number. The chain narrowed it to 16 bits and printed it through the
       signed formatter, and this port's cartridge was measured doing it: a run dealt from seed
       64 961 printed `SEED -575` on the end screen (gb/README.md:83), and the Game Gear's cart
       printed `SEED -31003` for a seed whose low 16 bits are 0x869D. A seed has no sign, and nobody
       can ask for -575.

       A check on the label alone is what let that through: it passed on `-575`. */
    screen_show(SCREEN_TITLE, &state, 60000u);
    CHECK(line_has(9u, "SEED 60000"));
    screen_show(SCREEN_TITLE, &state, 4294967295u);
    CHECK(line_has(9u, "SEED 4294967295"));
    screen_show(SCREEN_TITLE, &state, 12345u);
    CHECK(line_has(9u, "SEED 12345"));
}

static void test_start_enters_the_room(void)
{
    start_game(1234u);

    CHECK_EQ(SCREEN_ROOM, screen_current());
    CHECK(line_has(ROW_HEALTH, "HEALTH"));
    CHECK(line_has(ROW_HEALTH, "DECK"));
    CHECK(line_has(ROW_WEAPON, "WEAPON"));
    CHECK(line_has(ROW_POTION, "POTION"));
    CHECK(line_has(ROW_HELP, "ENGAGE"));
    CHECK_EQ(0u, screen_line_overflow());
    CHECK(cursor_is_a_box());
    CHECK_EQ(0u, screen_room_cursor());
}

/* ── a frame's cost, in the window the hardware gives it ─────────────────────────────── */

static void test_frame_cost_is_bounded(void)
{
    uint8_t i;
    uint16_t worst = 0u;
    start_game(99u);
    for (i = 0; i < 60u; i++) {
        play_pad(i % 4u == 0u ? GB_PAD_RIGHT : 0u);
        play_frame();
        play_pad(0);
        play_frame();
        if (mock_map_bytes() > worst) {
            worst = mock_map_bytes();
        }
    }
    /* One row of 20 columns is the most one vblank is asked to carry, and the map writes go inside
       it. Measured on the cartridge, in scanlines: arriving spends 2 of the window's 10, the sprite
       DMA 1, and a row's 20-byte copy 7 - which is why the budget is one and not the 8 an earlier
       version asked for: 8 rows put the last row's first store at LY 0, in the frame's own
       rendering, where the PPU discards the bytes. */
    CHECK(worst <= (uint16_t)(ROWS_PER_FLUSH * GB_COLS));
}

static void test_idle_frame_writes_nothing(void)
{
    uint8_t i;
    uint16_t flushed;
    start_game(7u);
    for (i = 0; i < 20u; i++) {
        play_frame();
    }
    CHECK_EQ(0u, mock_map_bytes());
    flushed = screen_oam_flushes();
    for (i = 0; i < 10u; i++) {
        play_frame();
    }
    /* One DMA per frame, and only one: the transfer stops the CPU for 160 cycles, so a frame
       that pays for it twice has already spent a tenth of its time in the DMA. */
    CHECK_EQ(10u, (uint16_t)(screen_oam_flushes() - flushed));
}

static void test_a_new_screen_repaints(void)
{
    start_game(7u);
    tap(GB_PAD_SELECT);
    /* The mode strip is the one line the UI owns outright: turning it on has to reach the map. */
    CHECK(line_has(ROW_MODE, "FIGHT WITH WEAPON"));
    tap(GB_PAD_SELECT);
    CHECK(!line_has(ROW_MODE, "FIGHT WITH WEAPON"));
}

/* ── input: what each button does, seen on the tiles ─────────────────────────────────── */

static void test_cursor_moves_and_wraps(void)
{
    uint8_t i;
    start_game(1234u);
    CHECK_EQ(0u, screen_room_cursor());

    tap(GB_PAD_RIGHT);
    CHECK_EQ(1u, screen_room_cursor());
    tap(GB_PAD_LEFT);
    CHECK_EQ(0u, screen_room_cursor());

    /* The cursor walks the room's cards and wraps at both ends, so a player never has to count
       presses to get back to the first card. */
    for (i = 0; i < 8u; i++) {
        tap(GB_PAD_LEFT);
    }
    CHECK(screen_room_cursor() < state.room_length);
    for (i = 0; i < 8u; i++) {
        tap(GB_PAD_RIGHT);
    }
    CHECK(screen_room_cursor() < state.room_length);
    CHECK(cursor_is_a_box());
}

static void test_avoid_takes_no_damage(void)
{
    uint8_t health_before = state.player.health;
    uint8_t i;
    start_game(1234u);
    health_before = state.player.health;
    for (i = 0; i < 12u; i++) {
        tap(GB_PAD_B);
    }
    CHECK_EQ(health_before, state.player.health);
}

static void test_avoid_is_refused_once_a_card_is_engaged(void)
{
    start_game(1234u);
    tap(GB_PAD_A);
    tap(GB_PAD_B);
    CHECK(line_has(ROW_MESSAGE, "TOO LATE"));
}

static void test_avoid_twice_in_a_row_is_refused(void)
{
    start_game(1234u);
    tap(GB_PAD_B);
    CHECK(line_has(ROW_MESSAGE, "SLIPPED PAST"));
    tap(GB_PAD_B);
    /* The message is wrapped at the screen width, so a long refusal is spread over the two
       message rows: the whole sentence is on the screen, in pieces. */
    CHECK(line_has(ROW_MESSAGE, "CANNOT"));
    CHECK(line_has((uint8_t)(ROW_MESSAGE + 1u), "TWICE"));
}

static void test_fighting_everything_ends_a_run(void)
{
    uint8_t i;
    start_game(1234u);
    for (i = 0; i < 120u; i++) {
        tap(GB_PAD_A);
        if (screen_current() == SCREEN_GAME_OVER) {
            break;
        }
    }
    CHECK_EQ(SCREEN_GAME_OVER, screen_current());
    CHECK(line_has(4u, "SLAIN") || line_has(4u, "ESCAPED"));
    CHECK(line_has(16u, "PRESS START"));
    /* The two numbers on this panel, and the difference between them. The **score** is a signed
       quantity, so a run that ends in the red prints its `-`; the **seed** is a bit pattern, so it
       prints no sign at all. This port's cartridge was measured printing both on this panel —
       `SCORE -186` and `SEED -575` for a run dealt from 64 961 (gb/README.md:83) — and only one of
       those two was right. Both checks are here because one formatter served both numbers, and the
       one that was wrong was the seed. */
    CHECK(line_has(7u, "SCORE -"));
    CHECK(!line_has(11u, "-"));
    CHECK_EQ(0u, screen_line_overflow());
}

static void test_engaging_says_what_happened(void)
{
    start_game(2026u);
    tap(GB_PAD_A);
    /* Every card says something when it is engaged: a hit, a heal, a weapon, a potion. A silent
       engage is a card that looks like it did nothing. */
    CHECK(screen_message()[0] != '\0');
    CHECK(mock_sfx_count() > 0u);
}

/* The cursor belongs to the room and to nothing else: its four corner sprites are staged and DMA'd
   every frame, so a screen that leaves them alone goes on drawing them. Measured on the cartridge,
   the box survived the death and sat on the game-over panel, at the card band - the panel paints no
   cards, so nothing was ever going to overwrite it. */
static void test_the_cursor_is_only_the_rooms(void)
{
    uint8_t i;
    start_game(4242u);
    CHECK(screen_current() == SCREEN_ROOM);
    CHECK(cursor_is_a_box());
    for (i = 0u; i < 120u && screen_current() != SCREEN_GAME_OVER; i++) {
        tap(GB_PAD_A);
    }
    CHECK(screen_current() == SCREEN_GAME_OVER);
    CHECK(!cursor_is_a_box());
    /* Off the top of the screen: staged, and as the DMA left it. */
    CHECK_EQ(0u, (uint16_t)screen_oam()[0]);
    CHECK_EQ(0u, (uint16_t)screen_oam()[4]);
    CHECK_EQ(0u, (uint16_t)screen_oam()[8]);
    CHECK_EQ(0u, (uint16_t)screen_oam()[12]);
    CHECK_EQ(0u, (uint16_t)mock_oam()[0]);
    CHECK_EQ(0u, (uint16_t)mock_oam()[4]);
    CHECK_EQ(0u, (uint16_t)mock_oam()[8]);
    CHECK_EQ(0u, (uint16_t)mock_oam()[12]);
    tap(GB_PAD_START);
    CHECK(screen_current() == SCREEN_TITLE);
    CHECK(!cursor_is_a_box());
}

/* The card that ends a run has to be on the screen that says the run ended. Found on the cartridge:
   the end panel drew no message at all, so the two message rows held the text the last press of the
   *room* had written - the monster of the room before - and the card that killed the player was
   nowhere on the screen whose whole job is to say why the run stopped. So the press's own card, read
   off the room at the cursor before the press, has to be what the message says and what the row the
   screens painted reads. The suite deals from its own seed; what is pinned is the relation, not one
   run. */
static void test_the_death_names_the_card_that_killed_the_player(void)
{
    uint8_t card = 0u;
    uint8_t i;
    int seen_over = 0;
    char want[32];
    start_game(2026u);
    for (i = 0u; i < 120u; i++) {
        card = state.room[screen_room_cursor()];
        tap(GB_PAD_A);
        if (screen_current() == SCREEN_GAME_OVER) {
            seen_over = 1;
            break;
        }
    }
    CHECK(seen_over);
    CHECK_EQ(GAME_LOST, game_status(&state));
    CHECK(is_monster(card));
    snprintf(want, sizeof(want), "THE %d%c HITS YOU", card_rank(card), "HDSC"[card_suit(card)]);
    /* A new screen paints 18 rows and the flush pays one a frame, so the frame that ends a run
       leaves the screen owing VRAM, and the rows arrive over the frames after it. The end screen is
       the one screen that never repaints - the run is over, the view stops changing - so this is the
       stream that has to finish on its own, and `screen_rows_dirty` is how the suite says it did. */
    for (i = 0u; i < 20u; i++) {
        play_pad(0);
        play_frame();
    }
    CHECK_EQ(0u, screen_rows_dirty());
    /* The card that ended the run, on the screen that says it ended: the engine's account of the
       press (the room's card at the cursor, read before it) against the message the UI left and the
       row the screens painted. Measured on the cartridge, the row read the monster of the room
       before, because the end panel drew no message at all. */
    CHECK(strstr(screen_message(), want) != NULL);
    CHECK(strstr(screen_line_text(12u), want) != NULL);
    /* And the panel owns the whole screen: no engagement list, no help line, no leftovers. */
    CHECK(!line_has(11u, "ENGAGED"));
    CHECK(!line_has(15u, "ENGAGE"));
    CHECK(line_has(16u, "PRESS START"));
}

static void test_weapon_mode_toggles(void)
{
    start_game(1234u);
    CHECK_EQ(0u, play_weapon_mode());
    tap(GB_PAD_SELECT);
    CHECK_EQ(1u, play_weapon_mode());
    tap(GB_PAD_SELECT);
    CHECK_EQ(0u, play_weapon_mode());
}

static void test_start_restarts_a_finished_run(void)
{
    uint8_t i;
    start_game(1234u);
    for (i = 0; i < 120u; i++) {
        tap(GB_PAD_A);
        if (screen_current() == SCREEN_GAME_OVER) {
            break;
        }
    }
    tap(GB_PAD_START);
    CHECK_EQ(SCREEN_TITLE, screen_current());
    tap(GB_PAD_START);
    CHECK_EQ(SCREEN_ROOM, screen_current());
    CHECK(state.player.health > 0u);
    /* The score is derived from the state (the monsters left in the deck count against the
       player), so a fresh run starts where the rules say it starts, not at zero. */
    CHECK_EQ(state.score, game_score(&state));
}

/* The room's cards, read back off the tiles: rank in the top left, suit beside it. A player
   decides from these two things - a monster's value, a weapon's rank, a potion's suit - so a card
   whose face does not match the byte the rules are holding is the worst kind of display bug. */
static void test_the_cards_read_as_their_cards(void)
{
    const uint8_t *map = screen_map();
    uint8_t slot;
    uint8_t base;
    uint8_t rank[4];
    char want;
    for (slot = 0u; slot < state.room_length; slot++) {
        uint8_t card = state.room[slot];
        uint8_t x = (uint8_t)(slot * CARD_TILE_W);
        uint8_t y = CARD_BAND_ROW;
        int r = 0;
        /* the face spells 11..14 as J Q K A, and 2..10 as their digits */
        if (card_rank(card) >= FACE_RANK) {
            rank[0] = (uint8_t)"JQKA"[card_rank(card) - FACE_RANK];
            rank[1] = 0u;
        }
        else {
            if (card_rank(card) >= 10u) {
                rank[0] = (uint8_t)('0' + card_rank(card) / 10u);
                rank[1] = (uint8_t)('0' + card_rank(card) % 10u);
                rank[2] = 0u;
            }
            else {
                rank[0] = (uint8_t)('0' + card_rank(card));
                rank[1] = 0u;
            }
        }
        for (r = 0; rank[r] != 0u; r++) {
            CHECK_EQ(GLYPH(rank[r]), map[(uint16_t)(y + 1u) * GB_MAP_COLS + x + 1u + r]);
        }
        want = "HDSC"[card_suit(card)];
        /* The suit letter sits right behind the rank, so the row spells "2H", "10S", "KC" -
           and the cell is the letter, not the 8x8 silhouette the face used to show. */
        CHECK_EQ(GLYPH((uint8_t)want), map[(uint16_t)(y + 1u) * GB_MAP_COLS + x + 1u + r]);
        CHECK(suit_tile(card) != map[(uint16_t)(y + 1u) * GB_MAP_COLS + x + 1u + r]);
        /* The centre is the card's kind, and it is 16x16: all four cells of the icon, in the
           order tl, tr, bl, br. A face that spells the suit at 8x8 in the corner and leaves the
           middle paper - what this face did - fails here. */
        base = centre_tile(card);
        CHECK_EQ(base, map[(uint16_t)(y + 2u) * GB_MAP_COLS + x + 1u]);
        CHECK_EQ((uint8_t)(base + 1u), map[(uint16_t)(y + 2u) * GB_MAP_COLS + x + 2u]);
        CHECK_EQ((uint8_t)(base + 2u), map[(uint16_t)(y + 3u) * GB_MAP_COLS + x + 1u]);
        CHECK_EQ((uint8_t)(base + 3u), map[(uint16_t)(y + 3u) * GB_MAP_COLS + x + 2u]);
        /* The frame's corners, and the middle of its top and bottom edges, so the card has an
           edge all the way round that the cursor can sit on. */
        CHECK_EQ(TILE_FRAME_TL, map[y * GB_MAP_COLS + x]);
        CHECK_EQ(TILE_FRAME_BR, map[(uint16_t)(y + 4u) * GB_MAP_COLS + x + 4u]);
        CHECK_EQ(TILE_FRAME_MT, map[y * GB_MAP_COLS + x + 2u]);
        CHECK_EQ(TILE_FRAME_MB, map[(uint16_t)(y + 4u) * GB_MAP_COLS + x + 2u]);
    }
    CHECK(state.room_length > 0u);
}

/* The letter is the kind, in the one spelling the rest of the game uses: hearts heal, diamonds
   arm, spades and clubs hurt. The face's letter and the rules' predicate are the same statement,
   so the deck is walked here: a card drawn as a potion by the rules and lettered S is a card the
   player reads wrong. */
static void test_the_suit_letter_is_the_kind_the_rules_use(void)
{
    uint8_t i;
    uint8_t letter;
    for (i = 0u; i < state.deck_length; i++) {
        letter = (uint8_t)suit_letter(state.deck[i]);
        CHECK_EQ((uint8_t)"HDSC"[card_suit(state.deck[i])], letter);
        if (is_potion(state.deck[i])) {
            CHECK_EQ('H', letter);
        }
        if (is_weapon(state.deck[i])) {
            CHECK_EQ('D', letter);
        }
        if (is_monster(state.deck[i])) {
            CHECK(letter == 'S' || letter == 'C');
        }
    }
    /* a dealt game's deck: 44 cards, 4 of them in the room, so the walk is a deck's */
    CHECK(state.deck_length == 40u);
}

/* An engaged card says so without covering up what it is. The ring used to sit in the face's
   centre, and the centre is the icon's cell: a mark over the shape, on the one cell that says a
   monster is a club and not a spade. So the mark is at the face's bottom right, and the icon keeps
   its 2x2 block. A room card is on the engagement list when the room is completed - its last card
   is kept - so the suite puts one there and reads the face back. */
static void test_an_engaged_card_keeps_its_icon(void)
{
    const uint8_t *map = screen_map();
    uint8_t card = state.room[0];
    uint8_t base = centre_tile(card);
    uint16_t x = 0u;
    uint16_t y = CARD_BAND_ROW;

    state.engaged[0] = card;
    state.engaged_count = 1u;
    tap(GB_PAD_LEFT); /* the view changed, so the room repaints with the mark on it */

    CHECK_EQ(base, map[(y + 2u) * GB_MAP_COLS + x + 1u]);
    CHECK_EQ((uint8_t)(base + 1u), map[(y + 2u) * GB_MAP_COLS + x + 2u]);
    CHECK_EQ((uint8_t)(base + 2u), map[(y + 3u) * GB_MAP_COLS + x + 1u]);
    CHECK_EQ((uint8_t)(base + 3u), map[(y + 3u) * GB_MAP_COLS + x + 2u]);
    CHECK_EQ(TILE_MARK, map[(y + 3u) * GB_MAP_COLS + x + 3u]);
}

/* ── the platform's own rules, asserted where they can bite ──────────────────────────── */

static void test_sprite_tiles_reach_the_sprite_block(void)
{
    const uint8_t *oam = mock_oam();
    uint8_t i;
    uint8_t seen = 0u;
    start_game(1234u);
    oam = mock_oam();
    for (i = 0; i < 16u; i += 4u) {
        if (oam[i] != 0u) {
            /* The sprites read tiles 0..127 of the one block the BG shares. A sprite tile at 128
               shows a bitmap from the upper block: the cursor arrives as a piece of a letter. */
            CHECK(oam[i + 2u] < 128u);
            seen++;
        }
    }
    CHECK_EQ(4u, seen);
}

static void test_sprites_are_on_screen(void)
{
    const uint8_t *oam = mock_oam();
    uint8_t i;
    start_game(1234u);
    oam = mock_oam();
    for (i = 0; i < 16u; i += 4u) {
        /* OAM is biased: y 0 is 16 px, x 0 is 8 px. A sprite parked at 0 in OAM sits a tile above
           and left of the screen, which is where a cursor goes when a layout is off by a tile. */
        CHECK(oam[i] >= 16u && oam[i] < (uint8_t)(GB_SCREEN_PX_H + 16u));
        CHECK(oam[i + 1u] >= 8u && oam[i + 1u] < (uint8_t)(GB_SCREEN_PX_W + 8u));
    }
}

/* The streamed repaint arrives. The flush carries ROWS_PER_FLUSH dirty rows a frame, so a screen
   change is spread over frames, and the map the PPU scans has to catch up with the staged map and
   then stay there: a row that is sent once and never re-sent is a hole in the screen for the rest
   of the game. The cartridge's half of that is the re-queue and the ROM gate's 0-cells check; the
   host half is here. */
/* Text past column 20 is not drawn: the tail is simply gone. So a line that asks for more columns
   than the screen has is a state whose numbers no longer fit the layout, and the meter is
   `screen_widest`, which records the widest line the screens were ever asked to draw.

   The cartridge is what earned this check. The staged map's page overlapped the linker's data, so
   every uploaded row wrote 20 bytes of tile numbers through the game state; the state came out
   health 201, deck_length 255, attached_count 255, and the HUD asked for a 23-column line
   "HEALTH 201/20 DECK 255" and drew the first 20 of it. Every tile matched the art, the map the PPU
   was drawing equalled the staged map cell for cell, `verified:true`, and the game was unplayable.
   One number over a whole run is what names that class of breakage on the host, where the state
   cannot be scribbled by a row upload. */
static void test_no_line_asks_for_more_columns_than_there_are(void)
{
    uint8_t i;
    start_game(4242u);
    for (i = 0; i < 60u; i++) {
        play_pad(i % 5u == 0u ? GB_PAD_A : (i % 5u == 1u ? GB_PAD_B : (i % 5u == 2u ? GB_PAD_SELECT : 0u)));
        play_frame();
        play_pad(0);
        play_frame();
    }
    CHECK(screen_widest() <= GB_COLS);
}

/* And the HUD's numbers are the state's numbers, read off the map as glyphs: the screens read the
   state through a pointer, the engine wrote the state, and the tiles on the map have to say the
   same thing. A drawing path reading somewhere else shows up here, not only on a screenshot. */
static void test_the_hud_says_what_the_state_holds(void)
{
    char want[40];
    char tail[8];

    start_game(77u);
    snprintf(want, sizeof(want), "HEALTH %u/%u DECK %u", (unsigned)state.player.health, (unsigned)MAX_HEALTH,
             (unsigned)state.deck_length);
    CHECK_EQ(0, strcmp(mock_map_line(0), want));
    snprintf(want, sizeof(want), "WEAPON -- TAKEN %u", (unsigned)state.player.attached_count);
    CHECK_EQ(0, strncmp(mock_map_line(1), want, strlen(want)));
    /* the tail of the line, as drawn: the mock pads a non-glyph cell with '.', so a short number
       says so, and a long one runs into the next field's text */
    snprintf(tail, sizeof(tail), "%s", mock_map_line(1) + strlen(want));
    CHECK(tail[0] == '.' || (tail[0] >= '0' && tail[0] <= '9'));
}

static void test_a_repaint_streams_to_completion(void)
{
    uint8_t i;
    uint8_t row;
    uint8_t col;
    const uint8_t *hw;
    const uint8_t *staged;
    uint16_t mismatched;

    start_game(31u);
    for (i = 0; i < (uint8_t)(GB_ROWS / ROWS_PER_FLUSH + 6u); i++) {
        play_frame();
    }
    hw = mock_vram_map();
    staged = screen_map_tiles;
    mismatched = 0u;
    for (row = 0; row < GB_ROWS; row++) {
        for (col = 0; col < GB_COLS; col++) {
            if (hw[(uint16_t)row * GB_MAP_COLS + col] != staged[(uint16_t)row * GB_MAP_COLS + col]) {
                mismatched++;
            }
        }
    }
    CHECK_EQ(0u, mismatched);

    /* Settled means settled: an unchanged state writes no map bytes, so the screen it drew is
       final, and the DMA keeps its one-per-frame cadence. */
    for (i = 0; i < 10u; i++) {
        play_frame();
    }
    CHECK_EQ(0u, mock_map_bytes());
}

static void test_a_long_run_stays_sane(void)
{
    uint16_t round;
    uint16_t painted = 0u;
    start_game(2026u);
    for (round = 0; round < 400u; round++) {
        play_pad((uint8_t)(round % 7u == 0u ? GB_PAD_A
                                           : (round % 5u == 0u ? GB_PAD_B : GB_PAD_RIGHT)));
        play_frame();
        play_pad(0);
        play_frame();
        painted = (uint16_t)(painted + mock_map_bytes());
        if (screen_current() == SCREEN_GAME_OVER) {
            tap(GB_PAD_START);
            tap(GB_PAD_START);
        }
        CHECK(mock_map_bytes() <= (uint16_t)(ROWS_PER_FLUSH * GB_COLS));
    }
    CHECK_EQ(0u, screen_line_overflow());
    CHECK(painted > 0u);
}

int main(void)
{
    test_boot_paints_the_title();
    test_title_shows_the_seed();
    test_start_enters_the_room();
    test_frame_cost_is_bounded();
    test_idle_frame_writes_nothing();
    test_a_new_screen_repaints();
    test_cursor_moves_and_wraps();
    test_avoid_takes_no_damage();
    test_avoid_is_refused_once_a_card_is_engaged();
    test_avoid_twice_in_a_row_is_refused();
    test_fighting_everything_ends_a_run();
    test_engaging_says_what_happened();
    test_the_death_names_the_card_that_killed_the_player();
    test_the_cursor_is_only_the_rooms();
    test_weapon_mode_toggles();
    test_start_restarts_a_finished_run();
    test_the_cards_read_as_their_cards();
    test_the_suit_letter_is_the_kind_the_rules_use();
    test_an_engaged_card_keeps_its_icon();
    test_sprite_tiles_reach_the_sprite_block();
    test_sprites_are_on_screen();
    test_no_line_asks_for_more_columns_than_there_are();
    test_the_hud_says_what_the_state_holds();
    test_a_repaint_streams_to_completion();
    test_a_long_run_stays_sane();
    return test_summary();
}
