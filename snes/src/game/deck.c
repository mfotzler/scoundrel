#include "deck.h"
#include "cards.h"
#include "rng.h"

uint8_t build_deck(uint8_t *out) {
    uint8_t n = 0;
    uint8_t s, r;
    for (s = 0; s <= SUIT_CLUBS; s++) {
        for (r = MIN_RANK; r <= MAX_RANK; r++) {
            /* Red cards ranked jack and up are removed. */
            if (is_removed(card_make((suit_t)s, r))) {
                continue;
            }
            out[n++] = card_make((suit_t)s, r);
        }
    }
    return n;
}

/* Fisher-Yates, bottom card down: one draw from the register per card, and a card may stay where
   it is (a shuffle that never leaves one at home is a cycle, not a shuffle). */
void shuffle_deck(uint8_t *deck, uint8_t length, uint32_t *rng) {
    uint8_t i;
    for (i = length; i > 1; i--) {
        uint8_t j = (uint8_t)(rng_next(rng) % i); /* 0 <= j < i */
        uint8_t swap = deck[i - 1];
        deck[i - 1] = deck[j];
        deck[j] = swap;
    }
}

void draw_cards(const uint8_t *deck, uint8_t count, uint8_t *out) {
    uint8_t i;
    for (i = 0; i < count; i++) {
        out[i] = deck[i];
    }
}

void to_bottom(uint8_t *deck, uint8_t *length, const uint8_t *cards, uint8_t count) {
    uint8_t i;
    for (i = 0; i < count; i++) {
        deck[*length + i] = cards[i];
    }
    *length = (uint8_t)(*length + count);
}

int16_t monster_sum(const uint8_t *deck, uint8_t length) {
    int16_t sum = 0;
    uint8_t i;
    for (i = 0; i < length; i++) {
        if (is_monster(deck[i])) {
            sum += (int16_t)card_value(deck[i]);
        }
    }
    return sum;
}
