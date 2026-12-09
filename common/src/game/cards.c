#include "cards.h"

uint8_t card_make(suit_t suit, uint8_t rank) {
    return (uint8_t)(((uint8_t)suit << 6) | (rank - 2u));
}

suit_t card_suit(uint8_t card) {
    return (suit_t)(card >> 6);
}

uint8_t card_rank(uint8_t card) {
    return (uint8_t)((card & 0x0Fu) + 2u);
}

int is_same_card(uint8_t left, uint8_t right) {
    return left == right;
}

int is_potion(uint8_t card) {
    return card_suit(card) == SUIT_HEARTS;
}

int is_weapon(uint8_t card) {
    return card_suit(card) == SUIT_DIAMONDS;
}

int is_monster(uint8_t card) {
    suit_t s = card_suit(card);
    return s == SUIT_SPADES || s == SUIT_CLUBS;
}

int is_removed(uint8_t card) {
    suit_t s = card_suit(card);
    int is_red = (s == SUIT_HEARTS || s == SUIT_DIAMONDS);
    return is_red && card_rank(card) >= FACE_RANK;
}

uint8_t card_value(uint8_t card) {
    return card_rank(card);
}
