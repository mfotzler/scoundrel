#ifndef SCOUNDREL_RNG_H
#define SCOUNDREL_RNG_H

#include <stdint.h>

/* xorshift32 — tiny, integer-only, injectable state for deterministic tests. */
uint32_t rng_next(uint32_t *state);

#endif
