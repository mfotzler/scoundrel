#ifndef SCOUNDREL_DECK_H
#define SCOUNDREL_DECK_H

#include <stdint.h>

/* Scoundrel deck: 52 cards minus red face cards and red aces = 44. */
#define DECK_SIZE 44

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
