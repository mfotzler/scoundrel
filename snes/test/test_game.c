/* Host-side unit tests for the pure C rules engine.
 * Mirrors the Vitest suite in ../../src/game (same cases, same expectations).
 * Build/run: `make test` (compiles natively, no SNES hardware involved).
 */
#include "../src/game/cards.h"
#include "../src/game/deck.h"
#include "../src/game/game.h"
#include "../src/game/rng.h"

#include <stdio.h>
#include <string.h>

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

/* Card shorthands. */
static uint8_t H(uint8_t rank) { return card_make(SUIT_HEARTS, rank); }
static uint8_t D(uint8_t rank) { return card_make(SUIT_DIAMONDS, rank); }
static uint8_t S(uint8_t rank) { return card_make(SUIT_SPADES, rank); }
static uint8_t C(uint8_t rank) { return card_make(SUIT_CLUBS, rank); }

/* Game with an exact deck order: the first 4 cards form the starting room. */
static game_state_t game_from(const uint8_t *cards, uint8_t count) {
    game_state_t g;
    create_game_with_deck(&g, cards, count);
    return g;
}
#define ARR(a) (a), (uint8_t)(sizeof(a) / sizeof((a)[0]))

/* ------------------------------------------------------------------ cards */

static void test_card_packing(void) {
    uint8_t card = card_make(SUIT_CLUBS, 14);
    CHECK_EQ(card_suit(card), SUIT_CLUBS);
    CHECK_EQ(card_rank(card), 14);
    CHECK(is_potion(H(2)));
    CHECK(!is_potion(D(2)));
    CHECK(is_weapon(D(9)));
    CHECK(!is_weapon(H(9)));
    CHECK(is_monster(S(2)));
    CHECK(is_monster(C(13)));
    CHECK(!is_monster(H(13)));
    CHECK(!is_monster(D(13)));
}

/* ------------------------------------------------------------------ deck */

static void test_build_deck(void) {
    uint8_t deck[DECK_SIZE];
    uint8_t n = build_deck(deck);
    CHECK_EQ(n, DECK_SIZE);

    int red_high = 0;
    int monsters = 0;
    uint8_t i;
    for (i = 0; i < n; i++) {
        uint8_t suit = card_suit(deck[i]);
        uint8_t rank = card_rank(deck[i]);
        if ((suit == SUIT_HEARTS || suit == SUIT_DIAMONDS) && rank >= 11) {
            red_high++;
        }
        if (is_monster(deck[i])) {
            monsters++;
        }
    }
    CHECK_EQ(red_high, 0);
    CHECK_EQ(monsters, 26); /* 13 spades + 13 clubs */

    /* keeps all black cards including aces and faces */
    for (suit_t suit = SUIT_SPADES; suit <= SUIT_CLUBS; suit++) {
        static const uint8_t ranks[] = {2, 9, 10, 11, 12, 13, 14};
        for (unsigned r = 0; r < sizeof(ranks) / sizeof(ranks[0]); r++) {
            int found = 0;
            for (i = 0; i < n; i++) {
                if (card_suit(deck[i]) == suit && card_rank(deck[i]) == ranks[r]) {
                    found = 1;
                }
            }
            CHECK(found);
        }
    }
    /* keeps hearts and diamonds 2-10 */
    for (suit_t suit = SUIT_HEARTS; suit <= SUIT_DIAMONDS; suit++) {
        static const uint8_t ranks[] = {2, 5, 10};
        for (unsigned r = 0; r < sizeof(ranks) / sizeof(ranks[0]); r++) {
            int found = 0;
            for (i = 0; i < n; i++) {
                if (card_suit(deck[i]) == suit && card_rank(deck[i]) == ranks[r]) {
                    found = 1;
                }
            }
            CHECK(found);
        }
    }
}

static void test_shuffle(void) {
    uint8_t deck[DECK_SIZE];
    uint8_t n = build_deck(deck);
    uint32_t rng = 1;
    shuffle_deck(deck, n, &rng);

    /* every card exactly once */
    uint8_t fresh[DECK_SIZE];
    build_deck(fresh);
    uint8_t i, j;
    for (i = 0; i < n; i++) {
        int count = 0;
        for (j = 0; j < n; j++) {
            if (deck[j] == fresh[i]) {
                count++;
            }
        }
        CHECK_EQ(count, 1);
    }

    /* deterministic for a fixed seed */
    uint8_t a[DECK_SIZE];
    uint8_t b[DECK_SIZE];
    build_deck(a);
    build_deck(b);
    uint32_t ra = 42;
    uint32_t rb = 42;
    shuffle_deck(a, DECK_SIZE, &ra);
    shuffle_deck(b, DECK_SIZE, &rb);
    CHECK(memcmp(a, b, DECK_SIZE) == 0);
    uint32_t rc = 43;
    shuffle_deck(b, DECK_SIZE, &rc);
    CHECK(memcmp(a, b, DECK_SIZE) != 0);
}

static void test_draw_and_bottom(void) {
    uint8_t cards[] = {S(2), H(3), C(4)};
    uint8_t drawn[2];
    draw_cards(cards, 2, drawn);
    CHECK_EQ(drawn[0], S(2));
    CHECK_EQ(drawn[1], H(3));

    uint8_t deck[DECK_SIZE] = {S(2)};
    uint8_t length = 1;
    uint8_t extra[] = {C(9)};
    to_bottom(deck, &length, extra, 1);
    CHECK_EQ(length, 2);
    CHECK_EQ(deck[0], S(2));
    CHECK_EQ(deck[1], C(9));
}

static void test_monster_sum(void) {
    uint8_t deck[] = {S(4), H(7), C(14), D(5)};
    int16_t sum = monster_sum(ARR(deck));
    CHECK_EQ(sum, 18);
}

/* ------------------------------------------------------------- createGame */

static void test_create_game(void) {
    game_state_t g;
    create_game(&g, 1234);
    CHECK_EQ(g.player.health, MAX_HEALTH);
    CHECK_EQ(g.player.weapon_card, CARD_NONE);
    CHECK_EQ(g.room_length, ROOM_SIZE);
    CHECK_EQ(g.deck_length, 40);
    CHECK_EQ(g.status, GAME_IN_PROGRESS);
    CHECK_EQ(g.score, 0);

    /* 44 unique cards across room + deck */
    uint8_t seen[DECK_SIZE];
    uint8_t total = 0;
    uint8_t i, j;
    for (i = 0; i < g.room_length; i++) {
        seen[total++] = g.room[i];
    }
    for (i = 0; i < g.deck_length; i++) {
        seen[total++] = g.deck[i];
    }
    CHECK_EQ(total, DECK_SIZE);
    for (i = 0; i < total; i++) {
        int count = 0;
        for (j = 0; j < total; j++) {
            if (seen[j] == seen[i]) {
                count++;
            }
        }
        CHECK_EQ(count, 1);
    }

    /* injected deck order */
    uint8_t deck[] = {H(2), S(3), C(4), D(5)};
    game_state_t g2 = game_from(ARR(deck));
    CHECK_EQ(g2.room[0], H(2));
    CHECK_EQ(g2.room[1], S(3));
    CHECK_EQ(g2.room[2], C(4));
    CHECK_EQ(g2.room[3], D(5));
    CHECK_EQ(g2.deck_length, 0);
}

/* ------------------------------------------------------------- avoiding */

static void test_avoid(void) {
    uint8_t deck[] = {S(2), S(3), S(4), S(5), C(6), C(7), C(8), C(9), H(10), H(9)};
    game_state_t g = game_from(ARR(deck));
    CHECK(can_avoid(&g));
    CHECK_EQ(avoid_room(&g), 0);
    CHECK_EQ(g.room[0], C(6));
    CHECK_EQ(g.room[3], C(9));
    /* deck is now [H10, H9, S2, S3, S4, S5] */
    CHECK_EQ(g.deck_length, 6);
    CHECK_EQ(g.deck[0], H(10));
    CHECK_EQ(g.deck[5], S(5));
    CHECK_EQ(g.must_complete_room, 1);

    /* no two avoids in a row */
    CHECK(!can_avoid(&g));
    CHECK_EQ(avoid_room(&g), -1);
}

/* Avoiding is all or nothing: it is on the table only while the room is
 * untouched. Once one of its cards is engaged the room must be completed, and
 * the refuse must not move anything - the room keeps its cards, its owner is
 * still committed, and the deck never has a short room to deal as a result (an
 * avoided room is always full, so the cards it moves to the bottom already
 * fill a room on their own). */
static void test_avoid_after_engaging(void) {
    uint8_t deck[] = {S(2), S(3), S(4), C(9), H(5)};
    game_state_t g = game_from(ARR(deck));
    CHECK(can_avoid(&g)); /* untouched: avoiding is an option */

    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.room_length, 3);
    CHECK(!can_avoid(&g));
    CHECK_EQ(avoid_room(&g), -1);
    CHECK_EQ(g.room_length, 3);   /* nothing moved by the refusal */
    CHECK_EQ(g.deck_length, 1);
    CHECK_EQ(g.must_complete_room, 0);
    CHECK_EQ(g.player.health, 18);

    /* and the refusal stands for the rest of the room, not just its first card */
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.room_length, 2);
    CHECK(!can_avoid(&g));
    CHECK_EQ(avoid_room(&g), -1);

    /* the third card engaged completes the room, and a deck that cannot refill
       it wins the game - the window never reopens mid-room */
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.room_length, 1);
    CHECK_EQ(g.status, GAME_WON);
    CHECK(!can_avoid(&g));
    CHECK_EQ(avoid_room(&g), -1);
}

static void test_avoid_then_complete(void) {
    uint8_t deck[] = {S(2), S(3), S(4), S(5), C(2), C(3), C(4), C(5), H(10), H(9)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(avoid_room(&g), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.status, GAME_IN_PROGRESS);
    CHECK_EQ(g.must_complete_room, 0);
    CHECK(can_avoid(&g));
}

/* -------------------------------------------------------------- potions */

static void test_potions(void) {
    uint8_t deck[] = {S(5), H(3), C(2), C(3)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.player.health, 15);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.player.health, 18);

    /* cap at 20 */
    uint8_t capped[] = {H(10), C(2), C(3), C(4)};
    game_state_t g2 = game_from(ARR(capped));
    CHECK_EQ(engage_card(&g2, 0, 0), 0);
    CHECK_EQ(g2.player.health, 20);

    /* only the first potion per room heals */
    uint8_t two[] = {S(5), H(3), H(4), C(2)};
    game_state_t g3 = game_from(ARR(two));
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(g3.player.health, 18);
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(g3.player.health, 18);

    /* allowance resets in a new room */
    uint8_t reset[] = {S(5), H(3), H(4), C(2), H(6), C(2), C(3), C(4)};
    game_state_t g4 = game_from(ARR(reset));
    CHECK_EQ(engage_card(&g4, 0, 0), 0);
    CHECK_EQ(engage_card(&g4, 0, 0), 0);
    CHECK_EQ(engage_card(&g4, 0, 0), 0);
    CHECK_EQ(g4.player.health, 18);
    CHECK_EQ(g4.room_length, ROOM_SIZE);
    CHECK_EQ(g4.room[0], C(2)); /* the kept card stays at index 0 */
    CHECK_EQ(engage_card(&g4, 1, 0), 0); /* H6 is the new room's first card */
    CHECK_EQ(g4.player.health, 20);
}

/* -------------------------------------------------------------- weapons */

static void test_weapons(void) {
    uint8_t deck[] = {D(7), C(2), C(3), C(4)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.player.weapon_card, D(7));
    CHECK_EQ(g.player.attached_count, 0);

    /* a new weapon replaces the old one and wipes attached monsters */
    uint8_t deck2[] = {D(7), C(5), D(9), C(2), C(3)};
    game_state_t g2 = game_from(ARR(deck2));
    CHECK_EQ(engage_card(&g2, 0, 0), 0);
    CHECK_EQ(engage_card(&g2, 0, 1), 0);
    CHECK_EQ(g2.player.attached_count, 1);
    CHECK_EQ(g2.player.attached[0], C(5));
    CHECK_EQ(engage_card(&g2, 0, 0), 0);
    CHECK_EQ(g2.player.weapon_card, D(9));
    CHECK_EQ(g2.player.attached_count, 0);
}

/* ------------------------------------------------------ fighting monsters */

static void test_fighting(void) {
    /* full damage without a weapon */
    uint8_t deck[] = {S(6), C(2), C(3), C(4)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.player.health, 14);

    /* damage reduced by the weapon rank */
    uint8_t deck2[] = {D(2), C(4), S(6), C(3), C(5)};
    game_state_t a = game_from(ARR(deck2));
    CHECK_EQ(engage_card(&a, 0, 0), 0);
    CHECK_EQ(engage_card(&a, 0, 1), 0);
    CHECK_EQ(a.player.health, 18); /* 4 - 2 */

    game_state_t b = game_from(ARR(deck2));
    CHECK_EQ(engage_card(&b, 0, 0), 0);
    CHECK_EQ(engage_card(&b, 0, 0), 0);
    CHECK_EQ(b.player.health, 16); /* no weapon used */

    /* damage never goes below zero */
    uint8_t deck3[] = {D(10), S(2), C(3), C(4), C(5)};
    game_state_t c = game_from(ARR(deck3));
    CHECK_EQ(engage_card(&c, 0, 0), 0);
    CHECK_EQ(engage_card(&c, 0, 1), 0);
    CHECK_EQ(c.player.health, 20);

    /* attaches fought monsters and deteriorates the weapon */
    uint8_t deck4[] = {D(4), C(6), S(5), S(7), C(2), C(3)};
    game_state_t d = game_from(ARR(deck4));
    CHECK_EQ(engage_card(&d, 0, 0), 0);
    CHECK_EQ(engage_card(&d, 0, 1), 0); /* 6C on 4D */
    CHECK_EQ(d.player.attached_count, 1);
    CHECK_EQ(d.player.attached[0], C(6));
    CHECK_EQ(d.player.health, 18); /* 6 - 4 */
    CHECK_EQ(is_weapon_usable(&d, S(7)), 0);
    CHECK_EQ(is_weapon_usable(&d, S(5)), 1);
    CHECK_EQ(is_weapon_usable(&d, S(6)), 0);

    /* refuses a deteriorated weapon on an ineligible monster */
    uint8_t deck5[] = {D(4), C(6), S(7), C(2), C(3)};
    game_state_t e = game_from(ARR(deck5));
    CHECK_EQ(engage_card(&e, 0, 0), 0);
    CHECK_EQ(engage_card(&e, 0, 1), 0);
    CHECK_EQ(engage_card(&e, 0, 1), -1);
    CHECK_EQ(engage_card(&e, 0, 0), 0);
    CHECK_EQ(e.player.health, 11); /* full 7 damage */

    /* a fresh weapon works on any monster */
    uint8_t deck6[] = {D(4), S(14), C(2), C(3), C(5)};
    game_state_t f = game_from(ARR(deck6));
    CHECK_EQ(engage_card(&f, 0, 0), 0);
    CHECK_EQ(is_weapon_usable(&f, S(14)), 1);
    CHECK_EQ(engage_card(&f, 0, 1), 0);
    CHECK_EQ(f.player.health, 10); /* 14 - 4 */
}

/* ------------------------------------------------------- the fine print */

/* One weapon and the 13 monsters it can collect: 14,13,...,2, each weaker than
 * the monster attached before it. The cap must not drop the 13th, because an
 * attach it drops is silent - the monster is discarded and never becomes the
 * weapon's limit, so the weapon keeps being usable on monsters the rules would
 * refuse. */
static void test_attachment_chain(void) {
    uint8_t deck[] = {D(14), S(14), S(13), S(12), S(11), S(10), S(9), S(8),
                      S(7),  S(6),  S(5),  S(4),  S(3),  S(2), S(2),
                      H(2),  H(2)};
    game_state_t g = game_from(ARR(deck));
    uint8_t i;

    CHECK_EQ(engage_card(&g, 0, 0), 0); /* the 14 is the weapon */
    /* Fight the room's first card until the chain is done. The room keeps its
     * last card and refills, so the biggest monster is always at index 0. */
    for (i = 0; i < ROOM_SIZE * 4 && g.status == GAME_IN_PROGRESS; i++) {
        if (engage_card(&g, 0, 1) != 0) {
            break;
        }
    }
    CHECK_EQ((int)g.player.attached_count, MAX_ATTACHED);
    CHECK_EQ(g.player.health, MAX_HEALTH); /* the 14 absorbs every monster */
    CHECK_EQ(g.player.attached[0], S(14));
    CHECK_EQ(g.player.attached[MAX_ATTACHED - 1], S(2));
    /* After the 2, nothing is weaker than the weapon's limit. */
    CHECK_EQ(engage_card(&g, 0, 1), -1);
    CHECK(!is_weapon_usable(&g, S(2)));
}

/* A deck shorter than a room is not a legal deck, and the engine must say so
 * without inventing cards: the room is dealt short, the slots nobody dealt are
 * card 0 (the 2 of hearts) rather than whatever the deck array holds past the
 * deck, and the remaining-deck length does not wrap a uint8_t. */
static void test_deck_shorter_than_a_room(void) {
    uint8_t deck[] = {H(10), S(14)};
    game_state_t g = game_from(ARR(deck));

    CHECK_EQ(g.room_length, 2);
    CHECK_EQ(g.deck_length, 0);
    CHECK_EQ(g.room[0], H(10));
    CHECK_EQ(g.room[1], S(14));
    CHECK_EQ(g.room[2], 0);
    CHECK_EQ(g.room[3], 0);
    CHECK_EQ(g.status, GAME_IN_PROGRESS);
    /* nothing outside the deck gets scored */
    CHECK_EQ(monster_sum(g.deck, g.deck_length), 0);
}

/* xorshift32 holds 0 as an absorbing state: rng_next(0) is 0 forever, so a
 * seed of 0 must be taken as 1 (which is what create_game promises). Left
 * alone, seed 0 is not a no-op shuffle - it is one fixed, repeatable
 * permutation, so the deal never changes with the seed. */
static void test_seed_zero_shuffles(void) {
    game_state_t a;
    game_state_t b;
    uint8_t built[DECK_SIZE];
    uint8_t n = build_deck(built);
    uint8_t i;
    int same = 1;
    int shuffled = 0;

    CHECK_EQ(n, DECK_SIZE);
    create_game(&a, 0);
    create_game(&b, 1);
    CHECK_EQ(a.deck_length, DECK_SIZE - ROOM_SIZE);
    for (i = 0; i < a.deck_length; i++) {
        if (a.deck[i] != b.deck[i]) {
            same = 0;
        }
        if (a.deck[i] != built[ROOM_SIZE + i]) {
            shuffled = 1;
        }
    }
    CHECK(same);
    CHECK(shuffled);
}

/* ------------------------------------------------------ completing rooms */

static void test_room_completion(void) {
    uint8_t deck[] = {S(2), S(3), S(4), C(9), H(5), H(6), H(7)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    /* keeps the last card (9C) and deals 3 new cards on top of it */
    CHECK_EQ(g.room_length, ROOM_SIZE);
    CHECK_EQ(g.room[0], C(9));
    CHECK_EQ(g.room[1], H(5));
    CHECK_EQ(g.room[2], H(6));
    CHECK_EQ(g.room[3], H(7));
    CHECK_EQ(g.deck_length, 0);

    /* out-of-range index */
    uint8_t deck2[] = {S(2), S(3), S(4), S(5)};
    game_state_t g2 = game_from(ARR(deck2));
    CHECK_EQ(engage_card(&g2, 4, 0), -1);
}

/* --------------------------------------------------- winning and losing */

static void test_win_loss(void) {
    /* wins when the deck cannot deal a new room */
    uint8_t deck[] = {H(10), S(2), S(3), S(4), S(6), S(7)};
    game_state_t g = game_from(ARR(deck));
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(engage_card(&g, 0, 0), 0);
    CHECK_EQ(g.status, GAME_WON);
    CHECK_EQ(g.player.health, 15); /* 20 - 2 - 3, potion capped */
    CHECK_EQ(g.score, 15 - 13);    /* health minus 6 + 7 */

    /* loses at 0 health, capped at 0 */
    uint8_t deck2[] = {S(13), C(13), H(2), H(3), S(3), S(4)};
    game_state_t g2 = game_from(ARR(deck2));
    CHECK_EQ(engage_card(&g2, 0, 0), 0);
    CHECK_EQ(g2.player.health, 7);
    CHECK_EQ(engage_card(&g2, 0, 0), 0);
    CHECK_EQ(g2.player.health, 0);
    CHECK_EQ(g2.status, GAME_LOST);
    CHECK_EQ(g2.score, -7); /* no health bonus, 3 + 4 monsters left */

    /* rejects actions after the game is over */
    CHECK_EQ(engage_card(&g2, 0, 0), -1);
    CHECK(!can_avoid(&g2));

    /* win score counts only monsters left in the deck */
    uint8_t deck3[] = {H(10), S(2), S(3), S(4), S(6), H(9)};
    game_state_t g3 = game_from(ARR(deck3));
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(engage_card(&g3, 0, 0), 0);
    CHECK_EQ(g3.status, GAME_WON);
    CHECK_EQ(g3.score, 15 - 6);
}

/* ------------------------------------------------------- full playthrough */

/* Greedy player: heal when possible, take weapons, fight the weakest monster.
 * Mirrors the scripted CLI playthrough test: the game must always terminate. */
/* Cards still in play: room + deck + equipped weapon + its attached monsters.
 * Engaged cards are discarded from the game, so this set only shrinks. */
static uint8_t collect_in_play(const game_state_t *g, uint8_t *out) {
    uint8_t n = 0;
    uint8_t i;
    for (i = 0; i < g->room_length; i++) {
        out[n++] = g->room[i];
    }
    for (i = 0; i < g->deck_length; i++) {
        out[n++] = g->deck[i];
    }
    if (g->player.weapon_card != CARD_NONE) {
        out[n++] = g->player.weapon_card;
        for (i = 0; i < g->player.attached_count; i++) {
            out[n++] = g->player.attached[i];
        }
    }
    return n;
}

static void playthrough_once(uint32_t seed, int *out_moves, game_status_t *out_status) {
    game_state_t g;
    create_game(&g, seed);
    int moves = 0;
    while (g.status == GAME_IN_PROGRESS && moves < 1000) {
        /* pick the best card in the room */
        int best = -1;
        int best_score = -1000;
        uint8_t i;
        for (i = 0; i < g.room_length; i++) {
            uint8_t card = g.room[i];
            int value;
            if (is_potion(card)) {
                value = g.potion_used_this_room ? -50 : (int)card_rank(card) + 100;
            } else if (is_weapon(card)) {
                value = 60;
            } else {
                int mitigation = 0;
                if (is_weapon_usable(&g, card)) {
                    mitigation = card_rank(g.player.weapon_card);
                }
                value = -(int)card_rank(card) + mitigation;
            }
            if (value > best_score) {
                best_score = value;
                best = i;
            }
        }
        if (best < 0) {
            break;
        }
        int use_weapon = is_monster(g.room[best]) && is_weapon_usable(&g, g.room[best]);

        /* Card conservation. The engaged card leaves play, except:
         *  - a weapon stays in play as the equipped weapon (and the weapon it
         *    replaces, plus that weapon's attached monsters, are discarded)
         *  - a monster fought with a weapon stays in play, attached to it */
        uint8_t before[DECK_SIZE];
        uint8_t before_n = collect_in_play(&g, before);
        uint8_t engaged = g.room[best];
        int delta = -1;
        if (is_weapon(engaged)) {
            delta = 0;
            if (g.player.weapon_card != CARD_NONE) {
                delta -= 1 + g.player.attached_count;
            }
        } else if (use_weapon && g.player.attached_count < MAX_ATTACHED) {
            delta = 0;
        }

        if (engage_card(&g, (uint8_t)best, use_weapon) != 0) {
            break;
        }

        uint8_t after[DECK_SIZE];
        uint8_t after_n = collect_in_play(&g, after);
        CHECK_EQ(after_n, (int)before_n + delta);

        moves++;
    }
    *out_moves = moves;
    *out_status = g.status;

    /* invariants */
    CHECK(g.player.health <= MAX_HEALTH);
    CHECK(moves < 1000);
    CHECK(g.status != GAME_IN_PROGRESS);

    uint8_t in_play[DECK_SIZE];
    uint8_t n = collect_in_play(&g, in_play);
    CHECK(n <= DECK_SIZE);
    int unique = 1;
    uint8_t i, j;
    for (i = 0; i < n; i++) {
        for (j = (uint8_t)(i + 1); j < n; j++) {
            if (in_play[i] == in_play[j]) {
                unique = 0;
            }
        }
    }
    CHECK(unique);
}

static void test_playthrough(void) {
    uint32_t seed;
    for (seed = 1; seed <= 25; seed++) {
        int moves;
        game_status_t status;
        playthrough_once(seed, &moves, &status);
        CHECK(status == GAME_WON || status == GAME_LOST);
    }
}

/* ------------------------------------------------------------------ main */

int main(void) {
    test_card_packing();
    test_build_deck();
    test_shuffle();
    test_draw_and_bottom();
    test_monster_sum();
    test_create_game();
    test_avoid();
    test_avoid_after_engaging();
    test_avoid_then_complete();
    test_potions();
    test_weapons();
    test_fighting();
    test_attachment_chain();
    test_deck_shorter_than_a_room();
    test_seed_zero_shuffles();
    test_room_completion();
    test_win_loss();
    test_playthrough();

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
