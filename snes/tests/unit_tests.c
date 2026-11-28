/* Host unit tests for the rules module: the cards, then the deck, rooms, player and game loop in
 * their own sections. These run on the host compiler, so the port stays testable before any
 * cartridge toolchain exists.
 */
#include <string.h>

#include "../src/cards.h"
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

  return test_summary();
}
