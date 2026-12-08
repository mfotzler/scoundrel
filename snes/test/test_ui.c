/* Headless tests for the SNES UI layer, driven through the mock SDK.
 * These exercise screens, input mapping, card sprites and messages; the rules
 * themselves are covered by test_game.c. Mirrors the scripted CLI playthrough
 * tests.
 */
#include "../mock/snes.h"
#include "../assets/art.h"
#include "../assets/wall.h"
#include "../src/game/cards.h"
#include "../src/ui/snes/ui.h"

#include <stdio.h>
#include <string.h>

/* The card band layout (CARD_X/CARD_Y/CARD_TILES/SPRITE_CURSOR/SPRITE_TILE)
 * comes from src/ui/snes/ui.h, so the tests assert the positions the UI
 * actually uses instead of a copy that can drift. */

/* The VRAM map, mirrored from src/ui/snes/main.c: the font's block base (a VRAM
 * *word* address, which the chip lands doubled) and how many glyphs the font
 * owns, i.e. how far a map cell's eight tile bits reach. */
#define VRAM_FONT 0x4000
#define FONT_GLYPHS 256

/* The attribute byte a text cell carries: the palette consoleInitDefaultText
 * was init'd with (the UI's TXT_PALNUM, i.e. palette 0 - the same palette the
 * dungeon wall's colors live in) in the attribute's high nibble, plus the
 * bg-priority bit that puts the text in front of the wall. A wall cell carries
 * ART_WALL_ATTR instead, which is how a test tells the two kinds of cell apart.
 * The mock derives its copy from the palette the console was init'd with, so a
 * UI that printed at another palette shows up here. */
#define GLYPH_ATTR (u8)((0 << 4) | (1 << 5))

/* The PPU packs a color as three 5-bit channels. Is it dark enough to be the
 * mortar between the bricks - every channel under half brightness, so a text
 * space reads as a joint in the stone rather than a highlight on it? */
static int mortar_dark(int color) {
    return (color & 0x1F) < 0x10 && ((color >> 5) & 0x1F) < 0x10 && (color >> 10) < 0x10;
}

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) check_true((cond), #cond, __LINE__)

static void check_true(int condition, const char *expr, int line) {
    g_checks++;
    if (!condition) {
        g_failures++;
        printf("FAIL  line %d: %s\n", line, expr);
    }
}

#define CHECK_EQ(actual, expected) check_eq((int)(actual), (int)(expected), #actual, __LINE__)

static void check_eq(int actual, int expected, const char *expr, int line) {
    g_checks++;
    if (actual != expected) {
        g_failures++;
        printf("FAIL  line %d: %s -> got %d, want %d\n", line, expr, actual, expected);
    }
}

/* One frame of controller input. */
static int g_presses;

static void press(u16 pad) {
    g_presses++;
    mock_press(pad);
    ui_frame(padsDown(0));
}

static void frames(int count) {
    int i;
    for (i = 0; i < count; i++) {
        press(0);
    }
}

/* Text the UI renders for a card, e.g. "6C". */
static const char *card_text(uint8_t card) {
    static char text[8];
    const char *suit = "HDSC";
    sprintf(text, "%d%c", card_rank(card), suit[card_suit(card)]);
    return text;
}

static void expect_line(const char *text, int line) {
    g_checks++;
    if (!mock_screen_contains(text)) {
        g_failures++;
        printf("FAIL  line %d: screen missing \"%s\"\n", line, text);
    }
}
#define EXPECT_ON_SCREEN(text) expect_line((text), __LINE__)

static char *fmt(const char *pattern, int value) {
    static char buf[32];
    sprintf(buf, pattern, value);
    return buf;
}

/* The fight message the UI owes a monster: the damage that card dealt. */
static char *hit_text(uint8_t card, int damage) {
    static char buf[48];
    sprintf(buf, "THE %s HITS YOU FOR %d", card_text(card), damage);
    return buf;
}

/* Text keeps a one-column margin on the right: the last glyph of a line must
 * land on column 30 at worst, because a line that reaches column 31 is being
 * clipped by the 32-column map - which is what "falling off the side" looks
 * like on a real screen. Checked on every screen of every playthrough, so a
 * line that only overflows for a big score or a 12-point damage is caught. */
static void check_text_margin(void) {
    uint8_t row;
    for (row = 0; row < 32; row++) {
        const char *line = mock_line(row);
        int last = (int)strlen(line) - 1; /* mock_line trims trailing blanks */
        g_checks++;
        if (last > TEXT_COLS - 2) {
            g_failures++;
            printf("FAIL  row %d: text ends at column %d: \"%s\"\n", row, last,
                   line);
        }
    }
}

/* A centered line starts at (32 - length) / 2. Asserted from the expected
 * string, not from the UI's own arithmetic. */
static void check_centered(uint8_t row, const char *text) {
    int want = (TEXT_COLS - (int)strlen(text)) / 2;
    int got = mock_line_start(row);
    g_checks++;
    if (got != want) {
        g_failures++;
        printf("FAIL  row %d: \"%s\" starts at column %d, expected %d\n", row,
               text, got, want);
    }
}

/* Every line the UI prints, at the widest it can get, with the column it
 * starts from (-1 = centered). The playthroughs never reach some of these
 * extremes - a 12-point damage, a deck full of attached monsters, a four
 * digit score - so the extremes are written out as strings and measured.
 * `left` is where ui.c puts the line; the line must end on column 30 at
 * worst, the margin put_text enforces. */
static void check_line_widths(void) {
    static const struct {
        const char *text;
        int left;
    } lines[] = {
        {"SCOUNDREL", -1},
        {"A CARD CRAWL IN THE DUNGEON", -1},
        {"HEARTS HEAL  DIAMONDS ARM YOU", -1},
        {"SPADES AND CLUBS WILL HURT YOU", -1},
        {"PRESS START TO PLAY", -1},
        {"PRESS START TO PLAY AGAIN", -1},
        {"SNES PORT", -1},
        {"YOU ESCAPED THE DUNGEON", -1},
        {"YOU WERE SLAIN", -1},
        {"SCORE -12345", -1},
        {"HEALTH LEFT 20", -1},
        {"MONSTERS LEFT 26", -1},
        {"HEALTH 20/20", 1},
        {"DECK 44", 20},
        {"WEAPON: 10D absorbs 10", 1},
        {"USED ON:", 1},
        {"14S", 9 + 4 * (ATTACHED_LISTED - 1)},
        {"+7", 29},
        {"14S", 27},
        {">4<", 27},
        {"MONSTER 14S", 1},
        {"A ENGAGE   B AVOID   START NEW", 1},
        {"H=POTION D=WEAPON S/C=MONSTER", 1},
        {"X FIGHT WITH WEAPON: 12 DAMAGE", -1},
        {"YOU MUST COMPLETE THIS ROOM", -1},
        {"THE 14S HITS YOU FOR 12", -1},
        {"YOU CANNOT AVOID TWICE IN A ROW", -1},
        {"THAT WEAPON IS TOO WORN OUT", -1},
        {"YOU EQUIPPED A NEW WEAPON", -1},
        {"YOU DRANK THE POTION", -1},
        {"YOU CANNOT DO THAT", -1},
        {"YOU SLIPPED PAST THE ROOM", -1},
    };
    size_t n = sizeof(lines) / sizeof(lines[0]);
    size_t i;
    for (i = 0; i < n; i++) {
        int len = (int)strlen(lines[i].text);
        int left = lines[i].left < 0 ? (TEXT_COLS - len) / 2 : lines[i].left;
        g_checks++;
        if (left + len > TEXT_COLS - 1) {
            g_failures++;
            printf("FAIL  \"%s\" from column %d ends at %d\n", lines[i].text,
                   left, left + len - 1);
        }
    }
}

/* ------------------------------------------------------------------ tests */

/* Defined below: plays a whole game through the UI. */
static void playthrough_once(uint32_t warmup, int *out_frames, int *out_status);

static void test_title_screen(void) {
    ui_init();
    CHECK_EQ(ui_screen(), SCREEN_TITLE);
    EXPECT_ON_SCREEN("SCOUNDREL");
    EXPECT_ON_SCREEN("PRESS START TO PLAY");
    /* The rule lines are the widest text in the game. Written at a fixed x
     * they ran off the right edge of the 32-column map and lost their last
     * letters on screen, so they are asserted in full and centered. */
    EXPECT_ON_SCREEN("HEARTS HEAL  DIAMONDS ARM YOU");
    EXPECT_ON_SCREEN("SPADES AND CLUBS WILL HURT YOU");
    EXPECT_ON_SCREEN("A CARD CRAWL IN THE DUNGEON");
    EXPECT_ON_SCREEN("SNES PORT");
    check_centered(1, "SCOUNDREL");
    check_centered(2, "A CARD CRAWL IN THE DUNGEON");
    check_centered(15, "PRESS START TO PLAY");
    check_centered(21, "HEARTS HEAL  DIAMONDS ARM YOU");
    check_centered(22, "SPADES AND CLUBS WILL HURT YOU");
    check_centered(26, "SNES PORT");
    check_text_margin();

    press(0);
    CHECK_EQ(ui_screen(), SCREEN_TITLE);
}

static void test_start_game(void) {
    const game_state_t *g;
    uint8_t i;

    ui_init();
    press(KEY_START);
    CHECK_EQ(ui_screen(), SCREEN_ROOM);

    g = ui_game();
    CHECK_EQ(g->status, GAME_IN_PROGRESS);
    CHECK_EQ(g->player.health, MAX_HEALTH);
    CHECK_EQ(g->room_length, ROOM_SIZE);

    EXPECT_ON_SCREEN(fmt("HEALTH %d/20", g->player.health));
    EXPECT_ON_SCREEN(fmt("DECK %d", g->deck_length));
    EXPECT_ON_SCREEN("WEAPON: none");
    EXPECT_ON_SCREEN("A ENGAGE   B AVOID   START NEW");
    for (i = 0; i < g->room_length; i++) {
        EXPECT_ON_SCREEN(card_text(g->room[i]));
    }
}

static void test_cursor_movement(void) {
    ui_init();
    press(KEY_START);
    CHECK_EQ(ui_cursor(), 0);

    press(KEY_RIGHT);
    CHECK_EQ(ui_cursor(), 1);
    press(KEY_DOWN);
    CHECK_EQ(ui_cursor(), 2);
    press(KEY_LEFT);
    CHECK_EQ(ui_cursor(), 1);
    press(KEY_UP);
    CHECK_EQ(ui_cursor(), 0);

    /* wraps around the room */
    press(KEY_LEFT);
    CHECK_EQ(ui_cursor(), 3);
    press(KEY_RIGHT);
    CHECK_EQ(ui_cursor(), 0);

    /* the cursor marker is drawn under the selected card */
    EXPECT_ON_SCREEN(">1<");
    press(KEY_RIGHT);
    EXPECT_ON_SCREEN(">2<");
}

/* The face tile a card must use, mirroring the sheet layout in art.h: faces are
 * 4 tiles, the clubs share the monster tiles, and the rank 10 potion is the
 * rank 9 bottle. */
static int want_face_tile(uint8_t card) {
    int base;
    int rank = card_rank(card);
    switch (card_suit(card)) {
    case SUIT_HEARTS:
        if (rank > 2 + ART_POTION_FACES - 1) {
            rank = 2 + ART_POTION_FACES - 1;
        }
        base = ART_TILE_POTION;
        break;
    case SUIT_DIAMONDS:
        base = ART_TILE_WEAPON;
        break;
    default:
        base = ART_TILE_MONSTER;
        break;
    }
    return base + (rank - 2) * ART_FACE_STRIDE;
}

/* The sprite palette a card is drawn with: clubs are the monster tiles in
 * violet, the rank 10 potion is the rank 9 bottle in gold. */
static int want_palette(uint8_t card) {
    if (card_suit(card) == SUIT_CLUBS) {
        return ART_PAL_CLUB;
    }
    if (card_suit(card) == SUIT_HEARTS && card_rank(card) > 2 + ART_POTION_FACES - 1) {
        return ART_PAL_RADIANT;
    }
    return ART_PAL_MAIN;
}

/* The CGRAM entry the parchment (the pale gold the card backgrounds are filled
 * with) lives at in sprite palette `pal`. The palettes were uploaded in order
 * starting at ART_PAL_CGRAM, so palette pal occupies entry ART_PAL_CGRAM + pal *
 * 16, and the fade writes one entry per palette. */
static int parch_entry(int pal) {
    return ART_PAL_CGRAM + pal * ART_PALETTE_COLORS + ART_PARCH_COLOR;
}

/* The color palette `pal` holds at its parchment index, dimmed to `level`
 * sixteenths - what the fade writes there. Five bits per channel, as the PPU
 * packs them. */
static int parch_color(int pal, int level) {
    static const uint16_t base[ART_PAL_COUNT] = {ART_PARCH_MAIN, ART_PARCH_CLUB,
                                                 ART_PARCH_RADIANT};
    uint16_t b = base[pal];
    return (int)(((b & 0x1F) * level / 16) | ((int)((b >> 5) & 0x1F) * level / 16 << 5) |
                 ((int)((b >> 10) & 0x1F) * level / 16 << 10));
}

/* The sprite band (text rows 4..13, y 32..111) is reserved for the card art:
 * the text layer must never print there, or the 8x8 font lands on the cards.
 * With the dungeon wall the rule gained a second half: the band is also the one
 * region that is NOT wall. The sprites draw over it, so the text layer shows
 * *through* them, and a wall cell there shows the wall through every gap
 * between the card's tiles. Every band cell must therefore be a glyph cell -
 * blank ones, as the old blank-the-map UI wrote. */
static void check_band_is_blank(void) {
    uint8_t row;
    uint8_t col;
    for (row = CARD_Y / 8; row < CARD_Y / 8 + CARD_BAND_ROWS; row++) {
        CHECK_EQ((int)strlen(mock_line(row)), 0);
        for (col = 0; col < 32; col++) {
            CHECK(scr_txt_font_map[row * MAP_ROW + col * 2] < ART_BG_TILE_BASE);
            CHECK_EQ(scr_txt_font_map[row * MAP_ROW + col * 2 + 1], GLYPH_ATTR);
        }
    }
}

/* How strongly wall tile (x, y) is lit by the art's torches: the hot stone
 * (ART_BG_LIGHT) at ART_BG_LIGHT_NEAR tiles out, one level down at the edge of
 * the reach, cold beyond - the lighting model from assets/wall.h's torches,
 * written out here so the test states it rather than reading ui.c. */
static int wall_torch_light(int x, int y) {
    int level = 0;
    int i;
    int dx, dy, distance, near;
    for (i = 0; i < 4; i++) {
        dx = x - art_wall_torches[i][0];
        dy = y - art_wall_torches[i][1];
        dx = dx < 0 ? -dx : dx;
        dy = dy < 0 ? -dy : dy;
        distance = dx > dy ? dx : dy;
        if (distance <= ART_BG_LIGHT) {
            near = distance <= ART_BG_LIGHT_NEAR ? ART_BG_LIGHT : ART_BG_LIGHT - 1;
            if (near > level) {
                level = near;
            }
        }
    }
    return level;
}

/* The brick the wall tile (x, y) belongs to: its place in the brick grid says
 * which tile it is - column class, row parity, chipped (keyed on the same grid
 * position the art cracked it at), and lit. Same formula as ART_BG_TILE. */
static int wall_tile_want(int x, int y) {
    int light = wall_torch_light(x, y);
    int chip = (((x * 0x1F1F + y * 0x7777 + 0x5A5A) & 0xFF) < 0x40);
    return ART_BG_TILE(x % 3, y % 2, chip, light);
}

/* The torches sit in rows no screen prints text on and name torch tiles, and
 * no screen change ever paints over them: asserted on every screen a
 * playthrough passes through, so a layout change that pushes text onto a
 * torch, or a redraw that stopped repainting the wall, shows up. */
static void check_torches_intact(void) {
    uint16_t i;
    for (i = 0; i < 4; i++) {
        CHECK_EQ(scr_txt_font_map[art_wall_torches[i][1] * MAP_ROW
                                       + art_wall_torches[i][0] * 2],
                 art_wall_map[art_wall_torches[i][1] * ART_MAP_COLS
                              + art_wall_torches[i][0]]);
        CHECK_EQ(scr_txt_font_map[art_wall_torches[i][1] * MAP_ROW
                                       + art_wall_torches[i][0] * 2 + 1],
                 ART_WALL_ATTR);
    }
}

/* Which of the three frame tiles each of the 16 slots shows, and with which
 * hardware flip. Written out here on purpose: the point is that ui.c and the
 * screen agree, so the test states the layout rather than reading ui.c. */
static int want_frame_tile(int slot) {
    int row = slot / 4, col = slot % 4;
    if (row == 0 || row == 3) {
        return (col == 0 || col == 3) ? ART_TILE_FRAME_CORNER : ART_TILE_FRAME_TOP;
    }
    if (col == 0 || col == 3) {
        return ART_TILE_FRAME_LEFT;
    }
    return -1; /* the 2x2 middle is the face */
}

static int want_frame_hflip(int slot) {
    return (slot % 4) == 3;
}

static int want_frame_vflip(int slot) {
    return slot >= 12;
}

/* The tile grid addressing, pinned to the numbers the SDK itself uses at run
 * time (AnimatedSprite's sprTiles = {0,2,4,...,14,32}, proved by
 * snes/tools/check_art.py). Written out as literals because SPRITE_TILE is the
 * thing under test: deriving the expectation from the macro proves nothing. */
static void test_sprite_tile_numbers(void) {
    CHECK_EQ(SPRITE_TILE(0), 0);
    CHECK_EQ(SPRITE_TILE(1), 2);
    CHECK_EQ(SPRITE_TILE(7), 14);
    CHECK_EQ(SPRITE_TILE(8), 32);
    CHECK_EQ(SPRITE_TILE(9), 34);
    CHECK_EQ(SPRITE_TILE(124), 488);
    /* every 16x16 tile needs its bottom half 16 grid slots later, so the last
     * tile of the pool must leave room for slot +17 inside the 512 the sprite
     * layer addresses */
    CHECK_EQ(SPRITE_TILE(ART_TILE_COUNT - 1) + 17, 505);
    CHECK(505 < 512);
}

/* The deck has 44 cards and the sprite layer addresses 128 tiles of 16x16, so
 * the mapping from card to face must be checked against the pool, not just
 * against the four cards of one room: every card of a built deck has to land on
 * a face that exists, and the two shared faces have to be asked for in the
 * palette that makes them a different card. */
static void test_faces_cover_the_deck(void) {
    uint8_t deck[DECK_SIZE];
    uint8_t n = build_deck(deck);
    uint8_t i;
    int clubs = 0;
    int radiant = 0;

    CHECK_EQ((int)n, DECK_SIZE);

    for (i = 0; i < n; i++) {
        uint8_t card = deck[i];
        int base = want_face_tile(card);
        int pal = want_palette(card);

        /* the face is 4 tiles and all of them must be in the pool */
        CHECK(base >= 0);
        CHECK(base + ART_FACE_STRIDE - 1 < ART_TILE_COUNT);

        switch (card_suit(card)) {
        case SUIT_HEARTS:
            CHECK(base >= ART_TILE_POTION && base < ART_TILE_WEAPON);
            CHECK(pal == ART_PAL_MAIN || pal == ART_PAL_RADIANT);
            if (pal == ART_PAL_RADIANT) {
                radiant++;
                /* the radiant potion is the last bottle, not a face of its own */
                CHECK_EQ(base, ART_TILE_POTION + (ART_POTION_FACES - 1) * ART_FACE_STRIDE);
                CHECK_EQ(card_rank(card), 2 + ART_POTION_FACES);
            }
            break;
        case SUIT_DIAMONDS:
            CHECK(base >= ART_TILE_WEAPON && base < ART_TILE_MONSTER);
            CHECK_EQ(pal, ART_PAL_MAIN);
            break;
        default:
            CHECK(base >= ART_TILE_MONSTER);
            CHECK(base < ART_TILE_FRAME_CORNER);
            CHECK(pal == ART_PAL_MAIN || pal == ART_PAL_CLUB);
            if (pal == ART_PAL_CLUB) {
                clubs++;
            }
            break;
        }
    }

    /* both sharing tricks are load bearing: 26 monsters of two suits draw on
     * 13 faces, and 9 potions draw on 8 bottles */
    CHECK_EQ(clubs, 13);
    CHECK_EQ(radiant, 1);
}

/* Cards are 4x4 sprites: the 2x2 middle is the face, the border is the three
 * frame tiles with the hardware flips, and empty slots get the blank tile. */
/* Every sprite the room screen shows, asserted slot by slot. Pulled out of the
 * single-room test so the scripted playthroughs can run it on every room they
 * visit: the opening room of one seed is four cards, and the tricks that let 44
 * cards share 30 faces (clubs on the monster tiles, the rank 10 potion on the
 * rank 9 bottle) only show up when the whole deck gets played. */
static void check_room_sprites(void) {
    const game_state_t *g = ui_game();
    uint8_t i;

    for (i = 0; i < ROOM_SIZE; i++) {
        uint8_t card = (i < g->room_length) ? g->room[i] : CARD_NONE;
        int face = want_face_tile(card);
        uint8_t k;

        for (k = 0; k < CARD_TILES; k++) {
            int n = i * CARD_TILES + k;
            int frame = want_frame_tile(k);
            CHECK_EQ(mock_sprite_visible(n), 1);
            /* the 4x4 grid is where the screen is supposed to show it */
            CHECK_EQ(mock_sprite_x(n), CARD_X(i) + (k % 4) * 16);
            CHECK_EQ(mock_sprite_y(n), CARD_Y + (k / 4) * 16);
            CHECK_EQ(mock_sprite_palette(n), want_palette(card));
            if (frame >= 0) {
                CHECK_EQ(mock_sprite_tile(n), SPRITE_TILE(frame));
                CHECK_EQ(mock_sprite_hflip(n), want_frame_hflip(k));
                CHECK_EQ(mock_sprite_vflip(n), want_frame_vflip(k));
            }
            else {
                /* face tiles read in order: top-left, top-right, bottom-left,
                 * bottom-right, and no flips to smear the drawing */
                int sub = (k / 4 - 1) * 2 + (k % 4 - 1);
                CHECK_EQ(mock_sprite_hflip(n), 0);
                CHECK_EQ(mock_sprite_vflip(n), 0);
                CHECK_EQ(mock_sprite_tile(n),
                         SPRITE_TILE(card == CARD_NONE ? ART_TILE_BLANK : face + sub));
            }
        }
    }
}

static void test_card_sprites(void) {
    uint8_t i;

    ui_init();
    press(KEY_START);

    test_sprite_tile_numbers();

    /* OAM ids are byte offsets into 4-byte entries: every write must land on an
     * entry boundary. Passing plain sprite numbers writes into the neighbouring
     * sprite, which scatters the cards over the screen and is invisible on the
     * host unless the mock models the convention. */
    CHECK_EQ(mock_oam_id_misaligned(), 0);

    check_room_sprites();

    /* the cursor is a sprite, so moving it costs no VRAM transfer at all */
    CHECK(mock_sprite_visible(SPRITE_CURSOR));
    CHECK_EQ(mock_sprite_tile(SPRITE_CURSOR), SPRITE_TILE(ART_TILE_CURSOR));
    CHECK_EQ(mock_sprite_x(SPRITE_CURSOR), CARD_X(0) + 24);
    press(KEY_RIGHT);
    CHECK_EQ(mock_sprite_x(SPRITE_CURSOR), CARD_X(1) + 24);
    CHECK_EQ(mock_sprite_y(SPRITE_CURSOR), CARD_Y + 64);

    /* everything stays inside the 256x224 screen */
    for (i = 0; i < SPRITE_CURSOR; i++) {
        CHECK(mock_sprite_x(i) >= 0 && mock_sprite_x(i) <= 240);
        CHECK(mock_sprite_y(i) >= 0 && mock_sprite_y(i) <= 208);
    }

    /* the card band is sprite-only */
    check_band_is_blank();
}

/* The title and game-over screens decorate with the four scariest cards, and
 * hide the cursor because nothing is selectable there. */
static void test_screen_sprites(void) {
    int played;
    int status;
    uint8_t i;

    ui_init();
    CHECK_EQ(ui_screen(), SCREEN_TITLE);
    CHECK_EQ(mock_sprite_tile(0 * CARD_TILES + 5),
             SPRITE_TILE(want_face_tile(card_make(SUIT_HEARTS, 10))));
    CHECK_EQ(mock_sprite_tile(3 * CARD_TILES + 5),
             SPRITE_TILE(want_face_tile(card_make(SUIT_CLUBS, 14))));
    CHECK(!mock_sprite_visible(SPRITE_CURSOR));
    check_band_is_blank();

    playthrough_once(3, &played, &status);
    CHECK_EQ(ui_screen(), SCREEN_OVER);
    CHECK(!mock_sprite_visible(SPRITE_CURSOR));
    for (i = 0; i < ROOM_SIZE; i++) {
        CHECK(mock_sprite_visible(i * CARD_TILES + 5));
    }
    check_band_is_blank();

    press(KEY_START);
    CHECK_EQ(ui_screen(), SCREEN_TITLE);
    CHECK(!mock_sprite_visible(SPRITE_CURSOR));
    check_band_is_blank();
}

static void test_engage_message(void) {
    const game_state_t *g;
    uint8_t card;
    int health_before;
    char expected[48];

    ui_init();
    press(KEY_START);
    g = ui_game();
    card = g->room[0];
    health_before = g->player.health;

    press(KEY_A);

    if (is_monster(card)) {
        sprintf(expected, "THE %s HITS YOU FOR %d", card_text(card), health_before - g->player.health);
        EXPECT_ON_SCREEN(expected);
    }
    else if (is_potion(card)) {
        EXPECT_ON_SCREEN("YOU DRANK THE POTION");
    }
    else {
        EXPECT_ON_SCREEN("YOU EQUIPPED A NEW WEAPON");
    }
    CHECK_EQ(ui_screen(), SCREEN_ROOM);
}

static void test_avoid_rules(void) {
    ui_init();
    press(KEY_START);
    CHECK_EQ(ui_game()->must_complete_room, 0);

    press(KEY_B);
    CHECK_EQ(ui_screen(), SCREEN_ROOM);
    CHECK_EQ(ui_game()->must_complete_room, 1);
    EXPECT_ON_SCREEN("YOU SLIPPED PAST THE ROOM");
    EXPECT_ON_SCREEN("YOU MUST COMPLETE THIS ROOM");

    /* avoiding twice in a row is refused, with a message */
    press(KEY_B);
    CHECK_EQ(ui_screen(), SCREEN_ROOM);
    EXPECT_ON_SCREEN("YOU CANNOT AVOID TWICE IN A ROW");

    /* all or nothing: once a card of the room is engaged, B is refused, and the
     * refuse leaves the room exactly as the engine holds it */
    ui_init();
    press(KEY_START);
    press(KEY_A);
    CHECK_EQ(ui_game()->room_length, ROOM_SIZE - 1);
    press(KEY_B);
    CHECK_EQ(ui_screen(), SCREEN_ROOM);
    EXPECT_ON_SCREEN("TOO LATE TO AVOID NOW");
    CHECK_EQ(ui_game()->room_length, ROOM_SIZE - 1);
    CHECK_EQ(ui_game()->deck_length, DECK_SIZE - ROOM_SIZE);
    CHECK_EQ(ui_game()->must_complete_room, 0);
}

static void test_weapon_prompt(void) {
    ui_init();
    press(KEY_START);

    /* no weapon equipped: X is refused with a message */
    press(KEY_X);
    EXPECT_ON_SCREEN("THAT WEAPON IS TOO WORN OUT");
    CHECK_EQ(ui_screen(), SCREEN_ROOM);
    CHECK_EQ(ui_game()->player.health, MAX_HEALTH);
}

/* Plays a whole game through the UI: picks a card, walks the cursor to it,
 * engages it (with the weapon when that helps), and checks the screens along
 * the way. The UI must always reach the game over screen. */
static void playthrough_once(uint32_t warmup, int *out_frames, int *out_status) {
    int played = 0;
    int flushes0;
    int vram0;
    ui_init();
    vram0 = mock_vram_writes(); /* the two uploads the wall art costs, once */
    g_presses = 0;
    flushes0 = mock_flush_count();
    frames((int)warmup % 7);
    press(KEY_START);

    while (ui_screen() == SCREEN_ROOM && played < 600) {
        const game_state_t *g = ui_game();
        int best = -1;
        int best_value = -1000;
        uint8_t i;
        int steps;

        for (i = 0; i < g->room_length; i++) {
            uint8_t card = g->room[i];
            int value;
            if (is_potion(card)) {
                value = g->potion_used_this_room ? -50 : (int)card_rank(card) + 100;
            }
            else if (is_weapon(card)) {
                value = 60;
            }
            else {
                int mitigation = 0;
                if (is_weapon_usable(g, card)) {
                    mitigation = card_rank(g->player.weapon_card);
                }
                value = -(int)card_rank(card) + mitigation;
            }
            if (value > best_value) {
                best_value = value;
                best = i;
            }
        }

        /* walk the cursor to the chosen card, then engage it */
        steps = (best - ui_cursor() + g->room_length) % g->room_length;
        while (steps-- > 0) {
            press(KEY_RIGHT);
        }
        g = ui_game();
        {
            /* The UI must report the damage the engaged card dealt: the engine
             * floors it at 0 and the health bar already carries the damage of
             * earlier cards, so "damage taken since full health" is a different
             * number from the very first hit that hurts less than full health. */
            uint8_t engaged = g->room[ui_cursor()];
            int fought_with_weapon = is_monster(engaged) && is_weapon_usable(g, engaged);
            int health_before = g->player.health;
            if (fought_with_weapon) {
                EXPECT_ON_SCREEN("X FIGHT WITH WEAPON");
            }
            press(fought_with_weapon ? KEY_X : KEY_A);
            if (is_monster(engaged) && ui_screen() == SCREEN_ROOM) {
                EXPECT_ON_SCREEN(hit_text(engaged, health_before - ui_game()->player.health));
            }
        }
        /* the room that just changed is drawn with the right art: this is where
         * clubs, the rank 10 potion and every monster rank get their turn on
         * the sprite assertions. The game-over screen decorates with the
         * showcase cards instead, so only assert while the room is on screen. */
        if (ui_screen() == SCREEN_ROOM) {
            check_room_sprites();
            check_text_margin();
            check_torches_intact(); /* the wall outlives every screen change */
        }
        played++;
    }

    *out_frames = played;
    *out_status = ui_screen();
    CHECK(played < 600);
    CHECK_EQ(ui_screen(), SCREEN_OVER);
    EXPECT_ON_SCREEN("SCORE");
    check_text_margin();
    /* Every VRAM flush traces back to a state change: the UI never redraws a
       frame that looks the same as the one already on screen. */
    CHECK(mock_flush_count() - flushes0 <= g_presses);
    /* Card art is sprites: the VBlank ISR hands the OAM table to the PPU for
       free, so a whole game must never trigger a VRAM/DMA transfer beyond the
       two the wall's art cost at init. */
    CHECK_EQ(mock_vram_writes() - vram0, 0);
    /* ... and every sprite write must address a whole OAM entry. */
    CHECK_EQ(mock_oam_id_misaligned(), 0);
}

/* ---------------------------------------------------------------- fixtures */

/* The UI seeds a game from its frame counter, so the tests search the seeds
 * that counter produces until one deals the room a test needs. The search is
 * asserted, not skipped: a fixture no seed can reach is a bug in the fixture. */
static int start_game_with_room(int (*want)(const game_state_t *g)) {
    int k;
    for (k = 0; k < 300; k++) {
        ui_init();
        frames(k);
        press(KEY_START);
        if (want(ui_game())) {
            return k + 1;
        }
    }
    return 0;
}

static int index_of(const game_state_t *g, uint8_t card) {
    uint8_t i;
    for (i = 0; i < g->room_length; i++) {
        if (g->room[i] == card) {
            return (int)i;
        }
    }
    return -1;
}

/* The card of this suit at occurrence `skip` (0 is the first one). */
static uint8_t slot_of(const game_state_t *g, suit_t suit, int skip) {
    uint8_t i;
    int seen = 0;
    for (i = 0; i < g->room_length; i++) {
        uint8_t c = g->room[i];
        if (card_suit(c) == suit) {
            if (seen++ == skip) {
                return c;
            }
        }
    }
    return CARD_NONE;
}

static void cursor_to(int index) {
    unsigned guard = 0;
    while ((int)ui_cursor() != index && guard++ < 8) {
        press((int)ui_cursor() > index ? KEY_LEFT : KEY_RIGHT);
    }
    CHECK_EQ((int)ui_cursor(), index);
}

/* A room with a spare weapon and a monster: the spare must stay pickable when
 * the equipped weapon is worn out. */
static int room_has_spare_weapon(const game_state_t *g) {
    uint8_t i;
    int weapons = 0;
    int monsters = 0;
    for (i = 0; i < g->room_length; i++) {
        weapons += is_weapon(g->room[i]);
        monsters += is_monster(g->room[i]);
    }
    return weapons >= 2 && monsters >= 1;
}

static int room_has_potion_and_monster(const game_state_t *g) {
    uint8_t i;
    int weapons = 0;
    int monsters = 0;
    int potions = 0;
    for (i = 0; i < g->room_length; i++) {
        uint8_t c = g->room[i];
        weapons += is_weapon(c);
        monsters += is_monster(c);
        potions += is_potion(c);
    }
    return weapons >= 1 && monsters >= 1 && potions >= 1;
}

/* --------------------------------------- what the worn out weapon does not
 * forbid: the wear limit is about fighting monsters with the weapon. Picking
 * up another weapon, or drinking a potion, has nothing to do with it. */

static void test_worn_out_still_picks_up_weapons(void) {
    const game_state_t *g;
    uint8_t first;
    uint8_t spare;
    uint8_t monster;

    CHECK(start_game_with_room(room_has_spare_weapon));
    g = ui_game();
    first = slot_of(g, SUIT_DIAMONDS, 0);
    spare = slot_of(g, SUIT_DIAMONDS, 1);
    monster = slot_of(g, SUIT_SPADES, 0);
    if (monster == CARD_NONE) {
        monster = slot_of(g, SUIT_CLUBS, 0);
    }

    cursor_to(index_of(g, first));
    press(KEY_A); /* equip it */
    g = ui_game();
    CHECK_EQ(g->player.weapon_card, first);

    cursor_to(index_of(g, monster));
    press(KEY_X); /* fight with it: the monster becomes the weapon's limit */
    g = ui_game();
    CHECK_EQ((int)g->player.attached_count, 1);

    cursor_to(index_of(g, spare));
    press(KEY_X);
    g = ui_game();
    EXPECT_ON_SCREEN("YOU EQUIPPED A NEW WEAPON");
    CHECK_EQ(g->player.weapon_card, spare);
    /* the old weapon leaves, and its attached monsters go with it */
    CHECK_EQ((int)g->player.attached_count, 0);
}

static void test_worn_out_still_drinks_potions(void) {
    const game_state_t *g;
    uint8_t weapon;
    uint8_t monster;
    uint8_t potion;

    CHECK(start_game_with_room(room_has_potion_and_monster));
    g = ui_game();
    weapon = slot_of(g, SUIT_DIAMONDS, 0);
    monster = slot_of(g, SUIT_SPADES, 0);
    if (monster == CARD_NONE) {
        monster = slot_of(g, SUIT_CLUBS, 0);
    }
    potion = slot_of(g, SUIT_HEARTS, 0);

    cursor_to(index_of(g, weapon));
    press(KEY_A);
    cursor_to(index_of(ui_game(), monster));
    press(KEY_X);
    CHECK_EQ((int)ui_game()->player.attached_count, 1);

    cursor_to(index_of(ui_game(), potion));
    press(KEY_X);
    /* The message is the assertion: the third card of a room completes it, so
     * the engine's "potion used this room" flag is already reset by then. */
    EXPECT_ON_SCREEN("YOU DRANK THE POTION");
}

static void test_playthrough(void) {
    uint32_t seed;
    for (seed = 0; seed < 8; seed++) {
        int played;
        int status;
        playthrough_once(seed, &played, &status);
        CHECK_EQ(status, SCREEN_OVER);
    }
}

/* The VBlank handler flushes the whole 2 KB text map whenever it is marked
 * dirty, and a flush that lands mid-redraw is what makes the picture flicker.
 * So: idle frames must not redraw, and each visible change costs exactly one
 * flush. A draw made in frame N is flushed by frame N+1's VBlank. */
/* Burn-in mitigation: what ghosts into a CRT tube is a color that never changes,
 * so the parchment the cards are filled with breathes - out and back in, through
 * its own palette entry. Nothing else may move: the fade costs no VRAM transfer,
 * no sprite rewrite, no text flush, and the screen never scrolls. */
static void test_parchment_fade(void) {
    int writes0, flushes0, vram0, oam0, k, changes = 0;
    u8 pal;

    ui_init();
    press(KEY_START); /* the room screen, so the cursor sprite has been written */
    writes0 = mock_palette_calls();
    flushes0 = mock_flush_count();
    vram0 = mock_vram_writes();
    oam0 = mock_sprite_writes();

    /* every palette's parchment starts at full brightness: the palette's own color */
    for (pal = 0; pal < ART_PAL_COUNT; pal++) {
        CHECK_EQ(mock_cgram(parch_entry(pal)), parch_color(pal, PARCH_STEPS));
    }
    CHECK_EQ(mock_sprite_y(0), CARD_Y);
    CHECK_EQ(mock_sprite_y(SPRITE_CURSOR), CARD_Y + 64);

    /* the way down: one step every PARCH_PERIOD frames, and the frame counter
     * starts at zero, so step k lands on frame k * PARCH_PERIOD */
    for (k = 1; k <= PARCH_STEPS - PARCH_DIM; k++) {
        frames(PARCH_PERIOD);
        for (pal = 0; pal < ART_PAL_COUNT; pal++) {
            CHECK_EQ(mock_cgram(parch_entry(pal)), parch_color(pal, PARCH_STEPS - k));
        }
        changes++;
    }
    frames(PARCH_PERIOD); /* and it holds at its dim point for one more step */
    for (pal = 0; pal < ART_PAL_COUNT; pal++) {
        CHECK_EQ(mock_cgram(parch_entry(pal)), parch_color(pal, PARCH_DIM));
    }
    for (k = PARCH_DIM + 1; k <= PARCH_STEPS; k++) { /* the way back up */
        frames(PARCH_PERIOD);
        for (pal = 0; pal < ART_PAL_COUNT; pal++) {
            CHECK_EQ(mock_cgram(parch_entry(pal)), parch_color(pal, k));
        }
        changes++;
    }

    /* nothing else moved: the cards stay at CARD_Y and the screen never scrolls */
    CHECK_EQ(mock_sprite_y(0), CARD_Y);
    CHECK_EQ(mock_sprite_y(SPRITE_CURSOR), CARD_Y + 64);
    CHECK_EQ(mock_bg_scroll_calls(), 0);
    CHECK_EQ(mock_sprite_writes() - oam0, 0); /* the fade is no one's sprite work */
    CHECK_EQ(mock_vram_writes() - vram0, 0);  /* and the text map is never touched */
    CHECK_EQ(mock_flush_count() - flushes0, 1); /* only the flush the START drew */
    /* the color changed exactly on step boundaries: one step, three palettes */
    CHECK_EQ(mock_palette_calls() - writes0, changes * ART_PAL_COUNT);
}


/* The ROM links the wall's tiles from assets/dungeon.pic under the name ui.c
 * uploads from (snes/dungeon_data.asm). Loading that generated file into the
 * mock's stand-in (same size - mock.c asserts it at compile time) is what lets
 * a test read the wall's own bytes back out of the mock's VRAM: proof of the
 * .pic's layout (tile N at byte N*32) and the upload address together. */
static unsigned char wall_pic[ART_BG_TILE_BYTES];

static void load_wall_art(void) {
    FILE *f = fopen("../assets/dungeon.pic", "rb");
    CHECK(f != 0);
    if (f != 0) {
        CHECK_EQ(fread(wall_pic, 1, ART_BG_TILE_BYTES, f), ART_BG_TILE_BYTES);
        fclose(f);
        mock_load_wall_art(wall_pic, ART_BG_TILE_BYTES);
    }
}

/* The dungeon wall is the text layer: its tiles share the font's block, its map
 * IS the map the console flushes, and its palette is the one the text prints
 * in. ui.c uploads the art once at init, paints the wall into the map on every
 * screen redraw, and the screens print their lines over it. All asserted here,
 * because every failure mode is invisible on a real screen - a wall uploaded
 * one tile off, a glyph surviving a screen change, a torch pushed one row down
 * by a layout tweak. */
static void test_dungeon_wall(void) {
    uint16_t row, col, i;
    uint16_t color;
    int tiles0;
    int pals0;

    load_wall_art();
    tiles0 = mock_wall_tile_uploads(); /* the mock counts every ui_init() the */
    pals0 = mock_wall_pal_uploads();   /* other tests ran before this one */
    ui_init();

    /* The uploads: the tiles land behind the font in the block the background
     * addresses, the palette at CGRAM entry 0, and both at the size art.h
     * publishes. The mock tracks transfers by destination, so a UI that
     * uploaded the wall to the wrong address shows up as it never happening. */
    CHECK_EQ(mock_wall_tile_uploads() - tiles0, 1); /* once, not per frame */
    CHECK_EQ(mock_wall_tile_bytes(), ART_BG_TILE_BYTES);
    CHECK_EQ(mock_wall_pal_uploads() - pals0, 1);
    CHECK_EQ(mock_wall_pal_bytes(), ART_BG_PAL_BYTES);
    /* The wall is uploaded INSIDE the font blob: it overwrites the font's
       unprintable glyphs, and a pool that ran past the blob would start
       overwriting letters. VRAM addresses are word addresses; the chip lands
       them doubled. */
    CHECK_EQ(ART_BG_TILE_VRAM * 2, VRAM_FONT * 2 + ART_BG_TILE_BASE * 32);
    CHECK(ART_BG_TILE_VRAM * 2 + ART_BG_TILE_BYTES
          <= VRAM_FONT * 2 + FONT_GLYPHS * 32);
    CHECK(mock_wall_tile_source() == dungeon_til); /* the blob, not a copy of it */

    /* Every byte of the pool landed where art.h says it lands. VRAM addresses
     * are word addresses and the mock models the memory the DMA wrote, so
     * reading the wall back out byte for byte proves the upload's destination
     * against the generated .pic - whose own layout (tile N at byte N*32) the
     * generator asserts. A destination off by a tile, or a size that stopped
     * short, shows up here as the font's own glyphs sitting in the wall. */
    for (i = 0; i < ART_BG_TILE_BYTES; i++) {
        CHECK_EQ(mock_vram_byte((u32)ART_BG_TILE_VRAM * 2 + i), wall_pic[i]);
    }

    /* The palette the text prints in, after the upload: every one of the
     * wall's 16 colors is the art's, and the two the text depends on are the
     * ones the text needs - index 1 is the ink, which must have stayed the
     * white the text prints in (the wall shares this palette, so uploading it
     * must not have moved that entry), and index 0, what a text space is drawn
     * in, is dark enough to read as the mortar between the bricks. */
    CHECK_EQ(mock_cgram(ART_BG_PAL_INK), 0x7FFF);
    CHECK(mortar_dark(mock_cgram(ART_BG_PAL_MORTAR))); /* joints, not highlights */
    /* The flame and its core: red-heavy and blue-poor, the core the brightest of
     * the two, so a torch reads as fire and not as a hole in the wall. */
    CHECK((mock_cgram(ART_BG_PAL_FLAME) & 0x1F) >= 0x10);
    CHECK((mock_cgram(ART_BG_PAL_FLAME) >> 10) < 0x10);
    CHECK_EQ(mock_cgram(ART_BG_PAL_CORE) & 0x1F, 0x1F);
    CHECK(((mock_cgram(ART_BG_PAL_CORE) >> 5) & 0x1F) > ((mock_cgram(ART_BG_PAL_FLAME) >> 5) & 0x1F));
    for (color = 0; color < ART_PALETTE_COLORS; color++) {
        CHECK_EQ(mock_cgram(ART_BG_PAL_CGRAM + color), art_wall_palette[color]);
    }

    /* Every cell of the map is the wall the art says it is, or a glyph this
     * screen printed over it - and the wall cell carries the attribute the
     * wall cells carry, never the text one by accident. */
    for (row = 0; row < ART_MAP_ROWS; row++) {
        for (col = 0; col < ART_MAP_COLS; col++) {
            uint8_t tile = scr_txt_font_map[row * MAP_ROW + col * 2];
            uint8_t attr = scr_txt_font_map[row * MAP_ROW + col * 2 + 1];
            int want = art_wall_map[row * ART_MAP_COLS + col];
            if (attr == ART_WALL_ATTR) {
                CHECK_EQ(tile, want);
            }
            else {
                CHECK_EQ(attr, GLYPH_ATTR); /* a glyph cell: printed by this screen */
                CHECK(tile < ART_BG_TILE_BASE);
            }
        }
    }

    /* The torches name torch tiles, and torch tiles are their cells' only art:
     * a screen change that stopped repainting the wall shows stale torches, and
     * a layout that grew onto a torch shows the torch replaced by a glyph. */
    check_torches_intact();

    /* The card band is the one region that is not wall: the sprites draw over
     * it and the text layer shows through them, so every band cell must be a
     * blank glyph cell, not a wall cell. */
    check_band_is_blank();

    /* The torches name torch tiles, and torch tiles are their cells' only art:
     * every other cell is the brick-grid tile its position, chipping and
     * torchlight say. This is the test's copy of the generator's formulae,
     * which is the point: ui.c must paint what the art published, not a near
     * miss. */
    for (row = 0; row < ART_MAP_ROWS; row++) {
        for (col = 0; col < ART_MAP_COLS; col++) {
            int is_torch = 0;
            int i;
            for (i = 0; i < 4; i++) {
                if (art_wall_torches[i][0] == col && art_wall_torches[i][1] == row) {
                    is_torch = 1;
                    /* the four torches alternate the two heights, so no two of
                       them read as the same stamp on the wall */
                    CHECK_EQ(art_wall_map[row * ART_MAP_COLS + col],
                             i % 2 ? ART_BG_TILE_TORCH_LOW : ART_BG_TILE_TORCH_TALL);
                }
            }
            if (!is_torch) {
                CHECK_EQ(art_wall_map[row * ART_MAP_COLS + col], wall_tile_want(col, row));
            }
        }
    }
}
static void test_no_flicker_when_idle(void) {
    int base;
    int vram0;

    ui_init();
    vram0 = mock_vram_writes(); /* the two uploads the wall art costs, once */
    press(KEY_START);
    base = mock_flush_count();

    frames(20);
    CHECK_EQ(mock_flush_count(), base + 1); /* the Start draw flushes, then silence */
    frames(20);
    CHECK_EQ(mock_flush_count(), base + 1);

    press(KEY_RIGHT);
    CHECK_EQ(mock_flush_count(), base + 1); /* this VBlank flushed Start; cursor draw pending */
    frames(10);
    CHECK_EQ(mock_flush_count(), base + 2);
    frames(10);
    CHECK_EQ(mock_flush_count(), base + 2);

    /* the screen is still fully drawn after all those silent frames */
    EXPECT_ON_SCREEN("HEALTH");
    EXPECT_ON_SCREEN("A ENGAGE   B AVOID   START NEW");

    /* and none of it went through VRAM after the init uploads: the cursor is a
       sprite, so the only transfers are the two text flushes counted above */
    CHECK_EQ(mock_vram_writes() - vram0, 0);
}

static void test_game_over_returns_to_title(void) {
    int played;
    int status;
    playthrough_once(3, &played, &status);
    CHECK_EQ(ui_screen(), SCREEN_OVER);

    press(KEY_START);
    CHECK_EQ(ui_screen(), SCREEN_TITLE);
    EXPECT_ON_SCREEN("PRESS START TO PLAY");
}


/* ------------------------------------------------------------------- main */

int main(void) {
    check_line_widths();
    test_title_screen();
    test_start_game();
    test_cursor_movement();
    test_faces_cover_the_deck();
    test_card_sprites();
    test_screen_sprites();
    test_engage_message();
    test_avoid_rules();
    test_weapon_prompt();
    test_no_flicker_when_idle();
    test_parchment_fade();
    test_dungeon_wall();
    test_worn_out_still_picks_up_weapons();
    test_worn_out_still_drinks_potions();
    test_playthrough();
    test_game_over_returns_to_title();

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
