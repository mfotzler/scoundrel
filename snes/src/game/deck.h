/* Deck: the 44 card Scoundrel deck, shuffled, drawn from the top, refilled at the bottom.
 *
 * Mirrors src/game/deck.ts. The deck is a fixed size because the cartridge allocates nothing, so a
 * deck is an array and a length, top first, and every move copies into what the caller owns.
 */
#ifndef SCOUNDREL_DECK_H
#define SCOUNDREL_DECK_H

#include <stdint.h>
#include "cards.h"

/* Fills out[DECK_SIZE] with the built deck; returns DECK_SIZE. */
uint8_t build_deck(uint8_t *out);

/* Fisher-Yates shuffle in place. */
void shuffle_deck(uint8_t *deck, uint8_t length, uint32_t *rng);

/* Copies the top `count` cards of deck into out. */
void draw_cards(const uint8_t *deck, uint8_t count, uint8_t *out);

/* Appends cards to the bottom of a deck of *length cards (capacity DECK_SIZE). */
void to_bottom(uint8_t *deck, uint8_t *length, const uint8_t *cards, uint8_t count);

/* Sum of monster values in the deck (for scoring). */
int16_t monster_sum(const uint8_t *deck, uint8_t length);

#endif
