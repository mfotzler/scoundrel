#include "cards.h"

#include <stdio.h>

Card card_of(Suit suit, uint8_t rank) { return (Card)(((unsigned) suit << 4) | rank); }

Suit card_suit(Card card) { return (Suit)(card >> 4); }
uint8_t card_rank(Card card) { return (uint8_t) (card & 0x0Fu); }

bool is_same_card(Card left, Card right) { return left == right; }

CardKind card_kind(Card card) {
  switch (card_suit(card)) {
    case SUIT_DIAMONDS:
      return KIND_WEAPON;
    case SUIT_HEARTS:
      return KIND_POTION;
    case SUIT_CLUBS:
    case SUIT_SPADES:
      return KIND_MONSTER;
  }
  return KIND_MONSTER; /* every suit is covered above; unreachable, and the switch is exhaustive */
}

uint8_t card_value(Card card) { return card_rank(card); }

bool is_removed(Card card) {
  Suit suit = card_suit(card);
  bool is_red = suit == SUIT_DIAMONDS || suit == SUIT_HEARTS;
  return is_red && card_rank(card) >= FACE_RANK;
}

size_t build_deck(Card out[FULL_DECK_SIZE]) {
  size_t index = 0;
  int suit;
  int rank;
  for (suit = SUIT_CLUBS; suit <= SUIT_SPADES; suit++) {
    for (rank = MIN_RANK; rank <= MAX_RANK; rank++) {
      out[index++] = card_of((Suit) suit, (uint8_t) rank);
    }
  }
  return index;
}

size_t build_scoundrel_deck(Card out[SCOUNDREL_DECK_SIZE]) {
  Card full[FULL_DECK_SIZE];
  build_deck(full);
  size_t index = 0;
  size_t i;
  for (i = 0; i < FULL_DECK_SIZE; i++) {
    if (!is_removed(full[i])) {
      out[index++] = full[i];
    }
  }
  return index;
}

static const char FACE_NAMES[4][7] = {"jack", "queen", "king", "ace"};
static const char SUIT_NAMES[4][12] = {"clubs", "diamonds", "hearts", "spades"};

void rank_label(uint8_t rank, char out[CARD_RANK_TEXT_SIZE]) {
  if (rank >= FACE_RANK) {
    snprintf(out, CARD_RANK_TEXT_SIZE, "%s", FACE_NAMES[rank - FACE_RANK]);
  } else {
    snprintf(out, CARD_RANK_TEXT_SIZE, "%u", (unsigned) rank);
  }
}

void format_card(Card card, char out[CARD_TEXT_SIZE]) {
  char label[CARD_RANK_TEXT_SIZE];
  rank_label(card_rank(card), label);
  snprintf(out, CARD_TEXT_SIZE, "%s of %s", label, SUIT_NAMES[card_suit(card)]);
}
