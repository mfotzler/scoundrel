/* The rules, unit tested.
 *
 * These are the cases the first port's suite proved, ported to this engine: the deck and its order,
 * the register and the shuffle it drives, the room and its three actions, what engaging each kind of
 * card does to the player, and when the game is over and worth what.
 *
 * Two structural differences shaped the port, and both come from this engine's own design:
 *
 *   - This engine is one module. The donor had `dungeon` and `player` beside `game`, so it tested a
 *     weapon's usability and a monster's damage at player level; here those effects live inside
 *     `engage_card`, so the cases arrive at room level. Nothing is lost: every rule the donor's
 *     player section pinned is pinned here, one level up.
 *   - The state is only ever built from a deck. The donor hand-built states - a room of one card,
 *     two cards engaged, the room already avoided. Here a state has to be dealt into, by naming a
 *     deck and taking actions. That makes these cases longer and stronger: every state they assert
 *     about is a state a player can actually be in.
 *
 * Where a bound is statistical it is marked with what this register measures. The donor's generator
 * is a 16-bit LFSR and this one is xorshift32, so the bounds were re-measured here, not copied.
 */
#include <string.h>

#include "../src/game/cards.h"
#include "../src/game/deck.h"
#include "../src/game/game.h"
#include "../src/game/rng.h"
#include "test.h"

/* Cards are spelled the way the engine keeps them: the suit in two bits at the top of the byte, the
 * rank biased by 2 in its low nibble. The shared scenarios spell them differently and fixtures.c
 * translates; here there is nothing to translate. */
#define CARD(suit, rank) card_make(SUIT_##suit, (uint8_t)(rank))

static int contains_card(const uint8_t *cards, uint8_t length, uint8_t wanted) {
    uint8_t index;
    for (index = 0; index < length; index++) {
        if (is_same_card(cards[index], wanted)) {
            return 1;
        }
    }
    return 0;
}

/** A game dealt from an exact deck: its first ROOM_SIZE cards are the first room, top first. */
static game_state_t game_from(const uint8_t *cards, uint8_t length) {
    game_state_t game;
    create_game_with_deck(&game, cards, length);
    return game;
}

/** Ranks 2 and up of spades, given out in order. There are 13 of them, so `count` stops at 13. */
static void spades_run(uint8_t *out, uint8_t count) {
    uint8_t index;
    for (index = 0; index < count; index++) {
        out[index] = CARD(SPADES, index + MIN_RANK);
    }
}

/** The index of a card in the room, or the room's length when it is not one of its cards - an index
 * the rules refuse, and the only way a test can name a card outside the room. */
static uint8_t at(const game_state_t *game, uint8_t card) {
    uint8_t index;
    for (index = 0; index < game->room_length; index++) {
        if (is_same_card(game->room[index], card)) {
            return index;
        }
    }
    return game->room_length;
}

/** Every card of a dealt game is in exactly one of its three places. */
static uint8_t cards_in_play(const game_state_t *game) {
    return (uint8_t)(game->deck_length + game->room_length + game->engaged_count);
}

/** The engagement list is the whole record of what a room has engaged, so the slots past its length
 *  are cleared: the screens draw the list and the luna manifests read it by offset, and a slot that
 *  is neither counted nor cleared is a third answer. */
static int list_is_canonical(const game_state_t *game) {
    uint8_t index;
    for (index = game->engaged_count; index < CARDS_TO_COMPLETE_ROOM; index++) {
        if (game->engaged[index] != CARD_NONE) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ cards and the deck */

static void test_the_deck_is_the_reduced_deck_in_build_order(void) {
    uint8_t deck[DECK_SIZE];
    CHECK_EQ(build_deck(deck), DECK_SIZE);

    /* Suit by suit, rank by rank, skipping the cards the deck removes: that is the order the shared
       scenarios and the UI's tile numbers rely on. */
    uint8_t index = 0;
    int suit;
    int rank;
    for (suit = SUIT_HEARTS; suit <= SUIT_CLUBS; suit++) {
        for (rank = MIN_RANK; rank <= MAX_RANK; rank++) {
            uint8_t card = card_make((suit_t)suit, (uint8_t)rank);
            if (is_removed(card)) {
                continue;
            }
            CHECK_CARD(deck[index], card);
            index++;
        }
    }
    CHECK_EQ(index, DECK_SIZE);
}

static void test_removed_cards_are_the_red_face_cards(void) {
    uint8_t removed[16];
    uint8_t removed_count = 0;
    int suit;
    int rank;
    for (suit = SUIT_HEARTS; suit <= SUIT_CLUBS; suit++) {
        for (rank = MIN_RANK; rank <= MAX_RANK; rank++) {
            uint8_t card = card_make((suit_t)suit, (uint8_t)rank);
            int red = (suit == SUIT_HEARTS || suit == SUIT_DIAMONDS);
            CHECK_EQ(is_removed(card), red && rank >= FACE_RANK);
            if (is_removed(card)) {
                removed[removed_count++] = card;
            }
        }
    }
    /* Jack, queen, king and ace of the two red suits, and nothing else. */
    CHECK_EQ(removed_count, 8u);
    CHECK(contains_card(removed, removed_count, CARD(HEARTS, FACE_RANK)));
    CHECK(contains_card(removed, removed_count, CARD(HEARTS, MAX_RANK)));
    CHECK(contains_card(removed, removed_count, CARD(DIAMONDS, FACE_RANK)));
    CHECK(contains_card(removed, removed_count, CARD(DIAMONDS, MAX_RANK)));

    /* The deck deals no removed card, and keeps every card the removal does not touch: the black
       face cards, the black aces, and every red card ranked 2 through 10. */
    uint8_t deck[DECK_SIZE];
    build_deck(deck);
    for (suit = SUIT_HEARTS; suit <= SUIT_CLUBS; suit++) {
        for (rank = MIN_RANK; rank <= MAX_RANK; rank++) {
            uint8_t card = card_make((suit_t)suit, (uint8_t)rank);
            CHECK_EQ(contains_card(deck, DECK_SIZE, card), !is_removed(card));
        }
    }
}

static void test_the_deck_holds_every_card_once(void) {
    uint8_t deck[DECK_SIZE];
    build_deck(deck);

    int seen[256];
    memset(seen, 0, sizeof(seen));
    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK(!seen[deck[index]]);
        seen[deck[index]] = 1;
        /* The two fields of the byte come back out again. */
        CHECK_CARD(card_make(card_suit(deck[index]), card_rank(deck[index])), deck[index]);
    }
    CHECK_EQ(deck[0], CARD(HEARTS, MIN_RANK));
    CHECK_EQ(deck[DECK_SIZE - 1], CARD(CLUBS, MAX_RANK));
}

static void test_card_kinds_are_the_suits(void) {
    CHECK(is_potion(CARD(HEARTS, 7)));
    CHECK(is_weapon(CARD(DIAMONDS, 10)));
    CHECK(is_monster(CARD(SPADES, 2)));
    CHECK(is_monster(CARD(CLUBS, MAX_RANK)));

    /* Every card is exactly one kind. */
    int suit;
    int rank;
    for (suit = SUIT_HEARTS; suit <= SUIT_CLUBS; suit++) {
        for (rank = MIN_RANK; rank <= MAX_RANK; rank++) {
            uint8_t card = card_make((suit_t)suit, (uint8_t)rank);
            CHECK_EQ(is_potion(card) + is_weapon(card) + is_monster(card), 1);
        }
    }
}

static void test_card_values_are_their_rank(void) {
    uint8_t deck[DECK_SIZE];
    build_deck(deck);
    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK_EQ(card_value(deck[index]), card_rank(deck[index]));
    }
    CHECK_EQ(card_value(CARD(SPADES, 11)), 11u);
    CHECK_EQ(card_value(CARD(CLUBS, MAX_RANK)), MAX_RANK);
}

static void test_card_identity(void) {
    CHECK(is_same_card(CARD(HEARTS, 3), CARD(HEARTS, 3)));
    CHECK(!is_same_card(CARD(HEARTS, 3), CARD(DIAMONDS, 3)));
    CHECK(!is_same_card(CARD(HEARTS, 3), CARD(HEARTS, 4)));
}

static void test_the_empty_card_is_no_card_of_the_deck(void) {
    /* CARD_NONE is what a slot that cannot be absent spells "nothing here". It is deliberately
       outside the deck, and the hazard the header names is pinned here: it decodes as a club, so a
       predicate asked about it cannot be trusted and every holder tests for it first. */
    uint8_t deck[DECK_SIZE];
    build_deck(deck);
    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK_NE(deck[index], CARD_NONE);
    }
    CHECK_EQ(card_suit(CARD_NONE), SUIT_CLUBS);
    CHECK(card_rank(CARD_NONE) > MAX_RANK);
    CHECK(is_monster(CARD_NONE));

    game_state_t game = game_from(deck, DECK_SIZE);
    CHECK_EQ(game.player.weapon_card, CARD_NONE);
    CHECK_EQ(game.player.attached_count, 0u);
    CHECK_EQ(game.engaged_count, 0u);
}

/* ------------------------------------------------------------------ the register and the shuffle */

/* A 2^17-slot open-addressed set: room for a 65535-draw run of a 32-bit register. */
#define SEEN_SLOTS (1u << 17)
static uint32_t seen_states[SEEN_SLOTS];
static uint8_t seen_used[SEEN_SLOTS];

static int see_state(uint32_t state) {
    uint32_t slot = (state * 2654435761u) & (SEEN_SLOTS - 1u);
    while (seen_used[slot]) {
        if (seen_states[slot] == state) {
            return 0;
        }
        slot = (slot + 1u) & (SEEN_SLOTS - 1u);
    }
    seen_used[slot] = 1;
    seen_states[slot] = state;
    return 1;
}

static void test_the_register_never_stops_and_never_repeats(void) {
    /* xorshift32 holds 0 as an absorbing state and is a bijection everywhere else, so a non-zero
       state answers 65535 draws with no zero and no repeated value. */
    memset(seen_used, 0, sizeof(seen_used));
    uint32_t rng = 1;
    size_t draw;
    for (draw = 0; draw < 65535; draw++) {
        uint32_t value = rng_next(&rng);
        CHECK_NE(value, 0u);
        CHECK(see_state(value));
    }
}

static void test_a_zero_seed_still_shuffles(void) {
    /* Zero has no way out of the register, so the game treats it as 1. */
    game_state_t zero;
    game_state_t one;
    create_game(&zero, 0);
    create_game(&one, 1);

    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK_EQ(zero.deck[index], one.deck[index]);
    }
    uint8_t built[DECK_SIZE];
    build_deck(built);
    int at_home = 0;
    for (index = 0; index < DECK_SIZE; index++) {
        if (is_same_card(zero.deck[index], built[index])) {
            at_home++;
        }
    }
    /* A shuffle that leaves every card at home is a shuffle that never ran. */
    CHECK(at_home < DECK_SIZE);
}

static void test_the_index_stays_below_the_bound(void) {
    /* The engine's own expression: one draw, reduced modulo the places left to fill. */
    uint8_t bound;
    for (bound = 1; bound <= DECK_SIZE; bound++) {
        uint32_t rng = (uint32_t)(bound * 37u + 1u);
        size_t draw;
        for (draw = 0; draw < 300; draw++) {
            CHECK(rng_next(&rng) % bound < bound);
        }
    }
}

static void test_the_index_is_uniform(void) {
    static size_t counts[DECK_SIZE];
    memset(counts, 0, sizeof(counts));

    uint32_t rng = 1;
    size_t draw;
    for (draw = 0; draw < 65535; draw++) {
        counts[rng_next(&rng) % DECK_SIZE]++;
    }

    size_t low = 65535;
    size_t high = 0;
    size_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK(counts[index] > 0u);
        if (counts[index] < low) {
            low = counts[index];
        }
        if (counts[index] > high) {
            high = counts[index];
        }
    }
    /* Measured on this register: 10.7% of the mean, watched by a 15% band. The donor's 16-bit LFSR
       measured under 10% and used that. A 32-bit draw reduced mod 44 favours the low residues,
       because 44 does not divide 2^32, and this band is what watches that spread: a shuffle that
       only moves the bottom of the deck is far outside it. */
    double mean = 65535.0 / DECK_SIZE;
    CHECK((double)(high - low) < 0.15 * mean);
}

/* The register's taps (13, 17, 5) are the algorithm's identity, and the deck a seed deals is what a
   seed means. Both are pinned by value here, not by a band, because this engine is two cartridges:
   the same seed has to deal the same deck on the SNES and on the Game Boy, and every fixture, suite
   and ROM manifest on both ports is written against that deck. A tap moved by one bit leaves a
   register that passes every statistical test in this file - it is still a fine PRNG - and deals a
   different game. That is the hole these numbers close. */
static void test_the_register_is_the_one_both_ports_share(void) {
    static const uint32_t FROM_ONE[] = { 0x00042021u, 0x04080601u, 0x9dcca8c5u, 0x1255994fu };
    static const uint32_t FROM_12345[] = { 0xc6e5747au, 0x652a09afu, 0xa7e08fa0u, 0x748e41eau };
    size_t draw;
    uint32_t rng = 1u;
    for (draw = 0; draw < sizeof(FROM_ONE) / sizeof(FROM_ONE[0]); draw++) {
        CHECK_EQ(rng_next(&rng), FROM_ONE[draw]);
    }
    rng = 12345u;
    for (draw = 0; draw < sizeof(FROM_12345) / sizeof(FROM_12345[0]); draw++) {
        CHECK_EQ(rng_next(&rng), FROM_12345[draw]);
    }
}

static void test_a_seed_deals_the_deck_both_ports_deal(void) {
    /* seed 12345, in the rules' own byte for a card: the room it opens, and the deck behind it. */
    static const uint8_t ROOM[] = { 0x81u, 0x43u, 0x04u, 0x83u };
    static const uint8_t DECK[] = { 0x44u, 0xc8u, 0x84u, 0x82u, 0xc9u, 0x80u, 0x86u, 0xcbu };
    game_state_t game;
    size_t index;
    create_game(&game, 12345u);
    for (index = 0; index < ROOM_SIZE; index++) {
        CHECK_EQ(game.room[index], ROOM[index]);
    }
    for (index = 0; index < sizeof(DECK) / sizeof(DECK[0]); index++) {
        CHECK_EQ(game.deck[index], DECK[index]);
    }
    CHECK_EQ(game.deck_length, DECK_SIZE - ROOM_SIZE);
}

static void shuffle_with_seed(uint8_t *cards, uint32_t seed) {
    build_deck(cards);
    shuffle_deck(cards, DECK_SIZE, &seed);
}

static void test_the_shuffle_is_a_permutation(void) {
    uint8_t built[DECK_SIZE];
    build_deck(built);

    uint16_t seed;
    for (seed = 1; seed < 32; seed++) {
        uint8_t cards[DECK_SIZE];
        shuffle_with_seed(cards, seed);

        /* The shuffled deck is the Scoundrel deck: every card once, and no card invented. */
        int seen[256];
        memset(seen, 0, sizeof(seen));
        uint8_t index;
        for (index = 0; index < DECK_SIZE; index++) {
            CHECK(!seen[cards[index]]);
            seen[cards[index]] = 1;
            CHECK(contains_card(built, DECK_SIZE, cards[index]));
        }
        for (index = 0; index < DECK_SIZE; index++) {
            CHECK(contains_card(cards, DECK_SIZE, built[index]));
        }
    }
}

static void test_the_shuffle_is_deterministic(void) {
    uint8_t left[DECK_SIZE];
    uint8_t right[DECK_SIZE];
    shuffle_with_seed(left, 0x0BEEu);
    shuffle_with_seed(right, 0x0BEEu);

    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        CHECK_CARD(left[index], right[index]);
    }
}

static void test_the_shuffle_can_leave_a_card_where_it_started(void) {
    /* Fisher-Yates lets a card stay where it is, and a shuffle that never does is Sattolo's
       algorithm: a cycle, not a shuffle. Measured on this register: 1290 of 2000 deals leave a card
       at home, which is the band the donor's LFSR measured as well. */
    uint8_t sorted[DECK_SIZE];
    build_deck(sorted);
    size_t deals_with_a_card_at_home = 0;
    size_t deal;
    for (deal = 0; deal < 2000; deal++) {
        uint8_t cards[DECK_SIZE];
        shuffle_with_seed(cards, (uint32_t)(deal * 2653u % 65535u + 1u));
        int at_home = 0;
        uint8_t position;
        for (position = 0; position < DECK_SIZE; position++) {
            if (is_same_card(cards[position], sorted[position])) {
                at_home++;
            }
        }
        if (at_home > 0) {
            deals_with_a_card_at_home++;
        }
    }
    CHECK(deals_with_a_card_at_home > 1000u);
    CHECK(deals_with_a_card_at_home < 1600u);
}

static void test_the_shuffle_leaves_no_favourite_seat(void) {
    /* Indexed by the card's own byte, which spans the whole range in this packing. */
    static uint16_t seats[256][DECK_SIZE];
    static int moved[DECK_SIZE];
    memset(seats, 0, sizeof(seats));
    memset(moved, 0, sizeof(moved));

    uint8_t sorted[DECK_SIZE];
    build_deck(sorted);
    size_t deals = 8000;
    size_t deal;
    for (deal = 0; deal < deals; deal++) {
        uint8_t cards[DECK_SIZE];
        shuffle_with_seed(cards, (uint32_t)(deal * 2653u % 65535u + 1u));
        uint8_t position;
        for (position = 0; position < DECK_SIZE; position++) {
            seats[cards[position]][position]++;
            if (!is_same_card(cards[position], sorted[position])) {
                moved[position] = 1;
            }
        }
    }

    /* Every seat, for every card, sits within a third of its own average. Measured on this
       register: 141..233 against the band 127..236. A shuffle that swaps with the wrong end of the
       deck, or one that only touches the bottom, is far outside it. */
    double mean = (double)deals / DECK_SIZE;
    uint8_t index;
    uint8_t position;
    for (index = 0; index < DECK_SIZE; index++) {
        for (position = 0; position < DECK_SIZE; position++) {
            CHECK((double)seats[sorted[index]][position] > 0.7 * mean);
            CHECK((double)seats[sorted[index]][position] < 1.3 * mean);
        }
    }
    for (position = 0; position < DECK_SIZE; position++) {
        CHECK(moved[position]);
    }
}

static void test_the_deck_draws_from_the_top(void) {
    uint8_t deck[DECK_SIZE];
    build_deck(deck);

    uint8_t drawn[3];
    draw_cards(deck, 3, drawn);
    uint8_t index;
    for (index = 0; index < 3; index++) {
        CHECK_CARD(drawn[index], deck[index]);
    }
    /* Drawing is a copy: the deck keeps what it had, and the caller shrinks it. */
    CHECK_CARD(deck[0], drawn[0]);
}

static void test_the_deck_refills_at_the_bottom(void) {
    uint8_t built[DECK_SIZE];
    build_deck(built);
    uint8_t deck[DECK_SIZE];
    memcpy(deck, built, DECK_SIZE);

    /* A room is dealt off the top and the rest of the deck moves up, which is what the game does. */
    uint8_t room[ROOM_SIZE];
    draw_cards(deck, ROOM_SIZE, room);
    memmove(deck, deck + ROOM_SIZE, DECK_SIZE - ROOM_SIZE);
    uint8_t length = DECK_SIZE - ROOM_SIZE;

    to_bottom(deck, &length, room, ROOM_SIZE);
    CHECK_EQ(length, DECK_SIZE);
    uint8_t index;
    for (index = 0; index < DECK_SIZE - ROOM_SIZE; index++) {
        CHECK_CARD(deck[index], built[ROOM_SIZE + index]);
    }
    for (index = 0; index < ROOM_SIZE; index++) {
        CHECK_CARD(deck[DECK_SIZE - ROOM_SIZE + index], room[index]);
    }
}

static void test_monster_sum_counts_only_monsters(void) {
    uint8_t deck[DECK_SIZE];
    build_deck(deck);

    /* The whole deck: spades 2..14 and clubs 2..14, each counted at its own rank. */
    CHECK_EQ(monster_sum(deck, DECK_SIZE), (2 + MAX_RANK) * 13);
    /* The first 18 cards are the two red suits - potions and weapons - and they are worth nothing
       against the player. */
    CHECK_EQ(monster_sum(deck, 18), 0);
    CHECK_EQ(monster_sum(deck, 0), 0);
    uint8_t pair[2];
    spades_run(pair, 2);
    CHECK_EQ(monster_sum(pair, 2), 5u);
}

/* ------------------------------------------------------------------ the room */

static void test_the_first_room_is_dealt_from_the_top(void) {
    uint8_t cards[DECK_SIZE];
    uint8_t length = build_deck(cards);
    game_state_t game = game_from(cards, length);

    CHECK_EQ(game.room_length, ROOM_SIZE);
    uint8_t index;
    for (index = 0; index < ROOM_SIZE; index++) {
        CHECK_CARD(game.room[index], cards[index]);
    }
    CHECK_EQ(game.deck_length, DECK_SIZE - ROOM_SIZE);
    CHECK_EQ(game.engaged_count, 0u);
    CHECK_EQ(game.must_complete_room, 0u);
    CHECK_EQ(game.potion_used_this_room, 0u);
    CHECK_EQ(game.player.health, MAX_HEALTH);
    CHECK_EQ(game.player.weapon_card, CARD_NONE);
    CHECK_EQ((long)game_status(&game), (long)GAME_IN_PROGRESS);
    CHECK_EQ(cards_in_play(&game), DECK_SIZE);
}

static void test_a_deck_shorter_than_a_room_is_dealt_short(void) {
    /* A room is dealt out of the deck, so a deck shorter than a room is not a legal deck. The engine
       deals what it can and clears the slots nobody dealt, rather than naming cards past the end -
       which is what keeps a short deck from putting one card in two places at once. */
    uint8_t cards[2];
    spades_run(cards, 2);
    game_state_t game = game_from(cards, 2);

    CHECK_EQ(game.room_length, 2u);
    CHECK_EQ(game.deck_length, 0u);
    CHECK_CARD(game.room[0], CARD(SPADES, 2));
    CHECK_CARD(game.room[1], CARD(SPADES, 3));
    CHECK_EQ(game.room[2], 0u);
    CHECK_EQ(game.room[3], 0u);
    CHECK_EQ(cards_in_play(&game), 2u);
}

static void test_avoiding_sends_the_room_to_the_bottom(void) {
    uint8_t cards[14];
    spades_run(cards, 10);
    cards[10] = CARD(HEARTS, 2);
    cards[11] = CARD(DIAMONDS, 4);
    cards[12] = CARD(CLUBS, 5);
    cards[13] = CARD(SPADES, 11);
    game_state_t game = game_from(cards, 14);

    uint8_t room[ROOM_SIZE];
    memcpy(room, game.room, ROOM_SIZE);
    CHECK_CAN(can_avoid(&game));

    CHECK_ACCEPTED(avoid_room(&game));

    /* The room's cards are at the bottom of the deck, and the new room came off its top: avoiding
       costs no cards, it only reorders what is left. */
    CHECK_EQ(game.deck_length, 10u);
    uint8_t index;
    for (index = 0; index < ROOM_SIZE; index++) {
        CHECK_CARD(game.deck[game.deck_length - ROOM_SIZE + index], room[index]);
        CHECK_CARD(game.room[index], cards[ROOM_SIZE + index]);
    }
    CHECK_EQ(game.must_complete_room, 1u);
    CHECK_EQ(game.engaged_count, 0u);
    CHECK_EQ(game.potion_used_this_room, 0u);
    CHECK_EQ(cards_in_play(&game), 14u);

    /* Not twice in a row. */
    CHECK_CANNOT(can_avoid(&game));
    CHECK_REFUSED(avoid_room(&game));
}

static void test_a_room_with_a_card_engaged_cannot_be_avoided(void) {
    /* Engaging a card commits the player to the room: all or nothing. */
    uint8_t cards[14];
    spades_run(cards, 13);
    cards[13] = CARD(CLUBS, 2);
    game_state_t game = game_from(cards, 14);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.engaged_count, 1u);
    CHECK_EQ(game.room_length, ROOM_SIZE - 1u);
    CHECK_EQ(game.must_complete_room, 0u);
    CHECK_CANNOT(can_avoid(&game));
    CHECK_REFUSED(avoid_room(&game));
}

static void test_engaging_a_card_moves_it_into_the_engagement_list(void) {
    uint8_t cards[14];
    cards[0] = CARD(HEARTS, 2);
    cards[1] = CARD(DIAMONDS, 4);
    cards[2] = CARD(CLUBS, 5);
    cards[3] = CARD(SPADES, 9);
    spades_run(cards + 4, 10);
    game_state_t game = game_from(cards, 14);

    uint8_t index;
    for (index = 0; index < ROOM_SIZE; index++) {
        CHECK_CAN(can_engage_card(&game, index));
    }
    CHECK_CANNOT(can_engage_card(&game, ROOM_SIZE));
    CHECK_REFUSED(engage_card(&game, ROOM_SIZE, 0));

    /* The engaged card leaves the room, the rest keep their order, and the engagement is recorded. */
    CHECK_ACCEPTED(engage_card(&game, 1, 0));
    CHECK_EQ(game.room_length, ROOM_SIZE - 1u);
    CHECK_CARD(game.room[0], CARD(HEARTS, 2));
    CHECK_CARD(game.room[1], CARD(CLUBS, 5));
    CHECK_CARD(game.room[2], CARD(SPADES, 9));
    CHECK_EQ(game.engaged_count, 1u);
    CHECK_CARD(game.engaged[0], CARD(DIAMONDS, 4));

    /* Engagements are recorded in the order they happened, and a card that is gone cannot be
       engaged again. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CARD(game.engaged[0], CARD(DIAMONDS, 4));
    CHECK_CARD(game.engaged[1], CARD(HEARTS, 2));
    CHECK_EQ(game.room_length, ROOM_SIZE - 2u);
    CHECK_CARD(game.room[0], CARD(CLUBS, 5));
    CHECK_CARD(game.room[1], CARD(SPADES, 9));
    CHECK_EQ(at(&game, CARD(DIAMONDS, 4)), game.room_length);
    CHECK_REFUSED(engage_card(&game, at(&game, CARD(DIAMONDS, 4)), 0));
    CHECK_EQ(cards_in_play(&game), 14u);
}

static void test_a_room_only_has_three_cards_to_engage(void) {
    uint8_t cards[14];
    spades_run(cards, 13);
    cards[13] = CARD(CLUBS, 2);
    game_state_t game = game_from(cards, 14);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.engaged_count, CARDS_TO_COMPLETE_ROOM);
    CHECK_EQ(game.room_length, 1u);
    CHECK_EQ(game.player.health, (uint8_t)(MAX_HEALTH - (2 + 3 + 4)));

    CHECK_CANNOT(can_engage_card(&game, 0));
    CHECK_REFUSED(engage_card(&game, 0, 0));
}

static void test_completing_a_room_keeps_its_last_card_last(void) {
    uint8_t cards[14];
    spades_run(cards, 13);
    cards[13] = CARD(CLUBS, 2);
    game_state_t game = game_from(cards, 14);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    uint8_t kept = game.room[0];
    CHECK_EQ(game.room_length, 1u);
    CHECK_CAN(can_complete_room(&game));

    CHECK_ACCEPTED(complete_room(&game));

    /* Three cards are dealt from the deck and the room's last card is kept - and dealt last, which
       is the order the rules and the shared scenarios spell it in. */
    CHECK_EQ(game.room_length, ROOM_SIZE);
    uint8_t index;
    for (index = 0; index < CARDS_TO_COMPLETE_ROOM; index++) {
        CHECK_CARD(game.room[index], cards[ROOM_SIZE + index]);
    }
    CHECK_CARD(game.room[CARDS_TO_COMPLETE_ROOM], kept);
    CHECK_EQ(game.deck_length, 14u - ROOM_SIZE - CARDS_TO_COMPLETE_ROOM);
    for (index = 0; index < game.deck_length; index++) {
        CHECK_CARD(game.deck[index], cards[ROOM_SIZE + CARDS_TO_COMPLETE_ROOM + index]);
    }

    /* The engaged cards left the game, and completing a room lifts the "avoided" restriction. */
    CHECK_EQ(game.engaged_count, 0u);
    CHECK_EQ(game.must_complete_room, 0u);
    CHECK_CAN(can_avoid(&game));
    CHECK_EQ(cards_in_play(&game), 11u);
}

static void test_the_room_after_a_completed_room_starts_clean(void) {
    /* The flag that lends a room one potion is set by drinking it, and completing the room is the
       only way it ever clears: engaging a card is what sets it, and a room with a card engaged
       cannot be avoided. The engine leans on that invariant - avoid_room does not clear the flag,
       because a room it lets the player avoid never has it set - so it is pinned here. The way to
       prove a room has its potion back is to drink it: the room's kept card is a potion, and the
       room after a completion has to heal the player with it. */
    uint8_t cards[17];
    cards[0] = CARD(SPADES, 2);
    cards[1] = CARD(SPADES, 3);
    cards[2] = CARD(HEARTS, 2);
    cards[3] = CARD(HEARTS, 3); /* the room's kept card, and a potion */
    spades_run(cards + 4, 11);
    cards[15] = CARD(CLUBS, 2);
    cards[16] = CARD(CLUBS, 3);
    game_state_t game = game_from(cards, 17);

    /* Take the room's damage first, so the potions have somewhere to heal to. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, MAX_HEALTH - (2 + 3));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.potion_used_this_room, 1u);
    CHECK_EQ(game.player.health, MAX_HEALTH - (2 + 3) + 2u);

    CHECK_CAN(can_complete_room(&game));
    CHECK_ACCEPTED(complete_room(&game));

    CHECK_EQ(game.must_complete_room, 0u);
    CHECK_EQ(game.potion_used_this_room, 0u);
    CHECK_EQ(game.engaged_count, 0u);
    CHECK_EQ(game.room_length, ROOM_SIZE);
    CHECK_CAN(can_avoid(&game));

    /* The room's kept card, last in the new room, is that potion, and this room drinks it free. */
    CHECK_CARD(game.room[CARDS_TO_COMPLETE_ROOM], CARD(HEARTS, 3));
    CHECK_ACCEPTED(engage_card(&game, at(&game, CARD(HEARTS, 3)), 0));
    CHECK_EQ(game.potion_used_this_room, 1u);
    CHECK_EQ(game.player.health, MAX_HEALTH);
}

/* ------------------------------------------------------------------ the player, through the room */

static void test_a_monster_costs_its_rank(void) {
    uint8_t cards[8];
    cards[0] = CARD(SPADES, 6);
    cards[1] = CARD(HEARTS, 2);
    cards[2] = CARD(HEARTS, 3);
    cards[3] = CARD(HEARTS, 4);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, MAX_HEALTH - 6u);
}

static void test_a_weapon_asked_for_and_not_equipped_is_no_weapon(void) {
    /* Being asked to use a weapon that is not equipped does not conjure one. */
    uint8_t cards[8];
    cards[0] = CARD(SPADES, 6);
    cards[1] = CARD(HEARTS, 2);
    cards[2] = CARD(HEARTS, 3);
    cards[3] = CARD(HEARTS, 4);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.health, MAX_HEALTH - 6u);
    CHECK_EQ(game.player.weapon_card, CARD_NONE);
    CHECK_EQ(game.player.attached_count, 0u);
}

static void test_a_weapon_pays_its_rank_and_the_monster_is_attached(void) {
    uint8_t cards[8];
    cards[0] = CARD(DIAMONDS, 2);
    cards[1] = CARD(SPADES, 4);
    cards[2] = CARD(HEARTS, 2);
    cards[3] = CARD(HEARTS, 3);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CARD(game.player.weapon_card, CARD(DIAMONDS, 2));

    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.health, MAX_HEALTH - 2u);
    CHECK_EQ(game.player.attached_count, 1u);
    CHECK_CARD(game.player.attached[0], CARD(SPADES, 4));
}

static void test_declining_the_weapon_costs_the_full_rank_and_fights_nothing(void) {
    /* A usable weapon is only used when the player asks for it. Declining it is a real choice: the
       monster takes its full rank, the weapon keeps its rank for later, and the monster is not
       attached to it - a weapon is only narrowed by the monsters it actually fought. */
    uint8_t cards[8];
    cards[0] = CARD(DIAMONDS, 2);
    cards[1] = CARD(SPADES, 4);
    cards[2] = CARD(HEARTS, 2);
    cards[3] = CARD(HEARTS, 3);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CAN(is_weapon_usable(&game, CARD(SPADES, 4)));

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, MAX_HEALTH - 4u);
    CHECK_EQ(game.player.attached_count, 0u);
    CHECK_CARD(game.player.weapon_card, CARD(DIAMONDS, 2));
}

static void test_a_weapon_stronger_than_the_monster_deals_nothing(void) {
    /* The damage cannot go below zero: a rank-10 weapon against a rank-4 monster is a free fight. */
    uint8_t cards[8];
    cards[0] = CARD(DIAMONDS, 10);
    cards[1] = CARD(SPADES, 4);
    cards[2] = CARD(HEARTS, 2);
    cards[3] = CARD(HEARTS, 3);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.health, MAX_HEALTH);
    CHECK_CARD(game.player.attached[0], CARD(SPADES, 4));
}

static void test_the_monsters_attached_to_a_weapon_keep_the_order_they_were_fought_in(void) {
    uint8_t cards[8];
    cards[0] = CARD(DIAMONDS, 10);
    cards[1] = CARD(SPADES, 6);
    cards[2] = CARD(SPADES, 5);
    cards[3] = CARD(HEARTS, 2);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.attached_count, 2u);
    CHECK_CARD(game.player.attached[0], CARD(SPADES, 6));
    CHECK_CARD(game.player.attached[1], CARD(SPADES, 5));
    CHECK_EQ(game.player.health, MAX_HEALTH);
}

static void test_a_weapon_is_used_against_what_it_can_still_be_used_against(void) {
    uint8_t cards[16];
    cards[0] = CARD(DIAMONDS, 4);
    cards[1] = CARD(CLUBS, 6);
    cards[2] = CARD(SPADES, 3);
    cards[3] = CARD(SPADES, 4);
    spades_run(cards + 4, 12);
    game_state_t game = game_from(cards, 16);

    CHECK_EQ(is_weapon_usable(&game, CARD(SPADES, MAX_RANK)), 0); /* unarmed */

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CAN(is_weapon_usable(&game, CARD(SPADES, MAX_RANK))); /* a fresh weapon takes anything */

    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_CARD(game.player.attached[0], CARD(CLUBS, 6));
    /* Every monster the weapon has fought narrows it: the limit is the lowest rank it has fought. */
    CHECK_CAN(is_weapon_usable(&game, CARD(SPADES, 3)));
    CHECK_CANNOT(is_weapon_usable(&game, CARD(SPADES, 6)));
    CHECK_CANNOT(is_weapon_usable(&game, CARD(SPADES, 7)));

    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.attached_count, 2u);
    CHECK_CAN(is_weapon_usable(&game, CARD(SPADES, 2)));
    CHECK_CANNOT(is_weapon_usable(&game, CARD(SPADES, 3)));
}

static void test_a_worn_out_weapon_takes_the_full_damage(void) {
    /* The rule the shared scenarios pinned, and the one this engine had wrong first: a monster
       fought with a weapon that cannot be used against it is not refused - the player takes its full
       rank - and the weapon keeps whatever it had already attached. */
    uint8_t cards[8];
    cards[0] = CARD(DIAMONDS, 4);
    cards[1] = CARD(CLUBS, 6);
    cards[2] = CARD(SPADES, 7);
    cards[3] = CARD(HEARTS, 2);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.health, MAX_HEALTH - 2u);
    CHECK_CARD(game.player.attached[0], CARD(CLUBS, 6));

    CHECK_EQ(is_weapon_usable(&game, CARD(SPADES, 7)), 0);
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_EQ(game.player.health, MAX_HEALTH - 2u - 7u);
    CHECK_EQ(game.player.attached_count, 1u);
    CHECK_CARD(game.player.attached[0], CARD(CLUBS, 6));
}

static void test_a_potion_heals_up_to_the_cap_and_only_once_per_room(void) {
    uint8_t cards[16];
    cards[0] = CARD(SPADES, 12);
    cards[1] = CARD(HEARTS, 7);
    cards[2] = CARD(HEARTS, 10);
    cards[3] = CARD(HEARTS, 2);
    spades_run(cards + 4, 12);
    game_state_t game = game_from(cards, 16);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 8u);

    /* The first potion of a room heals. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 15u);
    CHECK_EQ(game.potion_used_this_room, 1u);

    /* The second potion of the same room is engaged and discarded. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 15u);
    CHECK_EQ(game.engaged_count, 3u);

    /* A potion is not a weapon, and drinking one does not put the player in one. */
    CHECK_EQ(game.player.weapon_card, CARD_NONE);
    CHECK_EQ(game.player.attached_count, 0u);
}

static void test_a_potion_heals_to_the_cap_and_no_further(void) {
    uint8_t cards[8];
    cards[0] = CARD(HEARTS, MAX_RANK);
    cards[1] = CARD(HEARTS, MIN_RANK);
    spades_run(cards + 2, 6);
    game_state_t game = game_from(cards, 8);

    CHECK_EQ(game.player.health, MAX_HEALTH);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, MAX_HEALTH);
}

static void test_equipping_a_weapon_discards_the_old_one(void) {
    uint8_t cards[16];
    cards[0] = CARD(DIAMONDS, 4);
    cards[1] = CARD(CLUBS, 6);
    cards[2] = CARD(DIAMONDS, 7);
    cards[3] = CARD(SPADES, 9);
    spades_run(cards + 4, 12);
    game_state_t game = game_from(cards, 16);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CARD(game.player.weapon_card, CARD(DIAMONDS, 4));
    CHECK_ACCEPTED(engage_card(&game, 0, 1));
    CHECK_CARD(game.player.attached[0], CARD(CLUBS, 6));
    CHECK_EQ(game.player.attached_count, 1u);

    /* The weapon this card replaces goes, and the monsters attached to it go with it. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_CARD(game.player.weapon_card, CARD(DIAMONDS, 7));
    CHECK_EQ(game.player.attached_count, 0u);
}

static void test_hit_points_are_floored_at_zero_and_that_ends_the_game(void) {
    uint8_t cards[8];
    cards[0] = CARD(SPADES, 12);
    cards[1] = CARD(SPADES, MAX_RANK);
    spades_run(cards + 2, 6);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 8u);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 0u);
    CHECK_EQ((long)game_status(&game), (long)GAME_LOST);
}

static void test_a_player_on_one_hit_point_is_still_playing(void) {
    /* The floor is zero, not one: a player with a single hit point left is in the game, with the
       room in front of them, and dies on the monster that takes it. Dying on the third card of a
       room is the interesting case - the room is ready to complete, the deck can deal the next one,
       and none of that is available to a dead player. */
    uint8_t cards[8];
    cards[0] = CARD(SPADES, 14);
    cards[1] = CARD(SPADES, 5);
    cards[2] = CARD(SPADES, 2);
    cards[3] = CARD(HEARTS, 3);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 6u);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 1u);
    CHECK_EQ((long)game_status(&game), (long)GAME_IN_PROGRESS);
    CHECK_EQ((long)game.score, (long)game_score(&game));

    /* One hit point is a turn to spend: the room is still there and the potion in it still works. */
    CHECK_CAN(can_engage_card(&game, 0));
    CHECK_EQ(game.engaged_count, 2u);
    CHECK_REFUSED(complete_room(&game));
    CHECK_EQ(can_complete_room(&game), 0);

    /* The third card is a monster: hit points floor at zero, and a dead player standing in a room
       that is ready to complete has lost, and has no completion to take. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 0u);
    CHECK_EQ(game.engaged_count, CARDS_TO_COMPLETE_ROOM);
    CHECK(game.deck_length >= CARDS_TO_COMPLETE_ROOM);
    CHECK_EQ((long)game_status(&game), (long)GAME_LOST);
    CHECK_EQ((long)game.score, (long)game_score(&game));
    CHECK_CANNOT(can_complete_room(&game));
    CHECK_REFUSED(complete_room(&game));
    CHECK_CANNOT(can_avoid(&game));
    CHECK_REFUSED(avoid_room(&game));
    CHECK_EQ(list_is_canonical(&game), 1);
}

static void test_the_engagement_list_is_never_left_holding_the_last_room(void) {
    /* The list is the engine's whole record of what a room has engaged. Its slots past the length are
       cleared, by the room that starts, the room that is avoided and the room that is completed: the
       screens draw the list, and the luna manifests read it by offset, so a slot that is neither
       counted nor cleared is a third answer. */
    uint8_t cards[20];
    cards[0] = CARD(HEARTS, 2);
    cards[1] = CARD(DIAMONDS, 4);
    cards[2] = CARD(SPADES, 2);
    cards[3] = CARD(SPADES, 3);
    spades_run(cards + 4, 10);
    cards[14] = CARD(CLUBS, 2);
    cards[15] = CARD(CLUBS, 3);
    cards[16] = CARD(CLUBS, 4);
    cards[17] = CARD(HEARTS, 5);
    cards[18] = CARD(HEARTS, 6);
    cards[19] = CARD(HEARTS, 7);
    game_state_t game = game_from(cards, 20);

    CHECK_EQ(list_is_canonical(&game), 1);

    /* A room engaged part way: the slots past its length are clear. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(list_is_canonical(&game), 1);
    CHECK_CARD(game.engaged[0], CARD(HEARTS, 2));

    /* A room completed: the three cards that engaged are out of the game, and so is the record. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(complete_room(&game));
    CHECK_EQ(game.engaged_count, 0u);
    CHECK_EQ(list_is_canonical(&game), 1);

    /* And again: the list is cleared by every way out of a room, not by the one the player took. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(list_is_canonical(&game), 1);
    CHECK_ACCEPTED(complete_room(&game));
    CHECK_EQ(list_is_canonical(&game), 1);
}

static void test_a_weapon_collects_every_rank_once_and_the_cap_never_bites(void) {
    /* A weapon's attached ranks are strictly decreasing, so the most it can ever collect is the 13
       ranks 14 down to 2. The engine caps the list at MAX_ATTACHED, and a cap that dropped an attach
       would be silent: the monster would leave the game without ever becoming the weapon's limit.
       This reaches the top of the list - every rank of spades, a rank-14 weapon so nothing is paid
       for it - and then shows that nothing is left to attach: the cap is beyond the rules, not
       inside them. */
    uint8_t cards[19];
    cards[0] = CARD(DIAMONDS, MAX_RANK); /* the weapon */
    cards[1] = CARD(SPADES, 14);
    cards[2] = CARD(SPADES, 13);
    cards[3] = CARD(HEARTS, 2); /* the room's kept card, and every room's */
    cards[4] = CARD(SPADES, 12);
    cards[5] = CARD(SPADES, 11);
    cards[6] = CARD(SPADES, 10);
    cards[7] = CARD(SPADES, 9);
    cards[8] = CARD(SPADES, 8);
    cards[9] = CARD(SPADES, 7);
    cards[10] = CARD(SPADES, 6);
    cards[11] = CARD(SPADES, 5);
    cards[12] = CARD(SPADES, 4);
    cards[13] = CARD(SPADES, 3);
    cards[14] = CARD(SPADES, 2);
    cards[15] = CARD(HEARTS, 3);
    cards[16] = CARD(HEARTS, 4);
    cards[17] = CARD(HEARTS, 5);
    cards[18] = CARD(HEARTS, 6);

    game_state_t game = game_from(cards, 19);
    CHECK_ACCEPTED(engage_card(&game, at(&game, CARD(DIAMONDS, MAX_RANK)), 0));

    int rank;
    for (rank = 14; rank >= 2; rank--) {
        uint8_t monster = CARD(SPADES, rank);
        CHECK_CAN(is_weapon_usable(&game, monster));
        CHECK_ACCEPTED(engage_card(&game, at(&game, monster), 1));
        if (can_complete_room(&game)) {
            CHECK_ACCEPTED(complete_room(&game));
        }
    }

    CHECK_EQ(game.player.attached_count, MAX_ATTACHED);
    CHECK_EQ(game.player.health, MAX_HEALTH);

    /* Nothing left to attach: a 14th monster would need a rank below 2. */
    uint8_t deck[DECK_SIZE];
    build_deck(deck);
    uint8_t index;
    for (index = 0; index < DECK_SIZE; index++) {
        if (is_monster(deck[index])) {
            CHECK_EQ(is_weapon_usable(&game, deck[index]), 0);
        }
    }
}

/* ------------------------------------------------------------------ the game loop and the score */

static void test_create_game_deals_the_first_room(void) {
    game_state_t game;
    create_game(&game, 0x5A5A5A5Au);

    CHECK_EQ(game.room_length, ROOM_SIZE);
    CHECK_EQ(game.player.health, MAX_HEALTH);
    CHECK_EQ(game.player.weapon_card, CARD_NONE);
    CHECK_EQ(game.potion_used_this_room, 0u);
    CHECK_EQ(game.must_complete_room, 0u);
    CHECK_EQ((long)game_status(&game), (long)GAME_IN_PROGRESS);
    CHECK_EQ(cards_in_play(&game), DECK_SIZE);
}

static void test_the_game_is_lost_at_zero_hit_points(void) {
    uint8_t cards[8];
    cards[0] = CARD(SPADES, MAX_RANK);
    cards[1] = CARD(SPADES, 13);
    cards[2] = CARD(SPADES, 12);
    cards[3] = CARD(SPADES, 11);
    spades_run(cards + 4, 4);
    game_state_t game = game_from(cards, 8);

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 6u);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ(game.player.health, 0u);
    CHECK_EQ((long)game_status(&game), (long)GAME_LOST);

    /* A dead player has no moves, however ready the room in front of them is. */
    CHECK_CANNOT(can_avoid(&game));
    CHECK_CANNOT(can_engage_card(&game, 0));
    CHECK_CANNOT(can_complete_room(&game));
    CHECK_REFUSED(avoid_room(&game));
    CHECK_REFUSED(engage_card(&game, 0, 0));
    CHECK_REFUSED(complete_room(&game));
}

static void test_the_game_is_won_when_the_deck_cannot_deal(void) {
    uint8_t cards[6];
    cards[0] = CARD(HEARTS, 2);
    cards[1] = CARD(HEARTS, 3);
    cards[2] = CARD(HEARTS, 4);
    cards[3] = CARD(SPADES, 2);
    cards[4] = CARD(SPADES, 3);
    cards[5] = CARD(SPADES, 4);
    game_state_t game = game_from(cards, 6);

    CHECK_EQ(game.deck_length, 2u);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ((long)game_status(&game), (long)GAME_IN_PROGRESS);
    CHECK_EQ(can_complete_room(&game), 0); /* two engaged is not three */

    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ((long)game_status(&game), (long)GAME_WON);

    /* A room the deck cannot refill is a win, not a room to complete. */
    CHECK_EQ(can_complete_room(&game), 0);
    CHECK_REFUSED(complete_room(&game));
    CHECK_REFUSED(engage_card(&game, 0, 0));
    CHECK_REFUSED(avoid_room(&game));
}

static void test_a_deck_that_can_deal_one_more_room_is_not_a_win(void) {
    uint8_t cards[9];
    cards[0] = CARD(HEARTS, 2);
    cards[1] = CARD(HEARTS, 3);
    cards[2] = CARD(HEARTS, 4);
    cards[3] = CARD(SPADES, 2);
    spades_run(cards + 4, 5);
    game_state_t game = game_from(cards, 9);

    CHECK_EQ(game.deck_length, 5u);
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ((long)game_status(&game), (long)GAME_IN_PROGRESS);
    CHECK_CAN(can_complete_room(&game));

    CHECK_ACCEPTED(complete_room(&game));
    CHECK_EQ(game.room_length, ROOM_SIZE);
    CHECK_CARD(game.room[CARDS_TO_COMPLETE_ROOM], CARD(SPADES, 2));
    CHECK_EQ(game.deck_length, 2u);
}

static void test_the_score_is_live_and_forgives_the_monsters_left_on_a_win(void) {
    uint8_t cards[6];
    cards[0] = CARD(HEARTS, 2);
    cards[1] = CARD(HEARTS, 3);
    cards[2] = CARD(HEARTS, 4);
    cards[3] = CARD(HEARTS, 5);
    cards[4] = CARD(SPADES, 2);
    cards[5] = CARD(SPADES, 3);
    game_state_t game = game_from(cards, 6);

    /* While the game is being played, the score is the monsters left in the deck, counted against
       the player: this is the number the screen shows, and this engine answered 0 until the game
       ended. */
    CHECK_EQ((long)game_score(&game), -5L);
    CHECK_EQ((long)game.score, (long)game_score(&game));

    /* Winning pays the hit points left and forgives the deck's leftovers. */
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_ACCEPTED(engage_card(&game, 0, 0));
    CHECK_EQ((long)game_status(&game), (long)GAME_WON);
    CHECK_EQ((long)game_score(&game), (long)game.player.health);

    /* A lost game gets no prize for hit points it does not have. */
    uint8_t deadly[6];
    deadly[0] = CARD(SPADES, MAX_RANK);
    deadly[1] = CARD(SPADES, 13);
    deadly[2] = CARD(SPADES, 12);
    deadly[3] = CARD(SPADES, 11);
    deadly[4] = CARD(SPADES, 2);
    deadly[5] = CARD(SPADES, 3);
    game_state_t lost = game_from(deadly, 6);
    CHECK_ACCEPTED(engage_card(&lost, 0, 0));
    CHECK_ACCEPTED(engage_card(&lost, 0, 0));
    CHECK_EQ((long)game_status(&lost), (long)GAME_LOST);
    CHECK_EQ((long)game_score(&lost), -5L);
}

static void test_the_state_always_carries_the_derived_status_and_score(void) {
    /* The cartridge reads status and score out of the state - the screens and the luna manifests
       read them by offset - and both are functions of the rest of it. Every action writes them
       through, and this walks a whole game to prove they never part company. */
    uint8_t cards[DECK_SIZE];
    build_deck(cards);
    game_state_t game = game_from(cards, DECK_SIZE);

    int steps;
    for (steps = 0; steps < 200; steps++) {
        CHECK_EQ((long)game.status, (long)game_status(&game));
        CHECK_EQ((long)game.score, (long)game_score(&game));
        CHECK(list_is_canonical(&game));
        if (game_status(&game) != GAME_IN_PROGRESS) {
            break;
        }
        if (can_complete_room(&game)) {
            CHECK_ACCEPTED(complete_room(&game));
        } else if (game.room_length > 0) {
            CHECK_ACCEPTED(engage_card(&game, 0, is_weapon_usable(&game, game.room[0])));
        } else {
            break;
        }
    }
    CHECK(game_status(&game) != GAME_IN_PROGRESS);
    CHECK(steps < 199);
}

static void test_the_predicates_answer_what_the_actions_do(void) {
    /* The screen asks the predicates which of its messages to show; the actions are the rules. Over
       a whole game they may not disagree about a single move. */
    uint8_t cards[DECK_SIZE];
    build_deck(cards);
    game_state_t game = game_from(cards, DECK_SIZE);

    int step;
    for (step = 0; step < 400; step++) {
        if (game_status(&game) != GAME_IN_PROGRESS) {
            break;
        }
        CHECK(list_is_canonical(&game));
        game_state_t copy = game;
        CHECK_EQ(can_avoid(&game), avoid_room(&copy) == 0);
        copy = game;
        CHECK_EQ(can_complete_room(&game), complete_room(&copy) == 0);
        uint8_t index;
        for (index = 0; index < ROOM_SIZE; index++) {
            copy = game;
            CHECK_EQ(can_engage_card(&game, index), engage_card(&copy, index, 0) == 0);
        }

        if (can_complete_room(&game)) {
            CHECK_ACCEPTED(complete_room(&game));
        } else if (game.room_length > 0) {
            CHECK_ACCEPTED(engage_card(&game, 0, 0));
        } else {
            break;
        }
    }
    CHECK(game_status(&game) != GAME_IN_PROGRESS);
}

int main(void) {
    test_the_deck_is_the_reduced_deck_in_build_order();
    test_removed_cards_are_the_red_face_cards();
    test_the_deck_holds_every_card_once();
    test_card_kinds_are_the_suits();
    test_card_values_are_their_rank();
    test_card_identity();
    test_the_empty_card_is_no_card_of_the_deck();

    test_the_register_never_stops_and_never_repeats();
    test_a_zero_seed_still_shuffles();
    test_the_index_stays_below_the_bound();
    test_the_index_is_uniform();
    test_the_shuffle_is_a_permutation();
    test_the_shuffle_is_deterministic();
    test_the_register_is_the_one_both_ports_share();
    test_a_seed_deals_the_deck_both_ports_deal();
    test_the_shuffle_can_leave_a_card_where_it_started();
    test_the_shuffle_leaves_no_favourite_seat();
    test_the_deck_draws_from_the_top();
    test_the_deck_refills_at_the_bottom();
    test_monster_sum_counts_only_monsters();

    test_the_first_room_is_dealt_from_the_top();
    test_a_deck_shorter_than_a_room_is_dealt_short();
    test_avoiding_sends_the_room_to_the_bottom();
    test_a_room_with_a_card_engaged_cannot_be_avoided();
    test_engaging_a_card_moves_it_into_the_engagement_list();
    test_a_room_only_has_three_cards_to_engage();
    test_completing_a_room_keeps_its_last_card_last();
    test_the_engagement_list_is_never_left_holding_the_last_room();
    test_the_room_after_a_completed_room_starts_clean();

    test_a_monster_costs_its_rank();
    test_a_weapon_asked_for_and_not_equipped_is_no_weapon();
    test_a_weapon_pays_its_rank_and_the_monster_is_attached();
    test_declining_the_weapon_costs_the_full_rank_and_fights_nothing();
    test_a_weapon_stronger_than_the_monster_deals_nothing();
    test_the_monsters_attached_to_a_weapon_keep_the_order_they_were_fought_in();
    test_a_weapon_is_used_against_what_it_can_still_be_used_against();
    test_a_worn_out_weapon_takes_the_full_damage();
    test_a_potion_heals_up_to_the_cap_and_only_once_per_room();
    test_a_potion_heals_to_the_cap_and_no_further();
    test_equipping_a_weapon_discards_the_old_one();
    test_hit_points_are_floored_at_zero_and_that_ends_the_game();
    test_a_player_on_one_hit_point_is_still_playing();
    test_a_weapon_collects_every_rank_once_and_the_cap_never_bites();

    test_create_game_deals_the_first_room();
    test_the_game_is_lost_at_zero_hit_points();
    test_the_game_is_won_when_the_deck_cannot_deal();
    test_a_deck_that_can_deal_one_more_room_is_not_a_win();
    test_the_score_is_live_and_forgives_the_monsters_left_on_a_win();
    test_the_state_always_carries_the_derived_status_and_score();
    test_the_predicates_answer_what_the_actions_do();

    return test_summary();
}
