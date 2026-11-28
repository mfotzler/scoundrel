/* Host unit tests for the rules module: the cards, then the deck, rooms, player and game loop in
 * their own sections. These run on the host compiler, so the port stays testable before any
 * cartridge toolchain exists.
 */
#include <string.h>

#include "../src/cards.h"
#include "../src/deck.h"
#include "test.h"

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
    bool red = deck[index].suit == SUIT_DIAMONDS || deck[index].suit == SUIT_HEARTS;
    CHECK_EQ(is_removed(deck[index]), red && deck[index].rank >= FACE_RANK);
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
    CHECK_EQ(card_value(deck[index]), deck[index].rank);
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
    uint8_t byte = card_to_byte(deck[index]);
    CHECK(!seen[byte]);
    seen[byte] = true;
    used++;
    CHECK_CARD(card_from_byte(byte), deck[index]);
  }
  CHECK_EQ(used, FULL_DECK_SIZE);

  /* The bytes the shared fixtures spell. */
  CHECK_EQ(card_to_byte(card_of(SUIT_CLUBS, MIN_RANK)), 0x02u);
  CHECK_EQ(card_to_byte(card_of(SUIT_DIAMONDS, MAX_RANK)), 0x1Eu);
  CHECK_EQ(card_to_byte(card_of(SUIT_SPADES, MAX_RANK)), 0x3Eu);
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
      uint8_t byte = card_to_byte(cards[index]);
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
      seats[card_to_byte(cards[position])][position]++;
      if (!is_same_card(cards[position], sorted[position])) {
        moved[position] = true;
      }
    }
  }

  /* Every seat, for every card, sits within a third of its own average. A shuffle that only
   * moves the bottom of the deck, or one that swaps with the wrong end, is far outside it. */
  double mean = (double) deals / SCOUNDREL_DECK_SIZE;
  for (size_t card = 0; card < SCOUNDREL_DECK_SIZE; card++) {
    uint8_t byte = card_to_byte(sorted[card]);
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
  Deck remaining = deck_draw(deck, 3, drawn);
  CHECK_EQ(remaining.length, SCOUNDREL_DECK_SIZE - 3u);
  for (size_t index = 0; index < 3; index++) {
    CHECK_CARD(drawn[index], deck.cards[index]);
  }
  for (size_t index = 0; index < remaining.length; index++) {
    CHECK_CARD(remaining.cards[index], deck.cards[3 + index]);
  }

  /* A deck that cannot deal the whole count deals what it has, which is how the game is won. */
  Card all[SCOUNDREL_DECK_SIZE];
  Deck emptied = deck_draw(deck, SCOUNDREL_DECK_SIZE + 4, all);
  CHECK_EQ(emptied.length, 0u);
  for (size_t index = 0; index < SCOUNDREL_DECK_SIZE; index++) {
    CHECK_CARD(all[index], deck.cards[index]);
  }
}

static void test_the_deck_refills_at_the_bottom(void) {
  Deck deck = {0};
  deck.length = build_scoundrel_deck(deck.cards);

  Card room[4];
  Deck remaining = deck_draw(deck, 4, room);
  Deck refilled = deck_put_bottom(remaining, room, 4);

  /* The cards that were on top are now on the bottom, and everything else stayed where it was. */
  CHECK_EQ(refilled.length, SCOUNDREL_DECK_SIZE);
  for (size_t index = 0; index < remaining.length; index++) {
    CHECK_CARD(refilled.cards[index], remaining.cards[index]);
  }
  for (size_t index = 0; index < 4; index++) {
    CHECK_CARD(refilled.cards[remaining.length + index], room[index]);
  }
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

  return test_summary();
}
