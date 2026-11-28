/**
 * Deck: a shuffled stack of cards drawn from the top and refilled at the bottom.
 */

import type { Card } from './cards.js';

/** `cards[0]` is the top of the deck, `cards[cards.length - 1]` the bottom. */
export type Deck = readonly Card[];

/** Returns a number in [0, 1). */
export type Random = () => number;

/**
 * A deterministic pseudo random generator (a linear congruential generator),
 * so shuffles are reproducible in tests without exposing internals.
 */
export function createRandom(seed: number): Random {
  let state = seed >>> 0;
  return () => {
    state = (state * 1664525 + 1013904281) >>> 0;
    return state / 4294967296;
  };
}

/** In-place Fisher-Yates over a copy of `cards`. */
export function shuffle(cards: readonly Card[], random: Random): Card[] {
  const result = [...cards];
  // Stryker disable next-line EqualityOperator -- index 0 can only be swapped with itself
  for (let index = result.length - 1; index > 0; index--) {
    const swapWith = Math.floor(random() * (index + 1));
    const card = result[index];
    result[index] = result[swapWith];
    result[swapWith] = card;
  }
  return result;
}

export function canDraw(deck: Deck, count: number): boolean {
  return deck.length >= count;
}

/** Draws `count` cards from the top of the deck. */
export function draw(deck: Deck, count: number): { drawn: Card[]; remaining: Deck } {
  return { drawn: [...deck.slice(0, count)], remaining: deck.slice(count) };
}

/** Places cards at the bottom of the deck, keeping the order they were given in. */
export function putBottom(deck: Deck, cards: readonly Card[]): Card[] {
  return [...deck, ...cards];
}
