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

/* screen.c's per-flush budget, restated here so the test catches it growing past a vblank. */
#define ROWS_PER_FLUSH 8u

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

/* the four cursor sprites as the DMA left them in OAM: the box around the chosen card */
static int cursor_is_a_box(void)
{
    const uint8_t *oam = mock_oam();
    return oam[2] == TILE_CURSOR_TL && oam[6] == TILE_CURSOR_TR && oam[10] == TILE_CURSOR_BL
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
    /* 8 rows of 20 columns is the most one vblank is asked to carry, and the map writes go inside
       it. Past that a frame's screen arrives torn, which is the bug the budget is for. */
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
        (void)want;
        CHECK_EQ(suit_tile(card), map[(uint16_t)(y + 1u) * GB_MAP_COLS + x + 3u]);
        /* the frame's corners, so the card has an edge the cursor can sit on */
        CHECK_EQ(TILE_FRAME_TL, map[y * GB_MAP_COLS + x]);
        CHECK_EQ(TILE_FRAME_BR, map[(uint16_t)(y + 4u) * GB_MAP_COLS + x + 4u]);
    }
    CHECK(state.room_length > 0u);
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
    test_weapon_mode_toggles();
    test_start_restarts_a_finished_run();
    test_the_cards_read_as_their_cards();
    test_sprite_tiles_reach_the_sprite_block();
    test_sprites_are_on_screen();
    test_a_long_run_stays_sane();
    return test_summary();
}
