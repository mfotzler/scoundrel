/* Cards: the Scoundrel deck, what a card is, and what it is worth.
 *
 * Mirrors src/game/cards.ts. Ranks are 2 to 14, where 11 to 14 are jack, queen, king and ace. The
 * suits map to game concepts: hearts = potions, diamonds = weapons, spades and clubs = monsters.
 */
#ifndef SCOUNDREL_CARDS_H
#define SCOUNDREL_CARDS_H

#include <stdint.h>

/* Suits map to game concepts: hearts = potions, diamonds = weapons,
 * spades and clubs = monsters. */
typedef enum { SUIT_HEARTS = 0, SUIT_DIAMONDS = 1, SUIT_SPADES = 2, SUIT_CLUBS = 3 } suit_t;

#define MIN_RANK 2
#define MAX_RANK 14
/** Ranks jack and above are face cards. */
#define FACE_RANK 11
/** The Scoundrel deck: the 52 card deck without every red card ranked jack or higher. */
#define DECK_SIZE 44

/* A card packed into one byte: bits 7-6 = suit, bits 3-0 = rank - 2.
 * Ranks run 2..14 (Jack 11, Queen 12, King 13, Ace 14).
 *
 * It is a byte because the deck is the biggest thing in the rules and the 65816 is a byte machine:
 * the 44 cards of the deck are 44 bytes here and 176 as a struct of two fields, and the cartridge
 * compiler addresses a function's stack through 8 bit displacements. The shared scenarios spell a
 * card as two nibbles of their own (suit index, then rank), and fixtures.c translates, so the rules
 * keep the cheap packing and the scenarios keep theirs.
 *
 * CARD_NONE is the sentinel for "nothing here", and it is deliberately no card of the deck: it
 * decodes as a suit and a rank of 15, which the deck never deals. Anything holding it has to test
 * for it before handing the byte to a predicate, because is_monster(CARD_NONE) is true. */
#define CARD_NONE 0xFFu

uint8_t card_make(suit_t suit, uint8_t rank);
suit_t card_suit(uint8_t card);
uint8_t card_rank(uint8_t card);

/** Two cards are the same card when they are the same byte, which is the only identity one has. */
int is_same_card(uint8_t left, uint8_t right);

int is_potion(uint8_t card);
int is_weapon(uint8_t card);
int is_monster(uint8_t card);

/** A card of the 52 card deck this deck does not deal: a red card ranked jack or higher. */
int is_removed(uint8_t card);

/** Damage dealt by a monster, healing from a potion, the damage a weapon absorbs, and the value a
 * monster left in the deck counts against the player. It is the rank of the card, for every kind. */
uint8_t card_value(uint8_t card);

#endif
