/* Host unit tests for the rules module: the cards, then the deck, rooms, player and game loop in
 * their own sections. These run on the host compiler, so the port stays testable before any
 * cartridge toolchain exists.
 */
#include <string.h>

#include "../src/cards.h"
#include "../src/deck.h"
#include "../src/dungeon.h"
#include "../src/game.h"
#include "../src/player.h"
#include "test.h"

/* Cards are spelled the way the rules keep them: the suit in the high nibble, the rank in the low
 * one, and the zero byte is no card at all. */
#define CARD(digits) ((Card) (0x##digits))

static bool contains_card(const Card *cards, size_t length, Card wanted) {
  for (size_t index = 0; index < length; index++) {
    if (is_same_card(cards[index], wanted)) {
      return true;
    }
  }
  return false;
}

static void test_deck_is_the_standard_deck(void) {
  Card deck[FULL_DECK_SIZE];
  CHECK_EQ(build_deck(deck), FULL_DECK_SIZE);

  size_t index = 0;
  for (int suit = SUIT_CLUBS; suit <= SUIT_SPADES; suit++) {
    for (int rank = MIN_RANK; rank <= MAX_RANK; rank++) {
      CHECK_CARD(deck[index], card_of((Suit)suit, (uint8_t)rank));
      index++;
    }
  }
  CHECK_EQ(index, FULL_DECK_SIZE);
}

static void test_removed_cards_are_the_red_face_cards(void) {
  Card deck[FULL_DECK_SIZE];
  build_deck(deck);

  Card removed[FULL_DECK_SIZE];
  size_t removed_count = 0;
  for (size_t index = 0; index < FULL_DECK_SIZE; index++) {
    if (is_removed(deck[index])) {
      removed[removed_count++] = deck[index];
    }
  }
  CHECK_EQ(removed_count, 8u);

  /* Jack, queen, king and ace of the two red suits, and nothing else. */
  for (int suit = SUIT_DIAMONDS; suit <= SUIT_HEARTS; suit++) {
    for (int rank = FACE_RANK; rank <= MAX_RANK; rank++) {
      CHECK(contains_card(removed, removed_count, card_of((Suit)suit, (uint8_t)rank)));
    }
  }
  for (size_t index = 0; index < FULL_DECK_SIZE; index++) {
    bool red = card_suit(deck[index]) == SUIT_DIAMONDS || card_suit(deck[index]) == SUIT_HEARTS;
    CHECK_EQ(is_removed(deck[index]), red && card_rank(deck[index]) >= FACE_RANK);
  }
}

static void test_the_scoundrel_deck_keeps_the_rest(void) {
  Card deck[SCOUNDREL_DECK_SIZE];
  CHECK_EQ(build_scoundrel_deck(deck), SCOUNDREL_DECK_SIZE);

  /* The black face cards and the ace of each black suit stay. */
  static const int black_suits[2] = {SUIT_CLUBS, SUIT_SPADES};
  for (size_t suit = 0; suit < 2; suit++) {
    for (int rank = FACE_RANK; rank <= MAX_RANK; rank++) {
      CHECK(contains_card(deck, SCOUNDREL_DECK_SIZE, card_of((Suit)black_suits[suit], (uint8_t)rank)));
    }
  }
  /* Every red card ranked 2 through 10 stays. */
  for (int suit = SUIT_DIAMONDS; suit <= SUIT_HEARTS; suit++) {
    for (int rank = MIN_RANK; rank <= 10; rank++) {
      CHECK(contains_card(deck, SCOUNDREL_DECK_SIZE, card_of((Suit)suit, (uint8_t)rank)));
    }
  }

  /* The reduced deck keeps the order of the full deck, which is what the shared fixtures rely on. */
  Card full[FULL_DECK_SIZE];
  build_deck(full);
  size_t index = 0;
  for (size_t i = 0; i < FULL_DECK_SIZE; i++) {
    if (is_removed(full[i])) {
      continue;
    }
    CHECK_CARD(deck[index], full[i]);
    index++;
  }
  CHECK_EQ(index, SCOUNDREL_DECK_SIZE);
}

static void test_card_kinds(void) {
  CHECK_EQ(card_kind(card_of(SUIT_DIAMONDS, 10)), KIND_WEAPON);
  CHECK_EQ(card_kind(card_of(SUIT_HEARTS, 7)), KIND_POTION);
  CHECK_EQ(card_kind(card_of(SUIT_SPADES, 2)), KIND_MONSTER);
  CHECK_EQ(card_kind(card_of(SUIT_CLUBS, MAX_RANK)), KIND_MONSTER);
}

static void test_card_values_are_their_rank(void) {
  Card deck[FULL_DECK_SIZE];
  build_deck(deck);
  for (size_t index = 0; index < FULL_DECK_SIZE; index++) {
    CHECK_EQ(card_value(deck[index]), card_rank(deck[index]));
  }
  CHECK_EQ(card_value(card_of(SUIT_SPADES, 11)), 11u);
  CHECK_EQ(card_value(card_of(SUIT_CLUBS, MAX_RANK)), MAX_RANK);
}

static void test_rank_labels(void) {
  char label[CARD_TEXT_SIZE];

  rank_label(2, label);
  CHECK(strcmp(label, "2") == 0);
  rank_label(10, label);
  CHECK(strcmp(label, "10") == 0);
  rank_label(FACE_RANK, label);
  CHECK(strcmp(label, "jack") == 0);
  rank_label(12, label);
  CHECK(strcmp(label, "queen") == 0);
  rank_label(13, label);
  CHECK(strcmp(label, "king") == 0);
  rank_label(MAX_RANK, label);
  CHECK(strcmp(label, "ace") == 0);
}

static void test_card_text(void) {
  char text[CARD_TEXT_SIZE];

  format_card(card_of(SUIT_SPADES, MAX_RANK), text);
  CHECK(strcmp(text, "ace of spades") == 0);
  format_card(card_of(SUIT_DIAMONDS, 2), text);
  CHECK(strcmp(text, "2 of diamonds") == 0);
  format_card(card_of(SUIT_HEARTS, FACE_RANK), text);
  CHECK(strcmp(text, "jack of hearts") == 0);
}

static void test_card_identity(void) {
  CHECK(is_same_card(card_of(SUIT_HEARTS, 3), card_of(SUIT_HEARTS, 3)));
  CHECK(!is_same_card(card_of(SUIT_HEARTS, 3), card_of(SUIT_DIAMONDS, 3)));
  CHECK(!is_same_card(card_of(SUIT_HEARTS, 3), card_of(SUIT_HEARTS, 4)));
}

static void test_cards_pack_into_one_byte(void) {
  Card deck[FULL_DECK_SIZE];
  build_deck(deck);

  bool seen[256];
  size_t used = 0;
  memset(seen, 0, sizeof(seen));
  for (size_t index = 0; index < FULL_DECK_SIZE; index++) {
    CHECK(!seen[deck[index]]);
    seen[deck[index]] = true;
    used++;
    /* The two nibbles of the byte are the suit and the rank, and they come back out again. */
    CHECK_CARD(deck[index], card_of(card_suit(deck[index]), card_rank(deck[index])));
  }
  CHECK_EQ(used, FULL_DECK_SIZE);

  /* The bytes the shared fixtures spell. */
  CHECK_EQ(card_of(SUIT_CLUBS, MIN_RANK), 0x02u);
  CHECK_EQ(card_of(SUIT_DIAMONDS, MAX_RANK), 0x1Eu);
  CHECK_EQ(card_of(SUIT_SPADES, MAX_RANK), 0x3Eu);

  /* The zero byte is no card at all, which is what a slot that cannot be absent has to spell empty:
   * it is no card of the deck, and it is what a weapon with nothing equipped holds. */
  CHECK_EQ(NO_CARD, 0u);
  for (size_t index = 0; index < FULL_DECK_SIZE; index++) {
    CHECK_NE(deck[index], NO_CARD);
  }
  Player empty;
  create_player(&empty);
  CHECK_EQ(empty.weapon.card, NO_CARD);
  CHECK_EQ(empty.weapon.attached_length, 0u);
  CHECK(!weapon_is_equipped(empty.weapon));
}

static void test_the_register_cycles_through_every_nonzero_state(void) {
  static bool seen[65536];
  memset(seen, 0, sizeof(seen));

  Rng rng = rng_of(1);
  size_t states = 0;
  do {
    uint16_t state = rng_next(&rng);
    CHECK_NE(state, 0u);
    CHECK(!seen[state]);
    seen[state] = true;
    states++;
  } while (rng.state != 1 && states < 70000);

  /* A maximal length register: 65535 states, every one of them exactly once per cycle. */
  CHECK_EQ(states, 65535u);
}

static void test_a_zero_seed_is_never_used(void) {
  CHECK_NE(rng_of(0).state, 0u);
  CHECK_EQ(rng_of(0x0BEEu).state, 0x0BEEu);

  /* Zero has no way out of the register, so the seed that stands in for it has to keep going. */
  Rng rng = rng_of(0);
  for (size_t step = 0; step < 256; step++) {
    CHECK_NE(rng_next(&rng), 0u);
  }
}

static void test_the_index_stays_below_the_bound(void) {
  for (uint8_t bound = 1; bound <= SCOUNDREL_DECK_SIZE; bound++) {
    Rng rng = rng_of((uint16_t)(bound * 37u + 1u));
    for (size_t draw = 0; draw < 300; draw++) {
      CHECK(rng_below(&rng, bound) < bound);
    }
  }
}

static void test_the_index_is_uniform(void) {
  static size_t counts[SCOUNDREL_DECK_SIZE];
  memset(counts, 0, sizeof(counts));

  /* Over a full turn of the register every residue of the low byte is drawn about as often as the
   * next one, which is what keeps a shuffle from favouring the cards at the top of the deck. */
  Rng rng = rng_of(1);
  for (size_t draw = 0; draw < 65535; draw++) {
    counts[rng_below(&rng, SCOUNDREL_DECK_SIZE)]++;
  }

  size_t low = 65535;
  size_t high = 0;
  for (size_t index = 0; index < SCOUNDREL_DECK_SIZE; index++) {
    CHECK(counts[index] > 0u);
    if (counts[index] < low) {
      low = counts[index];
    }
    if (counts[index] > high) {
      high = counts[index];
    }
  }
  double mean = 65535.0 / SCOUNDREL_DECK_SIZE;
  CHECK((double)(high - low) < 0.1 * mean);
}

static void shuffle_with_seed(Card cards[SCOUNDREL_DECK_SIZE], Rng *rng) {
  deck_shuffle(cards, build_scoundrel_deck(cards), rng);
}

static void test_the_shuffle_is_a_permutation(void) {
  for (uint16_t seed = 1; seed < 32; seed++) {
    Card cards[SCOUNDREL_DECK_SIZE];
    Rng rng = rng_of(seed);
    shuffle_with_seed(cards, &rng);

    /* The shuffled deck is the reduced deck: every card once, and no card invented. */
    bool seen[256];
    memset(seen, 0, sizeof(seen));
    size_t unique = 0;
    for (size_t index = 0; index < SCOUNDREL_DECK_SIZE; index++) {
      Card byte = cards[index];
      CHECK(!seen[byte]);
      CHECK(byte < 0x40u);
      seen[byte] = true;
      unique++;
    }
    CHECK_EQ(unique, SCOUNDREL_DECK_SIZE);
  }
}

static void test_the_shuffle_is_deterministic(void) {
  Card left[SCOUNDREL_DECK_SIZE];
  Card right[SCOUNDREL_DECK_SIZE];
  Rng first = rng_of(0x0BEEu);
  Rng second = rng_of(0x0BEEu);
  shuffle_with_seed(left, &first);
  shuffle_with_seed(right, &second);

  size_t differences = 0;
  for (size_t index = 0; index < SCOUNDREL_DECK_SIZE; index++) {
    CHECK_CARD(left[index], right[index]);
    if (!is_same_card(left[index], right[index])) {
      differences++;
    }
  }
  CHECK_EQ(differences, 0u);
}

static void test_the_shuffle_can_leave_a_card_where_it_started(void) {
  /* Fisher-Yates lets a card stay where it is, and a shuffle that never does is Sattolo's
   * algorithm: a cycle, not a shuffle. Out of 2000 deals about 1300 leave a card at home, and one
   * that leaves none is a shuffle with an off by one in the swap range. */
  size_t deals_with_a_card_at_home = 0;
  for (size_t deal = 0; deal < 2000; deal++) {
    Card sorted[SCOUNDREL_DECK_SIZE];
    build_scoundrel_deck(sorted);
    Card cards[SCOUNDREL_DECK_SIZE];
    Rng rng = rng_of((uint16_t)(deal * 2653u % 65535u + 1u));
    shuffle_with_seed(cards, &rng);

    size_t at_home = 0;
    for (size_t position = 0; position < SCOUNDREL_DECK_SIZE; position++) {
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
  static uint16_t seats[64][SCOUNDREL_DECK_SIZE];
  static bool moved[SCOUNDREL_DECK_SIZE];
  memset(seats, 0, sizeof(seats));
  memset(moved, 0, sizeof(moved));

  size_t deals = 8000;
  Card sorted[SCOUNDREL_DECK_SIZE];
  build_scoundrel_deck(sorted);
  for (size_t deal = 0; deal < deals; deal++) {
    Card cards[SCOUNDREL_DECK_SIZE];
    Rng rng = rng_of((uint16_t)(deal * 2653u % 65535u + 1u));
    shuffle_with_seed(cards, &rng);
    for (size_t position = 0; position < SCOUNDREL_DECK_SIZE; position++) {
      seats[cards[position]][position]++;
      if (!is_same_card(cards[position], sorted[position])) {
        moved[position] = true;
      }
    }
  }

  /* Every seat, for every card, sits within a third of its own average. A shuffle that only
   * moves the bottom of the deck, or one that swaps with the wrong end, is far outside it. */
  double mean = (double) deals / SCOUNDREL_DECK_SIZE;
  for (size_t card = 0; card < SCOUNDREL_DECK_SIZE; card++) {
    Card byte = sorted[card];
    for (size_t position = 0; position < SCOUNDREL_DECK_SIZE; position++) {
      CHECK((double) seats[byte][position] > 0.7 * mean);
      CHECK((double) seats[byte][position] < 1.3 * mean);
    }
  }
  /* No card is stuck at the top of the deck, either. */
  for (size_t position = 0; position < SCOUNDREL_DECK_SIZE; position++) {
    CHECK(moved[position]);
  }
}

static void test_the_deck_draws_from_the_top(void) {
  Deck deck = {0};
  deck.length = build_scoundrel_deck(deck.cards);

  CHECK(deck_can_draw(deck, SCOUNDREL_DECK_SIZE));
  CHECK(deck_can_draw(deck, 3));
  CHECK(!deck_can_draw(deck, SCOUNDREL_DECK_SIZE + 1));

  Card drawn[3];
  Deck remaining;
  deck_draw(deck, 3, drawn, &remaining);
  CHECK_EQ(remaining.length, SCOUNDREL_DECK_SIZE - 3u);
  for (size_t index = 0; index < 3; index++) {
    CHECK_CARD(drawn[index], deck.cards[index]);
  }
  for (size_t index = 0; index < remaining.length; index++) {
    CHECK_CARD(remaining.cards[index], deck.cards[3 + index]);
  }

  /* A deck that cannot deal the whole count deals what it has, which is how the game is won. */
  Card all[SCOUNDREL_DECK_SIZE];
  Deck emptied;
  deck_draw(deck, SCOUNDREL_DECK_SIZE + 4, all, &emptied);
  CHECK_EQ(emptied.length, 0u);
  for (size_t index = 0; index < SCOUNDREL_DECK_SIZE; index++) {
    CHECK_CARD(all[index], deck.cards[index]);
  }
}

static void test_the_deck_refills_at_the_bottom(void) {
  Deck deck = {0};
  deck.length = build_scoundrel_deck(deck.cards);

  Card room[4];
  Deck remaining;
  deck_draw(deck, 4, room, &remaining);
  Deck refilled;
  deck_put_bottom(remaining, room, 4, &refilled);

  /* The cards that were on top are now on the bottom, and everything else stayed where it was. */
  CHECK_EQ(refilled.length, SCOUNDREL_DECK_SIZE);
  for (size_t index = 0; index < remaining.length; index++) {
    CHECK_CARD(refilled.cards[index], remaining.cards[index]);
  }
  for (size_t index = 0; index < 4; index++) {
    CHECK_CARD(refilled.cards[remaining.length + index], room[index]);
  }
}

/* The tests spell cards the way they are kept: the suit in the high nibble, the rank in the low. */
static const Card FIXTURE_ROOM[ROOM_SIZE] = {0x22, 0x13, 0x04, 0x35};
static void fixture_room(Card out[ROOM_SIZE]) {
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    out[index] = FIXTURE_ROOM[index];
  }
}

/** Ranks 2 and up of spades, the deck the room scenarios are dealt from. */
static void spades_run(Card out[], size_t count) {
  for (size_t index = 0; index < count; index++) {
    out[index] = card_of(SUIT_SPADES, (uint8_t)(index + MIN_RANK));
  }
}

/* The rules build a deck, a dungeon, a player and an equipped player into an out parameter: an
 * aggregate is never a return value, because the cartridge cannot afford the copy of one that would
 * be. The tests are host only and would rather have them as an expression, which is what these four
 * helpers are. */
static Deck cards_as_deck(const Card cards[], size_t length) {
  Deck deck;
  deck_of(cards, length, &deck);
  return deck;
}
static Dungeon deck_as_dungeon(Deck deck) {
  Dungeon dungeon;
  create_dungeon(deck, &dungeon);
  return dungeon;
}
static Player healthy_player(void) {
  Player player;
  create_player(&player);
  return player;
}
static Player equipped_with(Player player, Card card) {
  Player equipped;
  equip_weapon(player, card, &equipped);
  return equipped;
}

static Dungeon fixture(Deck deck, const Card room[], size_t room_length, const Card engaged[],
                       size_t engaged_length, bool last_room_avoided) {
  Dungeon dungeon;
  dungeon.deck = deck;
  for (size_t index = 0; index < room_length; index++) {
    dungeon.room[index] = room[index];
  }
  dungeon.room_length = room_length;
  for (size_t index = 0; index < engaged_length; index++) {
    dungeon.engaged[index] = engaged[index];
  }
  dungeon.engaged_length = engaged_length;
  dungeon.last_room_avoided = last_room_avoided;
  return dungeon;
}

/** Nothing engaged, and nothing to engage, spelled as an empty list. */
static const Card no_cards[1];

/** Every card in the dungeon is in exactly one of its three places. */
static size_t cards_in_play(Dungeon dungeon) {
  return dungeon.deck.length + dungeon.room_length + dungeon.engaged_length;
}

static void test_create_dungeon_deals_a_room_from_the_top(void) {
  Card cards[SCOUNDREL_DECK_SIZE];
  size_t length = build_scoundrel_deck(cards);
  Dungeon dungeon = deck_as_dungeon(cards_as_deck(cards, length));

  CHECK_EQ(dungeon.room_length, ROOM_SIZE);
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    CHECK_CARD(dungeon.room[index], cards[index]);
  }
  CHECK_EQ(dungeon.deck.length, SCOUNDREL_DECK_SIZE - ROOM_SIZE);
  CHECK_EQ(dungeon.engaged_length, 0u);
  CHECK(!dungeon.last_room_avoided);
  CHECK_EQ(cards_in_play(dungeon), SCOUNDREL_DECK_SIZE);
}

static void test_avoiding_a_room(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[ROOM_SIZE];
  fixture_room(room);
  Dungeon dungeon = fixture(cards_as_deck(deck_cards, 10), room, ROOM_SIZE, no_cards, 0, false);

  Dungeon next;
  CHECK_EQ(dungeon_avoid(dungeon, &next), REASON_OK);

  /* The room cards go to the bottom of the deck, and the next room comes from its top. */
  CHECK_EQ(next.deck.length, 10u);
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    CHECK_CARD(next.deck.cards[next.deck.length - ROOM_SIZE + index], room[index]);
    CHECK_CARD(next.room[index], deck_cards[index]);
  }
  CHECK(next.last_room_avoided);
  CHECK_EQ(next.engaged_length, 0u);
  CHECK_EQ(cards_in_play(next), 14u);

  /* And the player may not avoid twice in a row. */
  CHECK(!can_avoid_room(next));
  CHECK_EQ(dungeon_avoid(next, &next), REASON_ROOM_ALREADY_AVOIDED);

  /* And the room they already engaged a card of is no longer theirs to avoid. */
  Dungeon half;
  CHECK_EQ(dungeon_engage(dungeon, room[0], &half), REASON_OK);
  CHECK(!can_avoid_room(half));
  CHECK_EQ(dungeon_avoid(half, &half), REASON_ROOM_ALREADY_ENGAGED);
}

static void test_engaging_a_room_card(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[ROOM_SIZE];
  fixture_room(room);
  Dungeon dungeon = fixture(cards_as_deck(deck_cards, 10), room, ROOM_SIZE, no_cards, 0, false);

  for (size_t index = 0; index < ROOM_SIZE; index++) {
    CHECK(can_engage_card(dungeon, room[index]));
  }
  CHECK(!can_engage_card(dungeon, CARD(29)));

  Dungeon next;
  CHECK_EQ(dungeon_engage(dungeon, CARD(29), &next), REASON_CANNOT_ENGAGE_CARD);

  /* The engaged card leaves the room, the rest keep their order, and the engagement is recorded. */
  CHECK_EQ(dungeon_engage(dungeon, room[1], &next), REASON_OK);
  CHECK_EQ(next.room_length, ROOM_SIZE - 1);
  CHECK_CARD(next.room[0], room[0]);
  CHECK_CARD(next.room[1], room[2]);
  CHECK_CARD(next.room[2], room[3]);
  CHECK_EQ(next.engaged_length, 1u);
  CHECK_CARD(next.engaged[0], room[1]);

  /* Engagements are recorded in the order they happened, and a card cannot be engaged twice. */
  Dungeon second;
  CHECK_EQ(dungeon_engage(next, room[2], &second), REASON_OK);
  CHECK_CARD(second.engaged[0], room[1]);
  CHECK_CARD(second.engaged[1], room[2]);
  CHECK_EQ(second.room_length, ROOM_SIZE - 2);
  CHECK_CARD(second.room[0], room[0]);
  CHECK_CARD(second.room[1], room[3]);
  CHECK(!can_engage_card(second, room[1]));
  CHECK_EQ(cards_in_play(second), 14u);
}

static void test_engaging_more_than_three_cards(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[ROOM_SIZE];
  fixture_room(room);
  Card engaged[ENGAGEMENTS_PER_ROOM] = {room[2], room[0], room[3]};
  Dungeon full = fixture(cards_as_deck(deck_cards, 10), room, ROOM_SIZE, engaged, ENGAGEMENTS_PER_ROOM,
                         false);

  /* A room only has so many cards to engage. */
  CHECK(!can_engage_card(full, room[1]));
  Dungeon next;
  CHECK_EQ(dungeon_engage(full, room[1], &next), REASON_CANNOT_ENGAGE_CARD);
}

static void test_completing_a_room(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[1] = {CARD(39)};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(13), CARD(04)};
  Dungeon ready = fixture(cards_as_deck(deck_cards, 10), room, 1, engaged, ENGAGEMENTS_PER_ROOM, true);

  CHECK(can_complete_room(ready));
  Dungeon next;
  CHECK_EQ(dungeon_complete(ready, &next), REASON_OK);

  /* Three cards are dealt from the deck and the room's last card is kept, dealt last. */
  CHECK_EQ(next.room_length, ROOM_SIZE);
  for (size_t index = 0; index < CARDS_DEALT_PER_ROOM; index++) {
    CHECK_CARD(next.room[index], deck_cards[index]);
  }
  CHECK_CARD(next.room[CARDS_DEALT_PER_ROOM], room[0]);
  for (size_t index = 0; index < next.deck.length; index++) {
    CHECK_CARD(next.deck.cards[index], deck_cards[CARDS_DEALT_PER_ROOM + index]);
  }
  CHECK_EQ(next.deck.length, 7u);

  /* The engaged cards left the game, and completing a room lifts the avoid restriction. */
  CHECK_EQ(next.engaged_length, 0u);
  CHECK(!next.last_room_avoided);
  CHECK(can_avoid_room(next));
  CHECK_EQ(cards_in_play(next), 11u);
}

static void test_completing_a_room_needs_the_deck_and_three_engagements(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[1] = {CARD(39)};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(13), CARD(04)};

  Card short_deck[2];
  spades_run(short_deck, 2);

  /* Two cards engaged is not three. */
  Dungeon two = fixture(cards_as_deck(deck_cards, 10), room, 1, engaged, 2, false);
  CHECK(!can_complete_room(two));
  Dungeon next;
  CHECK_EQ(dungeon_complete(two, &next), REASON_CANNOT_COMPLETE_ROOM);

  /* A deck that cannot deal the next room cannot complete one either. */
  Dungeon starving = fixture(cards_as_deck(short_deck, 2), room, 1, engaged, ENGAGEMENTS_PER_ROOM, false);
  CHECK(!can_complete_room(starving));
  CHECK_EQ(dungeon_complete(starving, &next), REASON_CANNOT_COMPLETE_ROOM);

  Dungeon empty_deck = fixture(cards_as_deck(short_deck, 0), room, 1, engaged, ENGAGEMENTS_PER_ROOM, false);
  CHECK(!can_complete_room(empty_deck));
  CHECK_EQ(dungeon_complete(empty_deck, &next), REASON_CANNOT_COMPLETE_ROOM);
}

/* A player with hit points, a weapon card and whatever is attached to it. The zero byte is no
 * weapon at all, which is what a slot that cannot be absent has to spell empty. */
#define NO_WEAPON NO_CARD

static Player player_at(uint8_t health, Card weapon_card, const Card attached[],
                        size_t attached_length) {
  Player player;
  player.health = health;
  player.weapon.card = weapon_card;
  for (size_t index = 0; index < attached_length; index++) {
    player.weapon.attached[index] = attached[index];
  }
  player.weapon.attached_length = attached_length;
  return player;
}

static void test_a_player_starts_at_full_health(void) {
  Player player = healthy_player();

  CHECK_EQ(INITIAL_HEALTH, MAX_HEALTH);
  CHECK_EQ(player.health, MAX_HEALTH);
  CHECK(!weapon_is_equipped(player.weapon));
  CHECK_EQ(player.weapon.attached_length, 0u);
}

static void test_hit_points_are_capped_and_floored(void) {
  CHECK_EQ(cap_health(MAX_HEALTH + 1), MAX_HEALTH);
  CHECK_EQ(cap_health(MAX_HEALTH), MAX_HEALTH);
  CHECK_EQ(cap_health(15), 15u);
  CHECK_EQ(cap_health(0), 0u);
  CHECK_EQ(cap_health(-1), 0u);
}

static void test_equipping_a_weapon_discards_the_old_one(void) {
  Card attached[1] = {CARD(06)};
  Player equipped = player_at(MAX_HEALTH, CARD(14), attached, 1);

  Player fresh = equipped_with(healthy_player(), CARD(17));
  CHECK_EQ(fresh.health, MAX_HEALTH);
  CHECK(weapon_is_equipped(fresh.weapon));
  CHECK_CARD(fresh.weapon.card, CARD(17));
  CHECK_EQ(fresh.weapon.attached_length, 0u);

  /* The weapon the card replaces goes, and the monsters attached to it go with it. */
  Player replaced = equipped_with(equipped, CARD(19));
  CHECK_CARD(replaced.weapon.card, CARD(19));
  CHECK_EQ(replaced.weapon.attached_length, 0u);
}

static void test_a_weapon_is_used_against_what_it_can_still_be_used_against(void) {
  Card none[1] = {NO_CARD};
  Weapon fresh = player_at(MAX_HEALTH, CARD(14), none, 0).weapon;
  CHECK(can_fight_with_weapon(fresh, CARD(3E)));

  Card clubs_6[1] = {CARD(06)};
  Weapon used = player_at(MAX_HEALTH, CARD(14), clubs_6, 1).weapon;
  CHECK(can_fight_with_weapon(used, CARD(35)));
  CHECK(!can_fight_with_weapon(used, CARD(36)));
  CHECK(!can_fight_with_weapon(used, CARD(37)));

  /* Every monster attached to the weapon narrows it, not only the last one. */
  Card attached[2] = {CARD(06), CARD(35)};
  Weapon worn = player_at(MAX_HEALTH, CARD(14), attached, 2).weapon;
  CHECK(can_fight_with_weapon(worn, CARD(04)));
  CHECK(!can_fight_with_weapon(worn, CARD(05)));
}

static void test_fighting_a_monster(void) {
  Player player = healthy_player();
  Card none[1] = {NO_CARD};

  Player fought;
  fight_monster(player, CARD(36), false, &fought);
  CHECK_EQ(fought.health, 14u);

  /* Being asked to use a weapon that is not equipped does not conjure one. */
  fight_monster(player, CARD(36), true, &fought);
  CHECK_EQ(fought.health, 14u);
  CHECK(!weapon_is_equipped(fought.weapon));

  /* A weapon weaker than the monster is still a weapon: the damage cannot go below zero. */
  Player with_ten = player_at(MAX_HEALTH, CARD(1A), none, 0);
  fight_monster(with_ten, CARD(04), true, &fought);
  CHECK_EQ(fought.health, MAX_HEALTH);

  /* With the weapon the damage is the monster's rank less the weapon's, and the monster is
   * attached to the weapon. */
  Player with_two = player_at(MAX_HEALTH, CARD(12), none, 0);
  fight_monster(with_two, CARD(04), true, &fought);
  CHECK_EQ(fought.health, 18u);
  CHECK_CARD(fought.weapon.card, CARD(12));
  CHECK_EQ(fought.weapon.attached_length, 1u);
  CHECK_CARD(fought.weapon.attached[0], CARD(04));

  /* A weapon that cannot be used against this monster takes the full damage, and keeps whatever it
   * already had attached. */
  Card clubs_6[1] = {CARD(06)};
  Player worn = player_at(MAX_HEALTH, CARD(14), clubs_6, 1);
  fight_monster(worn, CARD(37), true, &fought);
  CHECK_EQ(fought.health, 13u);
  CHECK_CARD(fought.weapon.card, CARD(14));
  CHECK_EQ(fought.weapon.attached_length, 1u);
  CHECK_CARD(fought.weapon.attached[0], CARD(06));

  /* Fighting without the weapon leaves the weapon alone. */
  Player with_four = player_at(MAX_HEALTH, CARD(14), none, 0);
  fight_monster(with_four, CARD(36), false, &fought);
  CHECK_EQ(fought.health, 14u);
  CHECK_CARD(fought.weapon.card, CARD(14));
  CHECK_EQ(fought.weapon.attached_length, 0u);

  /* Every monster fought with the weapon is attached to it, in the order they were fought. */
  Player with_ten_full = player_at(MAX_HEALTH, CARD(1A), none, 0);
  Player second;
  fight_monster(with_ten_full, CARD(35), true, &fought);
  fight_monster(fought, CARD(04), true, &second);
  CHECK_EQ(second.health, MAX_HEALTH);
  CHECK_EQ(second.weapon.attached_length, 2u);
  CHECK_CARD(second.weapon.attached[0], CARD(35));
  CHECK_CARD(second.weapon.attached[1], CARD(04));

  /* Hit points are floored at 0, and 0 hit points ends the game. */
  Player hurt = player_at(8, NO_WEAPON, none, 0);
  fight_monster(hurt, CARD(3E), false, &fought);
  CHECK_EQ(fought.health, 0u);
}

static void test_a_potion_heals_up_to_the_cap(void) {
  Card none[1] = {NO_CARD};
  Player drunk;

  drink_potion(player_at(8, NO_WEAPON, none, 0), CARD(27), &drunk);
  CHECK_EQ(drunk.health, 15u);
  drink_potion(player_at(18, NO_WEAPON, none, 0), CARD(2A), &drunk);
  CHECK_EQ(drunk.health, MAX_HEALTH);
  drink_potion(player_at(MAX_HEALTH, NO_WEAPON, none, 0), CARD(22), &drunk);
  CHECK_EQ(drunk.health, MAX_HEALTH);
  /* A potion is not a weapon, and drinking one does not put the player in one. */
  CHECK(!weapon_is_equipped(drunk.weapon));
}

static void test_zero_hit_points_end_the_game(void) {
  Card none[1] = {NO_CARD};
  CHECK(is_dead(player_at(0, NO_WEAPON, none, 0)));
  CHECK(!is_dead(player_at(1, NO_WEAPON, none, 0)));
  CHECK(!is_dead(healthy_player()));
}

/** A game out of a dungeon, a player and whether this room's potion is drunk. */
static Game scenario(Dungeon dungeon, Player player, bool potion_drunk) {
  Game game;
  game.dungeon = dungeon;
  game.player = player;
  game.potion_drunk = potion_drunk;
  return game;
}

/** The default scenario: 10 spades left to be dealt, a room of 2 of hearts, 4 of clubs, 5 of
 * diamonds and 9 of spades, and a healthy player with nothing drunk. */
static Dungeon default_dungeon(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[ROOM_SIZE] = {CARD(22), CARD(04), CARD(15), CARD(39)};
  Card none[1] = {NO_CARD};
  return fixture(cards_as_deck(deck_cards, 10), room, ROOM_SIZE, none, 0, false);
}

static Game scenario_with_player(Player player) { return scenario(default_dungeon(), player, false); }
static Game scenario_with_dungeon(Dungeon dungeon) { return scenario(dungeon, healthy_player(), false); }
static Game scenario_with_potion_drunk(bool potion_drunk) {
  return scenario(default_dungeon(), healthy_player(), potion_drunk);
}

static void test_create_game_deals_the_first_room(void) {
  Card cards[SCOUNDREL_DECK_SIZE];
  size_t length = build_scoundrel_deck(cards);
  Game game;
  create_game(cards_as_deck(cards, length), &game);

  CHECK_EQ(game.dungeon.room_length, ROOM_SIZE);
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    CHECK_CARD(game.dungeon.room[index], cards[index]);
  }
  CHECK_EQ(game.player.health, MAX_HEALTH);
  CHECK(!weapon_is_equipped(game.player.weapon));
  CHECK(!game.potion_drunk);
  CHECK_EQ(game_status(game), STATUS_PLAYING);
}

static void test_engaging_a_card_applies_its_effect(void) {
  Card none[1] = {NO_CARD};
  Player hurt = player_at(15, NO_WEAPON, none, 0);
  Game next;

  /* The first potion of a room heals. */
  CHECK_EQ(game_engage_card(scenario_with_player(hurt), CARD(22), false, &next), REASON_OK);
  CHECK_EQ(next.player.health, 17u);
  CHECK(next.potion_drunk);
  CHECK_CARD(next.dungeon.engaged[0], CARD(22));

  /* A second potion in the same room is engaged and discarded. */
  Game drunk = scenario(default_dungeon(), hurt, true);
  CHECK_EQ(game_engage_card(drunk, CARD(22), false, &next), REASON_OK);
  CHECK_EQ(next.player.health, 15u);
  CHECK_EQ(next.dungeon.engaged_length, 1u);

  /* A weapon is equipped, and the one it replaces goes with the monsters attached to it. */
  Card attached[1] = {CARD(06)};
  Player wearing = player_at(MAX_HEALTH, CARD(14), attached, 1);
  CHECK_EQ(game_engage_card(scenario_with_player(wearing), CARD(15), false, &next), REASON_OK);
  CHECK_CARD(next.player.weapon.card, CARD(15));
  CHECK_EQ(next.player.weapon.attached_length, 0u);

  /* A monster deals its rank, less the rank of a weapon that can be used against it. */
  CHECK_EQ(game_engage_card(scenario_with_player(hurt), CARD(04), false, &next), REASON_OK);
  CHECK_EQ(next.player.health, 11u);

  Player with_two = player_at(MAX_HEALTH, CARD(12), none, 0);
  CHECK_EQ(game_engage_card(scenario_with_player(with_two), CARD(04), true, &next), REASON_OK);
  CHECK_EQ(next.player.health, 18u);
  CHECK_CARD(next.player.weapon.card, CARD(12));
  CHECK_CARD(next.player.weapon.attached[0], CARD(04));

  /* Only the cards of the room can be engaged, and each of them once. */
  Game game = scenario_with_player(hurt);
  CHECK(!game_can_engage_card(game, CARD(27)));
  CHECK_EQ(game_engage_card(game, CARD(27), false, &next), REASON_CANNOT_ENGAGE_CARD);
  CHECK_EQ(game_engage_card(game, CARD(22), false, &next), REASON_OK);
  CHECK(!game_can_engage_card(next, CARD(22)));
  CHECK_EQ(game_engage_card(next, CARD(22), false, &next), REASON_CANNOT_ENGAGE_CARD);
}

static void test_the_game_is_lost_at_zero_hit_points(void) {
  Card none[1] = {NO_CARD};
  Game dead = scenario_with_player(player_at(0, NO_WEAPON, none, 0));
  CHECK_EQ(game_status(dead), STATUS_LOST);

  /* A dead player has no moves, however ready the room in front of them is. */
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[1] = {CARD(39)};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(04), CARD(15)};
  Game ready = scenario_with_dungeon(
      fixture(cards_as_deck(deck_cards, 10), room, 1, engaged, ENGAGEMENTS_PER_ROOM, false));
  ready.player = player_at(0, NO_WEAPON, none, 0);
  CHECK_EQ(game_status(ready), STATUS_LOST);
  CHECK(!game_can_engage_card(ready, CARD(39)));
  CHECK(!game_can_avoid_room(ready));
  CHECK(!game_can_complete_room(ready));

  Game next;
  CHECK_EQ(game_engage_card(ready, CARD(39), false, &next), REASON_GAME_IS_OVER);
  CHECK_EQ(game_avoid_room(ready, &next), REASON_GAME_IS_OVER);
  CHECK_EQ(game_complete_room(ready, &next), REASON_GAME_IS_OVER);
}

static void test_the_game_is_won_when_the_deck_cannot_deal(void) {
  Card short_deck[2];
  spades_run(short_deck, 2);
  Card deck_cards[3];
  spades_run(deck_cards, 3);
  Card room[1] = {NO_CARD};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(04), CARD(15)};

  CHECK_EQ(game_status(scenario_with_dungeon(
               fixture(cards_as_deck(short_deck, 2), room, 0, engaged, ENGAGEMENTS_PER_ROOM, false))),
           STATUS_WON);
  CHECK_EQ(game_status(scenario_with_dungeon(
               fixture(cards_as_deck(deck_cards, 3), room, 0, engaged, ENGAGEMENTS_PER_ROOM, false))),
           STATUS_PLAYING);

  /* Engaging the third card of a room that leaves nothing to deal wins the game, and a room that
   * cannot be dealt cannot be completed either. */
  Card one[1] = {CARD(15)};
  Card two_engaged[2] = {CARD(22), CARD(04)};
  Game almost = scenario_with_dungeon(
      fixture(cards_as_deck(short_deck, 2), one, 1, two_engaged, 2, false));
  Game next;
  CHECK_EQ(game_engage_card(almost, CARD(15), false, &next), REASON_OK);
  CHECK_EQ(game_status(next), STATUS_WON);
  CHECK_EQ(game_complete_room(next, &next), REASON_GAME_IS_OVER);
}

static void test_avoiding_the_room_in_the_game(void) {
  Game game = scenario_with_dungeon(default_dungeon());
  Card room[ROOM_SIZE];
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    room[index] = game.dungeon.room[index];
  }

  Game avoided;
  CHECK_EQ(game_avoid_room(game, &avoided), REASON_OK);
  for (size_t index = 0; index < ROOM_SIZE; index++) {
    CHECK_CARD(avoided.dungeon.deck.cards[avoided.dungeon.deck.length - ROOM_SIZE + index],
               room[index]);
    CHECK_CARD(avoided.dungeon.room[index], game.dungeon.deck.cards[index]);
  }

  /* Not twice in a row, and the game says so before the dungeon does. */
  Game next;
  CHECK(!game_can_avoid_room(avoided));
  CHECK_EQ(game_avoid_room(avoided, &next), REASON_ROOM_ALREADY_AVOIDED);

  /* And a room with a card engaged has to be completed, not avoided. */
  Game engaged_one;
  CHECK_EQ(game_engage_card(game, room[0], false, &engaged_one), REASON_OK);
  CHECK(!game_can_avoid_room(engaged_one));
  CHECK_EQ(game_avoid_room(engaged_one, &next), REASON_ROOM_ALREADY_ENGAGED);

  /* And the next room starts with a free potion. */
  Game drunk = scenario_with_potion_drunk(true);
  CHECK_EQ(game_avoid_room(drunk, &next), REASON_OK);
  CHECK(!next.potion_drunk);
}

static void test_completing_the_room_in_the_game(void) {
  Card deck_cards[10];
  spades_run(deck_cards, 10);
  Card room[1] = {CARD(39)};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(04), CARD(15)};
  Game ready = scenario_with_dungeon(
      fixture(cards_as_deck(deck_cards, 10), room, 1, engaged, ENGAGEMENTS_PER_ROOM, true));

  Game next;
  CHECK_EQ(game_complete_room(ready, &next), REASON_OK);
  for (size_t index = 0; index < CARDS_DEALT_PER_ROOM; index++) {
    CHECK_CARD(next.dungeon.room[index], deck_cards[index]);
  }
  CHECK_CARD(next.dungeon.room[CARDS_DEALT_PER_ROOM], room[0]);
  CHECK(!next.dungeon.last_room_avoided);
  CHECK(!next.potion_drunk);

  /* Without 3 cards engaged, there is no room to complete. */
  Game two = scenario_with_dungeon(
      fixture(cards_as_deck(deck_cards, 10), room, 1, engaged, 2, false));
  CHECK(!game_can_complete_room(two));
  CHECK_EQ(game_complete_room(two, &next), REASON_CANNOT_COMPLETE_ROOM);
}

static void test_the_score_forgives_the_monsters_left_on_a_win(void) {
  Card monsters[4] = {CARD(32), CARD(03), CARD(15), CARD(24)};
  Card keep[1] = {CARD(39)};
  Card none[1] = {NO_CARD};
  Game in_play = scenario_with_dungeon(
      fixture(cards_as_deck(monsters, 4), keep, 1, none, 0, false));
  CHECK_EQ(score(in_play), -5);

  Card mixed[3] = {CARD(19), CARD(2A), CARD(32)};
  Game potions = scenario_with_dungeon(fixture(cards_as_deck(mixed, 3), keep, 1, none, 0, false));
  CHECK_EQ(score(potions), -2);

  /* Winning pays the hit points left. */
  Card two_monsters[2] = {CARD(32), CARD(03)};
  Card empty[1] = {NO_CARD};
  Card engaged[ENGAGEMENTS_PER_ROOM] = {CARD(22), CARD(04), CARD(15)};
  Game won = scenario(fixture(cards_as_deck(two_monsters, 2), empty, 0, engaged, ENGAGEMENTS_PER_ROOM, false),
                      player_at(8, NO_WEAPON, none, 0), false);
  CHECK_EQ(game_status(won), STATUS_WON);
  CHECK_EQ(score(won), 8);

  /* A win never counts the monsters it left in the deck. */
  Card leftovers[2] = {CARD(02), CARD(03)};
  Game won_with_leftovers = scenario(
      fixture(cards_as_deck(leftovers, 2), empty, 0, engaged, ENGAGEMENTS_PER_ROOM, false),
      player_at(5, NO_WEAPON, none, 0), false);
  CHECK_EQ(game_status(won_with_leftovers), STATUS_WON);
  CHECK_EQ(score(won_with_leftovers), 5);

  /* A lost game gets no prize for hit points it does not have. */
  Game lost = scenario(
      fixture(cards_as_deck(two_monsters, 2), keep, 1, none, 0, false), player_at(0, NO_WEAPON, none, 0),
      false);
  CHECK_EQ(score(lost), -5);
}

int main(void) {
  test_deck_is_the_standard_deck();
  test_removed_cards_are_the_red_face_cards();
  test_the_scoundrel_deck_keeps_the_rest();
  test_card_kinds();
  test_card_values_are_their_rank();
  test_rank_labels();
  test_card_text();
  test_card_identity();
  test_cards_pack_into_one_byte();

  test_the_register_cycles_through_every_nonzero_state();
  test_a_zero_seed_is_never_used();
  test_the_index_stays_below_the_bound();
  test_the_index_is_uniform();
  test_the_shuffle_is_a_permutation();
  test_the_shuffle_is_deterministic();
  test_the_shuffle_can_leave_a_card_where_it_started();
  test_the_shuffle_leaves_no_favourite_seat();
  test_the_deck_draws_from_the_top();
  test_the_deck_refills_at_the_bottom();

  test_create_dungeon_deals_a_room_from_the_top();
  test_avoiding_a_room();
  test_engaging_a_room_card();
  test_engaging_more_than_three_cards();
  test_completing_a_room();
  test_completing_a_room_needs_the_deck_and_three_engagements();

  test_a_player_starts_at_full_health();
  test_hit_points_are_capped_and_floored();
  test_equipping_a_weapon_discards_the_old_one();
  test_a_weapon_is_used_against_what_it_can_still_be_used_against();
  test_fighting_a_monster();
  test_a_potion_heals_up_to_the_cap();
  test_zero_hit_points_end_the_game();

  test_create_game_deals_the_first_room();
  test_engaging_a_card_applies_its_effect();
  test_the_game_is_lost_at_zero_hit_points();
  test_the_game_is_won_when_the_deck_cannot_deal();
  test_avoiding_the_room_in_the_game();
  test_completing_the_room_in_the_game();
  test_the_score_forgives_the_monsters_left_on_a_win();

  return test_summary();
}
