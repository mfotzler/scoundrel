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

#include "rules.h"

typedef enum { SUIT_CLUBS = 0, SUIT_DIAMONDS, SUIT_HEARTS, SUIT_SPADES } Suit;
typedef enum { KIND_WEAPON, KIND_POTION, KIND_MONSTER } CardKind;

#define MIN_RANK 2
#define MAX_RANK 14
/** Ranks jack and above are face cards. */
#define FACE_RANK 11
/** The standard 52 card deck. */
#define FULL_DECK_SIZE 52
/** The Scoundrel deck: the 52 card deck without every red card ranked jack or higher. */
#define SCOUNDREL_DECK_SIZE 44
/** The most monsters a weapon can have attached to it: the monsters attached to a weapon are the
 * ones already fought with it, and each of them narrows the weapon to a monster of a lower rank
 * than every monster already on it, so a weapon carries at most one monster per rank. */
#define MAX_ATTACHED_MONSTERS (MAX_RANK - MIN_RANK + 1)

/** A card is one byte: the suit in the high nibble, the rank in the low one.
 *
 * It is a byte because the deck is the biggest thing in the rules and the 65816 is a byte machine.
 * The 44 cards of the deck are 44 bytes here and 176 as a struct of two fields, and the cartridge
 * compiler addresses the stack of a function with only 127 bytes of them, which is the measurement
 * TOOLCHAIN.md records. It is also the encoding the shared fixtures are written in, so a card is
 * spelled the same way in the rules, in the fixtures and on the screen.
 *
 * The zero byte is no card at all, which is how a slot that cannot be absent says empty. */
typedef uint8_t Card;
#define NO_CARD 0u

/* The two checks are the encoding's own: a rank needs four bits and a suit four more. */
SCOUNDREL_STATIC_ASSERT(a_rank_fits_in_four_bits, MAX_RANK < 16);
SCOUNDREL_STATIC_ASSERT(a_suit_fits_in_four_bits, SUIT_SPADES < 16);

/** The card of a suit and a rank, which is the two nibbles of a byte. */
Card card_of(Suit suit, uint8_t rank);
Suit card_suit(Card card);
uint8_t card_rank(Card card);

/** Two cards are the same card when they are the same byte, which is the only identity a card has. */
bool is_same_card(Card left, Card right);

CardKind card_kind(Card card);
/** Damage dealt by a monster, healing from a potion or the damage a weapon mitigates. */
uint8_t card_value(Card card);

bool is_removed(Card card);

/** Builds the standard 52 card deck, ordered clubs, diamonds, hearts, spades then ranks. */
size_t build_deck(Card out[FULL_DECK_SIZE]);
/** Builds the 44 card Scoundrel deck, in the same order as the full deck. */
size_t build_scoundrel_deck(Card out[SCOUNDREL_DECK_SIZE]);

/** Text is what the cartridge prints while the card tiles are not drawn yet: every rank and every
 * suit has a name, and the user interface prints those names. */
enum {
  CARD_TEXT_SIZE = 32,     /* room for "queen of diamonds" */
  CARD_RANK_TEXT_SIZE = 8, /* room for "queen" */
};

void rank_label(uint8_t rank, char out[CARD_RANK_TEXT_SIZE]);
void format_card(Card card, char out[CARD_TEXT_SIZE]);

#endif /* SCOUNDREL_CARDS_H */
