#include "deck.h"
#include "cards.h"
#include "rng.h"

uint8_t build_deck(uint8_t *out) {
    uint8_t n = 0;
    uint8_t s, r;
    for (s = 0; s <= 3; s++) {
        for (r = 2; r <= 14; r++) {
            /* Red cards ranked 11+ (J, Q, K, A) are removed. */
            int is_red = (s == SUIT_HEARTS || s == SUIT_DIAMONDS);
            if (is_red && r >= 11) {
                continue;
            }
            out[n++] = card_make((suit_t)s, r);
        }
    }
    return n;
}

void shuffle_deck(uint8_t *deck, uint8_t length, uint32_t *rng) {
    uint8_t i;
    for (i = length; i-- > 0;) {
        if (i == 0) {
            break;
        }
        uint8_t j = (uint8_t)(rng_next(rng) % (i + 1u));
        uint8_t swap = deck[i];
        deck[i] = deck[j];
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
            sum += card_rank(deck[i]);
        }
    }
    return sum;
}
