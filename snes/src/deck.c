#include "deck.h"

#include "rules.h"

/* The taps of the shift register: 16, 14, 13 and 11. A maximal length register, so its state
 * cycles through every one of the 65535 non zero values before it repeats. */
#define LFSR_TAPS 0xB400u
/** Zero has no way out of the register, so a zero seed stands in for one of its own states. */
#define LFSR_SEED_ZERO 0x008Du

SCOUNDREL_STATIC_ASSERT(deck_size_fits_in_a_byte, SCOUNDREL_DECK_SIZE < 256);

Rng rng_of(uint16_t seed) {
  Rng rng;
  rng.state = seed == 0 ? LFSR_SEED_ZERO : seed;
  return rng;
}

uint16_t rng_next(Rng *rng) {
  uint16_t feedback = rng->state & 1u;
  rng->state >>= 1;
  if (feedback) {
    rng->state ^= LFSR_TAPS;
  }
  return rng->state;
}

/** Each draw spends this many steps of the register, the last of them the one the byte is taken
 * from. Two things have to be true of that number, and both are measured rather than assumed:
 *
 * Consecutive bytes of a shift register are shifted copies of one another, so a shuffle that takes
 * one byte per draw is a shuffle of correlated draws. Over 8000 deals, one byte per draw leaves
 * every seat between 0% and 235% of its average, and no number here below about seven fixes that.
 *
 * It also has to be coprime with the register's period of 65535, because an advance sharing a
 * factor with it samples only part of the sequence: 9 steps spreads the index by 14%, 10 steps by
 * 24%, 15 steps by 62%, while 13 steps, which shares nothing, spreads it by 3%. The uniformity
 * test is what catches a future edit to this constant getting that wrong. */
#define RNG_STEPS_PER_DRAW 13u

uint8_t rng_below(Rng *rng, uint8_t bound) {
  /* The largest multiple of the bound that a raw byte can hold: at or past it some residues would
   * get one more raw value than the others, so those draws are rejected. Reducing what is left by
   * repeated subtraction is uniform, needs no divide, and costs a handful of steps. */
  uint16_t limit = bound;
  while ((unsigned)limit + (unsigned)bound <= 255u) {
    limit = (uint16_t)(limit + bound);
  }

  uint8_t raw = 0;
  unsigned spent;
  do {
    for (spent = 1u; spent < RNG_STEPS_PER_DRAW; spent++) {
      (void) rng_next(rng);
    }
    raw = (uint8_t) rng_next(rng);
  } while (raw >= limit);

  while (raw >= bound) {
    raw = (uint8_t)(raw - bound);
  }
  return raw;
}

void deck_shuffle(Card cards[], size_t length, Rng *rng) {
  /* In place Fisher-Yates from the bottom card down: one step of the register per card, and the
   * card at the top can only be swapped with itself once the index reaches zero. */
  size_t index;
  for (index = length - 1; index > 0; index--) {
    uint8_t swap_with = rng_below(rng, (uint8_t)(index + 1));
    Card card = cards[index];
    cards[index] = cards[swap_with];
    cards[swap_with] = card;
  }
}

Deck build_shuffled_deck(Rng *rng) {
  Deck deck;
  deck.length = build_scoundrel_deck(deck.cards);
  deck_shuffle(deck.cards, deck.length, rng);
  return deck;
}

Deck deck_of(const Card cards[], size_t length) {
  Deck deck;
  size_t index;
  for (index = 0; index < length; index++) {
    deck.cards[index] = cards[index];
  }
  deck.length = length;
  return deck;
}

bool deck_can_draw(Deck deck, size_t count) { return deck.length >= count; }

Deck deck_draw(Deck deck, size_t count, Card out[]) {
  /* A count over the cards that are left draws what there is, which is what the rules ask for when
   * the deck cannot deal another room. */
  size_t drawn = count < deck.length ? count : deck.length;
  size_t index;
  for (index = 0; index < drawn; index++) {
    out[index] = deck.cards[index];
  }

  Deck remaining;
  remaining.length = deck.length - drawn;
  for (index = 0; index < remaining.length; index++) {
    remaining.cards[index] = deck.cards[drawn + index];
  }
  return remaining;
}

Deck deck_put_bottom(Deck deck, const Card cards[], size_t count) {
  Deck bottom = deck;
  size_t index;
  for (index = 0; index < count; index++) {
    bottom.cards[deck.length + index] = cards[index];
  }
  bottom.length = deck.length + count;
  return bottom;
}
