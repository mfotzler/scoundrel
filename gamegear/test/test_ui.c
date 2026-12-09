/* test_ui.c - the screens and what a button does, run on the mock hardware.

   The SNES port's test_ui.c and the Game Boy port's, with the VDP replaced by the shim's recorder:
   the same screen.c and play.c the cartridge compiles, driven through play_boot / play_pad /
   play_frame, and the same kinds of assertions - wording on tiles, sprite bytes, transferred byte
   counts, sounds. Every string, every row and every card face is the same claim the other two ports
   pin, because the window is the same 20x18 grid.

   Four assertions have no SNES equivalent, and two of them are not the Game Boy's either, because
   this hardware asked for them:

   - a line of more than 20 columns on a 20-column screen has no room to be wrong;
   - the visible window is a **window**: the name table is 32x28 and the LCD shows columns 6..25,
     rows 3..20, so a layout written in framebuffer coordinates draws 24 columns of nothing, and
     every cell check here goes through VROW()/VCOL();
   - one 256-tile bank serves the background and the sprites (the VDP is configured with both tile
     bases at $2000), so a sprite tile index needs no relocation - and the byte the SAT carries has
     to name a bitmap that is really in the bank, which is a check with a number in it;
   - colour is spent on **kind**: the letter is the rules' own H/D/S/C, drawn in the colour the
     rules give that suit, so the palette table is asserted against the deck, not against a taste.
*/

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "assets/art.h"
#include "src/game/cards.h"
#include "src/game/game.h"
#include "src/ui/gg/gg_shim.h"
#include "src/ui/gg/play.h"
#include "src/ui/gg/screen.h"
#include "test.h"
#include "test/mock/mock.h"

/* The row budget comes from screen.h: the suite asserts against the port's number, not a copy of it,
   which is how an "8 rows" comment outlived the 8-row budget by a whole build on the sibling port. */

static game_state_t state;

/* The name table's byte offset of a visible cell: two bytes a cell, in the table's own 32-column
   layout, at column 6, row 3. The one place the suite spells the window, so a stride bug has exactly
   one place to show up. */
#define AT(row, col) ((uint16_t)VROW(row) * 64u + (uint16_t)VCOL(col) * 2u)

/* Start a game the way a player does: boot, read the title, press START. */
static void start_game(uint32_t seed)
{
    mock_reset();
    create_game(&state, seed);
    play_boot(&state);
    play_pad(PAD_START);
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

/* A card's name, spelled by the screens' own rule (`card_face`), in a buffer a check can print. The
   suite never spells a card's name itself: a name written a second way in the screens - a raw rank
   number, a suit's silhouette - is the bug, and a test that spells its own copy of the rule cannot
   see it. Four buffers, so one check can compare two names in one expression. */
static const char *card_face_str(uint8_t card)
{
    static char buf[4][8];
    static uint8_t i;
    i = (uint8_t)((i + 1u) % 4u);
    card_face(card, buf[i], sizeof(buf[i]));
    return buf[i];
}

/* the four cursor sprites as the upload left them in the SAT: the box around the chosen card. The
   tile bytes alone do not say a box is on the screen - the guard hides the cursor by parking it
   below the 192 visible lines, Y = $E0, and leaves the tiles where they were - so the positions are
   part of the predicate, which is what the negative checks (the game-over panel, the title) need. */
static int cursor_is_a_box(void)
{
    const uint8_t *sat = mock_sat();
    return sat[0] != SPRITE_Y_HIDDEN && sat[1] != SPRITE_Y_HIDDEN && sat[2] != SPRITE_Y_HIDDEN
        && sat[3] != SPRITE_Y_HIDDEN && sat[0x80u + 1u] == TILE_CURSOR_TL
        && sat[0x80u + 3u] == TILE_CURSOR_TR && sat[0x80u + 5u] == TILE_CURSOR_BL
        && sat[0x80u + 7u] == TILE_CURSOR_BR;
}

/* ── boot: the screens come up on the hardware, not just in a struct ─────────────────────────── */

static void test_boot_paints_the_title(void)
{
    mock_reset();
    create_game(&state, 1234u);
    play_boot(&state);
    play_frame();

    CHECK_EQ(1u, mock_display_on());
    /* The whole bank: 256 tiles of 32 bytes, uploaded with the display off. */
    CHECK_EQ(TILES_BYTES, mock_tile_bytes());
    CHECK_EQ(CRAM_BYTES, mock_palette_bytes());
    CHECK_EQ(SCREEN_TITLE, screen_current());
    CHECK(line_has(5u, "SCOUNDREL"));
    CHECK(line_has(16u, "PRESS START"));
    CHECK_EQ(0u, screen_line_overflow());
    /* The bank goes in while the display is off: the VDP is not drawing with it then, and 8 KB is
       not a blanking's work. The frame boundary is reached, which is what says the loop is running
       against the hardware and not past it. */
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
       shuffle is a function of - and this line is the only place a player ever reads it, so the
       number has to be the number. Measured on the cartridge: the chain narrowed the seed to 16 bits
       and printed it through the signed formatter, and a run dealt from a seed whose low 16 bits are
       0x869D printed `SEED -31003`. A seed has no sign, and nobody can ask for -31003.

       A check on the label alone is what let that through: it passed on `-31003`. */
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

/* ── a frame's cost, and the diff that keeps it down ─────────────────────────────────────────── */

static void test_frame_cost_is_bounded(void)
{
    uint8_t i;
    uint16_t worst = 0u;
    start_game(99u);
    for (i = 0; i < 60u; i++) {
        play_pad(i % 4u == 0u ? PAD_RIGHT : 0u);
        play_frame();
        play_pad(0);
        play_frame();
        if (mock_map_bytes() > worst) {
            worst = mock_map_bytes();
        }
    }
    /* A name-table row is 32 cells of two bytes: 64 port writes. The budget is in rows, so the most
       one frame may be asked to carry is ROWS_PER_FLUSH * 64. The number of rows is a claim about the
       **blanking**, so it is not settled here: the port's own probe publishes the scanline the flush
       entered on, the scanline the last byte left on, and a count of the frames whose last byte landed
       after the beam was back in the picture. The ROM gate reads those, on the cartridge, and screen.h
       keeps the measurement that set the budget. */
    CHECK(worst <= (uint16_t)(ROWS_PER_FLUSH * 64u));
}

static void test_idle_frame_writes_nothing(void)
{
    uint8_t i;
    uint16_t flushed;
    uint16_t sent;
    start_game(7u);
    for (i = 0; i < 20u; i++) {
        play_frame();
    }
    CHECK_EQ(0u, mock_map_bytes());
    flushed = screen_sat_flushes();
    for (i = 0; i < 10u; i++) {
        play_frame();
    }
    /* **No** sprite upload at all: the staged table is the VDP's table, the boot parked the other 60
       slots with the whole-table upload, and nothing moved the four live ones, so there is nothing
       for the frame to send. This is a measured saving - the upload's 18 writes of address setup and
       runs cost 14 scanlines, 193 to 207 on the cartridge, a fifth of the blanking the name-table
       rows spend - and the counter that says a frame paid for the table twice is `sat_flushes`. */
    CHECK_EQ(0u, (uint16_t)(screen_sat_flushes() - flushed));
    CHECK_EQ(0u, screen_sat_dirty());
    /* And a cursor move is exactly one upload: the frame that moves it is the frame that sends it. */
    sent = mock_sat_bytes();
    tap(PAD_RIGHT);
    play_frame();
    CHECK_EQ(1u, (uint16_t)(screen_sat_flushes() - flushed));
    CHECK_EQ(12u, (uint16_t)(mock_sat_bytes() - sent));
}

/* The frame boundary: one wait per frame, and one only. On the cartridge the wait is the V-counter
   reaching line 192 - gg_hardware.h keeps the measurement that put the port there and not on the
   status register's vblank flag, which is a poll that parks the CPU on a Game Gear image - so the
   number of waits is the number of frames the loop has actually kept time for, and the polls it
   spent are what the emulator's probe publishes. The mock has no beam, so what is provable here is
   the cadence: exactly one boundary per `play_frame`, none on a frame that does not flush, and the
   cost of the sprite plane settled at the four live slots (12 writes) where the whole table is 192. */
static void test_the_frame_boundary_keeps_time(void)
{
    uint8_t i;
    uint16_t waits;
    uint16_t bytes;
    start_game(11u);
    waits = gg_vblank_waits();
    bytes = mock_sat_bytes();
    for (i = 0; i < 30u; i++) {
        play_frame();
    }
    CHECK_EQ(30u, (uint16_t)(gg_vblank_waits() - waits));
    /* 30 quiet frames: the sprite plane costs **nothing**, because the staged table has not moved.
       The whole table every frame would be 5 760 port writes, and four live slots every frame 360;
       the cartridge's measurement - 14 scanlines per upload - is what made the frame ask for 0 when
       there is nothing to send. The pair the probe publishes, `sat_flushes` and `sat_bytes`, is what
       says the same on the cartridge. */
    CHECK_EQ(0u, (uint16_t)(mock_sat_bytes() - bytes));
    CHECK_EQ(0u, gg_vblank_spin_last()); /* no beam here: the polls are the cartridge's to spend */
    CHECK_EQ(0x3Eu, gg_vblank_status()); /* the byte the cartridge reads at $BF: flags, no bit 7 */
}

static void test_a_new_screen_repaints(void)
{
    start_game(7u);
    tap(PAD_UP);
    /* The mode strip is the one line the UI owns outright: turning it on has to reach the map. */
    CHECK(line_has(ROW_MODE, "FIGHT WITH WEAPON"));
    tap(PAD_UP);
    CHECK(!line_has(ROW_MODE, "FIGHT WITH WEAPON"));
}

/* ── input: what each button does, seen on the tiles ─────────────────────────────────────────── */

static void test_cursor_moves_and_wraps(void)
{
    uint8_t i;
    start_game(1234u);
    CHECK_EQ(0u, screen_room_cursor());

    tap(PAD_RIGHT);
    CHECK_EQ(1u, screen_room_cursor());
    tap(PAD_LEFT);
    CHECK_EQ(0u, screen_room_cursor());

    /* The cursor walks the room's cards and wraps at both ends, so a player never has to count
       presses to get back to the first card. */
    for (i = 0; i < 8u; i++) {
        tap(PAD_LEFT);
    }
    CHECK(screen_room_cursor() < state.room_length);
    for (i = 0; i < 8u; i++) {
        tap(PAD_RIGHT);
    }
    CHECK(screen_room_cursor() < state.room_length);
    CHECK(cursor_is_a_box());
}

static void test_avoid_takes_no_damage(void)
{
    uint8_t health_before;
    uint8_t i;
    start_game(1234u);
    health_before = state.player.health;
    for (i = 0; i < 12u; i++) {
        tap(PAD_B2);
    }
    CHECK_EQ(health_before, state.player.health);
}

static void test_avoid_is_refused_once_a_card_is_engaged(void)
{
    start_game(1234u);
    tap(PAD_B1);
    tap(PAD_B2);
    CHECK(line_has(ROW_MESSAGE, "TOO LATE"));
}

static void test_avoid_twice_in_a_row_is_refused(void)
{
    start_game(1234u);
    tap(PAD_B2);
    CHECK(line_has(ROW_MESSAGE, "SLIPPED PAST"));
    tap(PAD_B2);
    /* The message is wrapped at the screen width, so a long refusal is spread over the two message
       rows: the whole sentence is on the screen, in pieces. */
    CHECK(line_has(ROW_MESSAGE, "CANNOT"));
    CHECK(line_has((uint8_t)(ROW_MESSAGE + 1u), "TWICE"));
}

static void test_fighting_everything_ends_a_run(void)
{
    uint8_t i;
    start_game(1234u);
    for (i = 0; i < 120u; i++) {
        tap(PAD_B1);
        if (screen_current() == SCREEN_GAME_OVER) {
            break;
        }
    }
    CHECK_EQ(SCREEN_GAME_OVER, screen_current());
    CHECK(line_has(4u, "SLAIN") || line_has(4u, "ESCAPED"));
    CHECK(line_has(16u, "PRESS START"));
    /* The two numbers on this panel, and the difference between them: the **score** is a signed
       quantity, so a run that ends in the red prints its `-` (measured on the cartridge: SCORE
       -176); the **seed** is a bit pattern, so it prints no sign at all. Both are asserted because
       one formatter served both, and the one that was wrong was the seed. */
    CHECK(line_has(7u, "SCORE -"));
    CHECK(!line_has(12u, "-"));
    CHECK_EQ(0u, screen_line_overflow());
}

static void test_engaging_says_what_happened(void)
{
    start_game(2026u);
    tap(PAD_B1);
    /* Every card says something when it is engaged: a hit, a heal, a weapon, a potion. A silent
       engage is a card that looks like it did nothing. */
    CHECK(screen_message()[0] != '\0');
    CHECK(mock_sfx_count() > 0u);
}

/* The cursor belongs to the room and to nothing else: its four corner sprites are staged and
   uploaded every frame, so a screen that leaves them alone goes on drawing them. Measured on the
   sibling port's cartridge, the box survived the death and sat on the game-over panel, at the card
   band - the panel paints no cards, so nothing was ever going to overwrite it. On this hardware the
   guard parks the slots at Y = $E0, below the 192 visible lines, and **not** at $D0, which the VDP
   reads as "stop scanning slots here": a hidden slot in front of a live one would hide the live one
   too. */
static void test_the_cursor_is_only_the_rooms(void)
{
    uint8_t i;
    start_game(4242u);
    CHECK(screen_current() == SCREEN_ROOM);
    CHECK(cursor_is_a_box());
    for (i = 0u; i < 120u && screen_current() != SCREEN_GAME_OVER; i++) {
        tap(PAD_B1);
    }
    CHECK(screen_current() == SCREEN_GAME_OVER);
    CHECK(!cursor_is_a_box());
    /* Parked below the picture: staged, and as the upload left it in VRAM. */
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)screen_sat_y(0u));
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)screen_sat_y(1u));
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)screen_sat_y(2u));
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)screen_sat_y(3u));
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)mock_sat()[0]);
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)mock_sat()[1]);
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)mock_sat()[2]);
    CHECK_EQ(SPRITE_Y_HIDDEN, (uint16_t)mock_sat()[3]);
    tap(PAD_START);
    CHECK(screen_current() == SCREEN_TITLE);
    CHECK(!cursor_is_a_box());
}

/* The card that ends a run has to be on the screen that says the run ended. Found on the sibling
   port's cartridge: the end panel drew no message at all, so the two message rows held the text the
   last press of the *room* had written - the monster of the room before - and the card that killed
   the player was nowhere on the screen whose whole job is to say why the run stopped. So the press's
   own card, read off the room at the cursor before the press, has to be what the message says and
   what the row the screens painted reads. The suite deals from its own seed; what is pinned is the
   relation, not one run. */
static void test_the_death_names_the_card_that_killed_the_player(void)
{
    uint8_t card = 0u;
    uint8_t i;
    int seen_over = 0;
    char want[32];
    start_game(2026u);
    for (i = 0u; i < 120u; i++) {
        card = state.room[screen_room_cursor()];
        tap(PAD_B1);
        if (screen_current() == SCREEN_GAME_OVER) {
            seen_over = 1;
            break;
        }
    }
    CHECK(seen_over);
    CHECK_EQ(GAME_LOST, game_status(&state));
    CHECK(is_monster(card));
    snprintf(want, sizeof(want), "THE %s HITS YOU", card_face_str(card));
    /* A new screen paints 18 rows and the flush carries them over frames, so the frame that ends a
       run leaves the screen owing VRAM, and the rows arrive in the frames after it. The end screen is
       the one screen that never repaints - the run is over, the view stops changing - so this is the
       stream that has to finish on its own, and `screen_rows_dirty` is how the suite says it did. */
    for (i = 0u; i < 24u; i++) {
        play_pad(0);
        play_frame();
    }
    CHECK_EQ(0u, screen_rows_dirty());
    /* The card that ended the run, on the screen that says it ended: the engine's account of the
       press (the room's card at the cursor, read before it) against the message the UI left and the
       row the screens painted. */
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
    tap(PAD_UP);
    CHECK_EQ(1u, play_weapon_mode());
    tap(PAD_UP);
    CHECK_EQ(0u, play_weapon_mode());
}

static void test_start_restarts_a_finished_run(void)
{
    uint8_t i;
    start_game(1234u);
    for (i = 0; i < 120u; i++) {
        tap(PAD_B1);
        if (screen_current() == SCREEN_GAME_OVER) {
            break;
        }
    }
    tap(PAD_START);
    CHECK_EQ(SCREEN_TITLE, screen_current());
    tap(PAD_START);
    CHECK_EQ(SCREEN_ROOM, screen_current());
    CHECK(state.player.health > 0u);
    /* The score is derived from the state (the monsters left in the deck count against the player),
       so a fresh run starts where the rules say it starts, not at zero. */
    CHECK_EQ(state.score, game_score(&state));
}

/* The room's cards, read back off the tiles: rank in the top left, the suit's letter beside it, the
   kind's icon in the middle, a frame all the way round. A player decides from the rank and the letter
   - a monster's value, a weapon's rank, a potion's suit - so a card whose face does not match the
   byte the rules are holding is the worst kind of display bug. */
static void test_the_cards_read_as_their_cards(void)
{
    const uint8_t *map = screen_map();
    uint8_t slot;
    uint8_t base;
    char rank[4];
    char want;
    for (slot = 0u; slot < state.room_length; slot++) {
        uint8_t card = state.room[slot];
        uint8_t x = (uint8_t)(slot * CARD_TILE_W);
        uint8_t y = CARD_BAND_ROW;
        int r = 0;
        /* 11..14 as J Q K A, 2..10 as their digits - asked of the screens' own rule, because the
           face is only worth checking against the name the lists and the messages spell. */
        card_rank_face(card, rank, sizeof(rank));
        for (r = 0; rank[r] != 0; r++) {
            CHECK_EQ(GLYPH(rank[r]), map[AT((uint8_t)(y + 1u), (uint8_t)(x + 1u + r))]);
        }
        want = "HDSC"[card_suit(card)];
        /* The letter sits right behind the rank, so the row spells "2H", "10S", "KC" - and the cell
           is the letter **tile**, in the kind's colour, not the silhouette the face used to show. */
        CHECK_EQ(suit_letter_tile(card), map[AT((uint8_t)(y + 1u), (uint8_t)(x + 1u + r))]);
        CHECK_EQ(GLYPH((uint8_t)want), GLYPH_BASE + (uint8_t)want - 32u);
        CHECK(suit_tile(card) != map[AT((uint8_t)(y + 1u), (uint8_t)(x + 1u + r))]);
        /* The centre is the card's kind, and it is 16x16: all four cells of the icon, in the order
           tl, tr, bl, br. A face that spells the suit at 8x8 in the corner and leaves the middle
           paper fails here. */
        base = centre_tile(card);
        CHECK_EQ(base, map[AT((uint8_t)(y + 2u), (uint8_t)(x + 1u))]);
        CHECK_EQ((uint8_t)(base + 1u), map[AT((uint8_t)(y + 2u), (uint8_t)(x + 2u))]);
        CHECK_EQ((uint8_t)(base + 2u), map[AT((uint8_t)(y + 3u), (uint8_t)(x + 1u))]);
        CHECK_EQ((uint8_t)(base + 3u), map[AT((uint8_t)(y + 3u), (uint8_t)(x + 2u))]);
        /* The frame's corners, and the middle of its top and bottom edges, so the card has an edge
           all the way round that the cursor can sit on. */
        CHECK_EQ(TILE_FRAME_TL, map[AT(y, x)]);
        CHECK_EQ(TILE_FRAME_BR, map[AT((uint8_t)(y + 4u), (uint8_t)(x + 4u))]);
        CHECK_EQ(TILE_FRAME_MT, map[AT(y, (uint8_t)(x + 2u))]);
        CHECK_EQ(TILE_FRAME_MB, map[AT((uint8_t)(y + 4u), (uint8_t)(x + 2u))]);
    }
    CHECK(state.room_length > 0u);
}

/* The attribute byte is the other half of every cell, and the port promises one value: no flip, no
   second palette, no priority. It is asserted here because a cell is two bytes and a drawing path
   that writes the tile and forgets the attribute leaves a flipped or recoloured cell - the kind of
   breakage that shows up in a screenshot as a card mirrored, with every tile number correct. */
static void test_the_cell_attributes_are_the_ones_the_port_promises(void)
{
    const uint8_t *map = screen_map();
    uint16_t i;
    for (i = 0u; i < MAP_RAM_BYTES; i += 2u) {
        CHECK_EQ(CELL_ATTR_NONE, map[i + 1u]);
    }
}

/* The letter is the kind, in the one spelling the rest of the game uses: hearts heal, diamonds arm,
   spades and clubs hurt. The face's letter and the rules' predicate are the same statement, so the
   deck is walked here: a card drawn as a potion by the rules and lettered S is a card the player
   reads wrong. On this port the letter is also the **colour**, so the walk asks the same question of
   the tile: a potion has to be the red H, not an ink one. */
static void test_the_suit_letter_is_the_kind_the_rules_use(void)
{
    uint8_t i;
    uint8_t letter;
    for (i = 0u; i < state.deck_length; i++) {
        letter = (uint8_t)suit_letter(state.deck[i]);
        CHECK_EQ((uint8_t)"HDSC"[card_suit(state.deck[i])], letter);
        if (is_potion(state.deck[i])) {
            CHECK_EQ('H', letter);
            CHECK_EQ(TILE_LETTER_H, suit_letter_tile(state.deck[i]));
        }
        if (is_weapon(state.deck[i])) {
            CHECK_EQ('D', letter);
            CHECK_EQ(TILE_LETTER_D, suit_letter_tile(state.deck[i]));
        }
        if (is_monster(state.deck[i])) {
            CHECK(letter == 'S' || letter == 'C');
            CHECK(suit_letter_tile(state.deck[i]) == TILE_LETTER_S
                  || suit_letter_tile(state.deck[i]) == TILE_LETTER_C);
        }
    }
    /* a dealt game's deck: 44 cards, 4 of them in the room, so the walk is a deck's */
    CHECK(state.deck_length == 40u);
}

/* A card has one name on this screen, and it is the face's. The rank's raw number is the engine's
   fact - a monster hits for its rank, a weapon wears at it - and printing *that* on a line is how a
   screen comes to say "THE 14S HITS YOU" for the card whose face says "AS": a card the player cannot
   find on the table, in the sentence that explains why they died. So the name is the face's, in the
   HUD's weapon slot, on the engagement list, in the message that ends a run, and on the face - all
   four spelled by the one rule, `card_face`, which the suite asks rather than copies. */
static void test_a_card_is_named_the_way_its_face_names_it(void)
{
    static const char *rank_text[] = { "2", "9", "10", "J", "Q", "K", "A" };
    static const uint8_t ranks[] = { 2u, 9u, 10u, 11u, 12u, 13u, 14u };
    char rank[4];
    char want[16];
    uint8_t suit;
    uint8_t i;
    start_game(2026u);
    for (suit = 0u; suit < 4u; suit++) {
        for (i = 0u; i < 7u; i++) {
            uint8_t card = (uint8_t)((suit << 6) + (ranks[i] - 2u));
            card_rank_face(card, rank, sizeof(rank));
            CHECK(strcmp(rank, rank_text[i]) == 0);
            snprintf(want, sizeof(want), "%s%c", rank, "HDSC"[suit]);
            CHECK(strcmp(card_face_str(card), want) == 0);
        }
    }
    /* No card on a dealt deck is named by a raw rank: 11..14 in a name means a line printed the
       engine's number, and the four letters are the only spelling a name may have. */
    for (i = 0u; i < state.deck_length; i++) {
        const char *name = card_face_str(state.deck[i]);
        CHECK(strstr(name, "11") == NULL);
        CHECK(strstr(name, "12") == NULL);
        CHECK(strstr(name, "13") == NULL);
        CHECK(strstr(name, "14") == NULL);
        CHECK(name[0] != '\0');
        CHECK(strchr("HDSC", name[strlen(name) - 1u]) != NULL);
    }
    /* The engagement list and the weapon slot, painted, in the widest line the list can reach: three
       cards, all "10S", which is 20 columns - the window, with nothing to spare. */
    for (i = 0u; i < 3u; i++) {
        state.engaged[i] = (uint8_t)((0u << 6) + (10u - 2u)); /* 10 of hearts, the longest name */
    }
    state.engaged_count = 3u;
    state.player.weapon_card = state.room[0];
    tap(PAD_LEFT);
    CHECK(line_has(ROW_ROOM, card_face_str(state.engaged[0])));
    CHECK(line_has(ROW_WEAPON, card_face_str(state.room[0])));
    CHECK_EQ(0u, screen_line_overflow());
}

/* Colour is spent on kind, and the claim is in CRAM: the red the potion's letter is drawn in is
   red-dominant, the gold the weapon's is drawn in is red and green with the blue kept down, and the
   ink a monster is drawn in is not bright. The background has one palette, so this table is the only
   place colour exists - and a colour that says "kind" is a rule about the screen, so it is a check,
   not a taste. */
static void test_the_kind_colours_are_the_colours_the_rules_use(void)
{
    const uint8_t *p = art_palette;
    uint8_t heart_r = (uint8_t)(p[PAL_HEART * 2u] & 0x0Fu);
    uint8_t heart_g = (uint8_t)(p[PAL_HEART * 2u] >> 4);
    uint8_t heart_b = (uint8_t)(p[PAL_HEART * 2u + 1u] & 0x0Fu);
    uint8_t gold_r = (uint8_t)(p[PAL_DIAMOND * 2u] & 0x0Fu);
    uint8_t gold_g = (uint8_t)(p[PAL_DIAMOND * 2u] >> 4);
    uint8_t gold_b = (uint8_t)(p[PAL_DIAMOND * 2u + 1u] & 0x0Fu);
    uint8_t ink_r = (uint8_t)(p[PAL_INK * 2u] & 0x0Fu);
    uint8_t ink_g = (uint8_t)(p[PAL_INK * 2u] >> 4);
    uint8_t ink_b = (uint8_t)(p[PAL_INK * 2u + 1u] & 0x0Fu);

    CHECK(heart_r > heart_g && heart_r > heart_b); /* the heal is red */
    CHECK(gold_r > 7u && gold_g > 7u && gold_b < gold_g); /* the weapon is gold, not white */
    CHECK(ink_r < 8u && ink_g < 8u && ink_b < 8u); /* and a monster is ink, not bright */
    /* The kind colours are not all one colour, which is the whole point of spending CRAM on them. */
    CHECK(heart_r != gold_r || heart_g != gold_g || heart_b != gold_b);
    CHECK(heart_r != ink_r || heart_g != ink_g || heart_b != ink_b);
}

/* An engaged card says so without covering up what it is. The ring used to sit in the face's centre,
   and the centre is the icon's cell: a mark over the shape, on the one cell that says a monster is a
   club and not a spade. So the mark is at the face's bottom right, and the icon keeps its 2x2 block.
   A room card is on the engagement list when the room is completed - its last card is kept - so the
   suite puts one there and reads the face back. */
static void test_an_engaged_card_keeps_its_icon(void)
{
    const uint8_t *map = screen_map();
    uint8_t card = state.room[0];
    uint8_t base = centre_tile(card);
    uint8_t x = 0u;
    uint8_t y = CARD_BAND_ROW;

    state.engaged[0] = card;
    state.engaged_count = 1u;
    tap(PAD_LEFT); /* the view changed, so the room repaints with the mark on it */

    CHECK_EQ(base, map[AT((uint8_t)(y + 2u), (uint8_t)(x + 1u))]);
    CHECK_EQ((uint8_t)(base + 1u), map[AT((uint8_t)(y + 2u), (uint8_t)(x + 2u))]);
    CHECK_EQ((uint8_t)(base + 2u), map[AT((uint8_t)(y + 3u), (uint8_t)(x + 1u))]);
    CHECK_EQ((uint8_t)(base + 3u), map[AT((uint8_t)(y + 3u), (uint8_t)(x + 2u))]);
    CHECK_EQ(TILE_MARK, map[AT((uint8_t)(y + 3u), (uint8_t)(x + 3u))]);
}

/* ── the platform's own rules, asserted where they can bite ──────────────────────────────────── */

/* One 256-tile bank, read by the background and the sprites both: the VDP is configured with the two
   tile bases on the same $2000, so the byte the SAT carries is a tile index in the bank the map
   indexes, with no relocation and no "sprite tiles live below 128" rule (the sibling port needed
   one; this hardware does not).

   What is asserted is the thing that a shared bank makes checkable: the sprite's tile index names a
   bitmap that is **in the bank**, byte for byte as the art gives it. A boot upload that wrote the
   bank at the wrong stride, or an SAT byte that names a blank tile, shows up here as a byte
   mismatch, and the screen shows a cursor drawn from a letter. */
static void test_the_sprite_tiles_are_in_the_bank_the_map_reads(void)
{
    const uint8_t *sat = mock_sat();
    const uint8_t *bank = mock_vram_tiles();
    uint8_t slots[4];
    uint8_t n;
    uint8_t i;
    start_game(1234u);
    sat = mock_sat();
    bank = mock_vram_tiles();
    slots[0] = 0u;
    slots[1] = 1u;
    slots[2] = 2u;
    slots[3] = 3u;
    n = 0u;
    for (i = 0u; i < 4u; i++) {
        uint8_t tile = sat[0x80u + (uint16_t)slots[i] * 2u + 1u];
        uint16_t at = (uint16_t)tile * TILE_BYTES;
        uint8_t k;
        int same = 1;
        int inked = 0;
        if (sat[slots[i]] == SPRITE_Y_HIDDEN) {
            continue;
        }
        for (k = 0u; k < TILE_BYTES; k++) {
            if (bank[at + k] != art_tiles[at + k]) {
                same = 0;
            }
            if (art_tiles[at + k] != 0u) {
                inked = 1;
            }
        }
        CHECK(same); /* the boot upload, at the right offset, byte for byte */
        CHECK(inked); /* and the tile it names has a bitmap, so the cursor is not a blank cell */
        n++;
    }
    CHECK_EQ(CURSOR_SPRITES, n);
}

/* The SAT's coordinates are **hardware** coordinates: the LCD shows pixels (48,24)..(207,167) of the
   256x192 framebuffer, so a sprite at X 48, Y 24 is at the window's top-left, and a cursor placed in
   window coordinates draws a tile and a half above and left of the cards it is pointing at. */
static void test_sprites_are_on_screen(void)
{
    const uint8_t *sat = mock_sat();
    uint8_t slot;
    start_game(1234u);
    sat = mock_sat();
    for (slot = 0u; slot < CURSOR_SPRITES; slot++) {
        CHECK(sat[slot] >= VIS_Y0 && sat[slot] <= VIS_Y1);
        CHECK(sat[0x80u + (uint16_t)slot * 2u] >= VIS_X0
              && sat[0x80u + (uint16_t)slot * 2u] <= VIS_X1);
    }
}

/* The window is a window. The name table is 32x28 and the LCD shows columns 6..25, rows 3..20, so a
   layout written in framebuffer coordinates puts the card band in rows 0..4 - above the picture - and
   the game has cards, a full engagement list and no card band: every tile matches the art,
   `verified:true`, and the screenshot is a wall.

   The screens' ground is the whole table: `fill_all` lays the frame tile under every cell, visible
   and not, and the margin is never shown. So the margin is asserted to be **ground**, and the window
   to be the only place the layout draws: a margin cell carrying a glyph is content the player cannot
   see, which is the same defect wearing a disguise. */
static void test_only_the_window_is_drawn(void)
{
    const uint8_t *map = screen_map();
    uint8_t col;
    uint8_t row;
    uint16_t drawn = 0u;

    start_game(1234u);
    for (row = 0u; row < MAP_ROWS; row++) {
        for (col = 0u; col < MAP_COLS; col++) {
            int in_window = row >= VIS_ROW0 && row < (uint8_t)(VIS_ROW0 + VIS_ROWS) && col >= VIS_COL0
                && col < (uint8_t)(VIS_COL0 + VIS_COLS);
            if (!in_window) {
                CHECK_EQ(TILE_WALL, map[(uint16_t)row * 64u + (uint16_t)col * 2u]);
            }
        }
    }
    /* And the window is not empty: the HUD's first row is the row the layout says it is, and it is
       full of glyphs, not wall. */
    for (col = 0u; col < VIS_COLS; col++) {
        if (map[AT(0u, col)] != TILE_WALL) {
            drawn++;
        }
    }
    CHECK(drawn >= 8u);
}

/* Text past column 20 is not drawn: the tail is simply gone. So a line that asks for more columns
   than the screen has is a state whose numbers no longer fit the layout, and the meter is
   `screen_widest`, which records the widest line the screens were ever asked to draw.

   The sibling port's cartridge is what earned this check. The staged map's page overlapped the
   linker's data, so every uploaded row wrote tile numbers through the game state; the state came out
   health 201, deck_length 255, attached_count 255, and the HUD asked for a 23-column line "HEALTH
   201/20 DECK 255" and drew the first 20 of it. Every tile matched the art, the map the hardware was
   drawing equalled the staged map cell for cell, `verified:true`, and the game was unplayable. One
   number over a whole run is what names that class of breakage on the host, where a row upload
   cannot scribble the state. */
static void test_no_line_asks_for_more_columns_than_there_are(void)
{
    uint8_t i;
    start_game(4242u);
    for (i = 0; i < 60u; i++) {
        play_pad(i % 5u == 0u ? PAD_B1 : (i % 5u == 1u ? PAD_B2 : (i % 5u == 2u ? PAD_UP : 0u)));
        play_frame();
        play_pad(0);
        play_frame();
    }
    CHECK(screen_widest() <= VIS_COLS);
}

/* And the HUD's numbers are the state's numbers, read off the map as glyphs: the screens read the
   state through a pointer, the engine wrote the state, and the tiles on the map have to say the same
   thing. A drawing path reading somewhere else shows up here, not only on a screenshot. */
static void test_the_hud_says_what_the_state_holds(void)
{
    char want[40];
    char tail[8];

    start_game(77u);
    snprintf(want, sizeof(want), "HEALTH %u/%u DECK %u", (unsigned)state.player.health,
             (unsigned)MAX_HEALTH, (unsigned)state.deck_length);
    CHECK_EQ(0, strcmp(mock_map_line(0), want));
    snprintf(want, sizeof(want), "WEAPON -- TAKEN %u", (unsigned)state.player.attached_count);
    CHECK_EQ(0, strncmp(mock_map_line(1), want, strlen(want)));
    /* the tail of the line, as drawn: the mock pads a non-glyph cell with '.', so a short number
       says so, and a long one runs into the next field's text */
    snprintf(tail, sizeof(tail), "%s", mock_map_line(1) + strlen(want));
    CHECK(tail[0] == '.' || (tail[0] >= '0' && tail[0] <= '9'));
}

/* The streamed repaint arrives. The flush carries ROWS_PER_FLUSH dirty rows a frame, so a screen
   change is spread over frames, and the name table the VDP scans has to catch up with the staged map
   and then stay there: a row that is sent once and never re-sent is a hole in the screen for the
   rest of the game. The cartridge's half of that is the scanline pair and the ROM gate's byte
   compare; the host half is here. */
static void test_a_repaint_streams_to_completion(void)
{
    uint8_t i;
    uint8_t row;
    uint8_t col;
    const uint8_t *hw;
    const uint8_t *staged;
    uint16_t mismatched;

    start_game(31u);
    for (i = 0; i < (uint8_t)(VIS_ROWS / ROWS_PER_FLUSH + 6u); i++) {
        play_frame();
    }
    hw = mock_vram_map();
    staged = screen_map_cells;
    mismatched = 0u;
    for (row = 0u; row < VIS_ROWS; row++) {
        for (col = 0u; col < VIS_COLS; col++) {
            if (hw[AT(row, col)] != staged[AT(row, col)]) {
                mismatched++;
            }
        }
    }
    CHECK_EQ(0u, mismatched);

    /* Settled means settled: an unchanged state writes no map bytes, so the screen it drew is final,
       and the sprite upload keeps its one-per-frame cadence. */
    for (i = 0; i < 10u; i++) {
        play_frame();
    }
    CHECK_EQ(0u, mock_map_bytes());
}

static void test_a_long_run_stays_sane(void)
{
    uint16_t round;
    uint8_t settle;
    /* 32 bits, and that is not laziness: a full-window flush is 18 rows of 64 bytes, so a 16-bit
       sum of 800 frames wraps past 65 535 and can land on exactly 0 - which is what this test's
       number did the day the row budget went from one row to the whole window. */
    uint32_t painted = 0u;
    start_game(2026u);
    for (round = 0; round < 400u; round++) {
        play_pad((uint8_t)(round % 7u == 0u ? PAD_B1 : (round % 5u == 0u ? PAD_B2 : PAD_RIGHT)));
        play_frame();
        /* The press's frame: the most one frame may be asked to carry is the budget's rows, 64 bytes
           apiece, and the rows that did not fit stay on the dirty list for the next frame rather than
           being lost. */
        CHECK(mock_map_bytes() <= (uint16_t)(ROWS_PER_FLUSH * 64u));
        painted = painted + mock_map_bytes();
        play_pad(0);
        play_frame();
        /* A repaint is a stream: the rows a frame cannot carry are still on their way, so the release
           frame can legitimately be carrying bytes. The diff is proved where it can be proved - after
           the stream has arrived - and the bound is the budget's own: 18 rows at ROWS_PER_FLUSH a
           frame, plus one, is the most a screen change can take. A stream that never ends fails the
           settle bound, and a screen that repaints itself fails the byte check after it. */
        for (settle = 0u; settle < (uint8_t)(VIS_ROWS / ROWS_PER_FLUSH + 2u); settle++) {
            if (screen_rows_dirty() == 0u) {
                break;
            }
            play_frame();
            painted = painted + mock_map_bytes();
        }
        CHECK_EQ(0u, screen_rows_dirty());
        play_frame();
        /* The quiet frame, with nothing pressed, the state untouched and the stream arrived: **no map
           bytes at all**. That is the redraw diff, and it is what a frame costs on this hardware. */
        CHECK_EQ(0u, mock_map_bytes());
        if (screen_current() == SCREEN_GAME_OVER) {
            tap(PAD_START);
            tap(PAD_START);
        }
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
    test_the_frame_boundary_keeps_time();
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
    test_the_cell_attributes_are_the_ones_the_port_promises();
    test_the_suit_letter_is_the_kind_the_rules_use();
    test_a_card_is_named_the_way_its_face_names_it();
    test_the_kind_colours_are_the_colours_the_rules_use();
    test_an_engaged_card_keeps_its_icon();
    test_the_sprite_tiles_are_in_the_bank_the_map_reads();
    test_sprites_are_on_screen();
    test_only_the_window_is_drawn();
    test_no_line_asks_for_more_columns_than_there_are();
    test_the_hud_says_what_the_state_holds();
    test_a_repaint_streams_to_completion();
    test_a_long_run_stays_sane();
    return test_summary();
}
