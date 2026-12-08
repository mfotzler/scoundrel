#ifndef SCOUNDREL_CARDS_H
#define SCOUNDREL_CARDS_H

#include <stdint.h>

/* Suits map to game concepts: hearts = potions, diamonds = weapons,
 * spades and clubs = monsters. */
typedef enum { SUIT_HEARTS = 0, SUIT_DIAMONDS = 1, SUIT_SPADES = 2, SUIT_CLUBS = 3 } suit_t;

/* A card packed into one byte: bits 7-6 = suit, bits 3-0 = rank - 2.
 * Ranks run 2..14 (Jack 11, Queen 12, King 13, Ace 14). */
#define CARD_NONE 0xFFu

uint8_t card_make(suit_t suit, uint8_t rank);
suit_t card_suit(uint8_t card);
uint8_t card_rank(uint8_t card);
int is_potion(uint8_t card);
int is_weapon(uint8_t card);
int is_monster(uint8_t card);

#endif
