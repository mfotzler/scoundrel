/* Deck: a shuffled stack of cards, drawn from the top and refilled at the bottom.
 *
 * Mirrors src/game/deck.ts. The deck is a fixed size because the cartridge allocates nothing, so
 * a deck is a value: a struct with the cards and how many of them are still in play.
 */
#ifndef SCOUNDREL_DECK_H
#define SCOUNDREL_DECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cards.h"

/** The deck, with cards[0] the top and cards[length - 1] the bottom. */
typedef struct {
  Card cards[SCOUNDREL_DECK_SIZE];
  size_t length;
} Deck;

/** The random source: a 16 bit shift register, the only one the rules have.
 *
 * The register is a maximal length linear feedback shift register with the 16, 14, 13 and 11 taps
 * (0xB400), which cycles through every one of its 65535 non zero states. State zero has no way out
 * of it, so a zero seed is never used. Nothing here needs the 32 bit arithmetic, the multiply or
 * the divide of the 5A22: shifts and exclusive or are the whole generator. */
typedef struct {
  uint16_t state;
} Rng;

/** Seeds the register. The seed only has to be stable, since the fixtures share deck orders. */
Rng rng_of(uint16_t seed);
/** Steps the register and returns its state. The state is never zero, so neither is the value. */
uint16_t rng_next(Rng *rng);
/** An index below the bound, uniform over it, and no bigger than 255. */
uint8_t rng_below(Rng *rng, uint8_t bound);

/** The shuffled deck: the reduced deck, shuffled in place with the register. */
void build_shuffled_deck(Rng *rng, Deck *out);
/** Builds a deck out of cards, top first. The scenarios carry a deck order, and so do the tests. */
void deck_of(const Card cards[], size_t length, Deck *out);
/** Shuffles cards in place, bottom card down: one draw from the register per card. */
void deck_shuffle(Card cards[], size_t length, Rng *rng);

/** Whether the deck can still deal this many cards. The game is won when it cannot. */
bool deck_can_draw(Deck deck, size_t count);
/** Draws count cards from the top: they land in drawn, which has room for count cards, and
 * remaining keeps the rest in the same order. */
void deck_draw(Deck deck, size_t count, Card drawn[], Deck *remaining);
/** Puts cards at the bottom of the deck, keeping the order they were given in. Cards leave the
 * game when a room is completed, so the deck and the room never exceed the deck size together. */
void deck_put_bottom(Deck deck, const Card cards[], size_t count, Deck *out);

#endif /* SCOUNDREL_DECK_H */
