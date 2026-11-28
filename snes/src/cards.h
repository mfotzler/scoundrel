/* Cards: the Scoundrel deck, card kinds and card values.
 *
 * Mirrors src/game/cards.ts. Ranks are 2 to 14 where 11 to 14 are jack, queen, king and ace.
 * Diamonds are weapons, hearts are potions, spades and clubs are monsters.
 */
#ifndef SCOUNDREL_CARDS_H
#define SCOUNDREL_CARDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { SUIT_CLUBS = 0, SUIT_DIAMONDS, SUIT_HEARTS, SUIT_SPADES } Suit;
typedef enum { KIND_WEAPON, KIND_POTION, KIND_MONSTER } CardKind;

typedef struct {
  Suit suit;
  uint8_t rank;
} Card;

#define MIN_RANK 2
#define MAX_RANK 14
/** Ranks jack and above are face cards. */
#define FACE_RANK 11
/** The standard 52 card deck. */
#define FULL_DECK_SIZE 52
/** The Scoundrel deck: the 52 card deck without every red card ranked jack or higher. */
#define SCOUNDREL_DECK_SIZE 44
/** The largest number of monsters a single weapon can have attached to it. */
#define MAX_ATTACHED_MONSTERS 26

Card card_of(Suit suit, uint8_t rank);
bool is_same_card(Card left, Card right);

CardKind card_kind(Card card);
/** Damage dealt by a monster, healing from a potion or the damage a weapon mitigates. */
uint8_t card_value(Card card);

bool is_removed(Card card);

/** Builds the standard 52 card deck, ordered clubs, diamonds, hearts, spades then ranks. */
size_t build_deck(Card out[FULL_DECK_SIZE]);
/** Builds the 44 card Scoundrel deck, in the same order as the full deck. */
size_t build_scoundrel_deck(Card out[SCOUNDREL_DECK_SIZE]);

#ifdef SCOUNDREL_HOST
/* Only the host build and the tests need text or bytes: the cartridge shows cards as tiles. */
enum {
  CARD_TEXT_SIZE = 32,     /* room for "queen of diamonds" */
  CARD_RANK_TEXT_SIZE = 8, /* room for "queen" */
};

/* Ranks and suits pack into one byte for the shared fixtures, so the two implementations can read
 * the same deck. The rank needs four bits and the suit two, and both fit with room to spare. */
_Static_assert(MAX_RANK < 16, "ranks must fit in four bits");
_Static_assert(SUIT_SPADES < 16, "suits must fit in four bits");

void rank_label(uint8_t rank, char out[CARD_RANK_TEXT_SIZE]);
void format_card(Card card, char out[CARD_TEXT_SIZE]);

static inline uint8_t card_to_byte(Card card) {
  return (uint8_t)(((unsigned)card.suit << 4) | card.rank);
}
static inline Card card_from_byte(uint8_t byte) {
  return card_of((Suit)(byte >> 4), (uint8_t)(byte & 0x0Fu));
}
#endif

#endif /* SCOUNDREL_CARDS_H */
