import { describe, expect, it } from 'vitest';
import { buildScoundrelDeck, type Card } from '../src/game/cards';
import { canDraw, createRandom, draw, putBottom, shuffle } from '../src/game/deck';

const card = (rank: number): Card => ({ suit: 'spades', rank });

describe('createRandom', () => {
  it('produces the same sequence for the same seed', () => {
    const random = createRandom(42);
    expect([random(), random(), random()]).toEqual([
      0.2523451882880181, 0.1106030996888876, 0.8605776319745928,
    ]);
    const again = createRandom(42);
    expect([again(), again(), again()]).toEqual([
      0.2523451882880181, 0.1106030996888876, 0.8605776319745928,
    ]);
  });

  it('produces different sequences for different seeds', () => {
    expect(createRandom(1)()).not.toBe(createRandom(2)());
  });

  it('stays within [0, 1)', () => {
    const random = createRandom(7);
    for (let index = 0; index < 100; index++) {
      const value = random();
      expect(value).toBeGreaterThanOrEqual(0);
      expect(value).toBeLessThan(1);
    }
  });
});

describe('shuffle', () => {
  const cards = [card(0), card(1), card(2), card(3)];

  it('swaps from the last card down to the second card', () => {
    expect(shuffle(cards, () => 0.5)).toEqual([card(0), card(3), card(1), card(2)]);
  });

  it('keeps every card', () => {
    const deck = buildScoundrelDeck();
    const shuffled = shuffle(deck, createRandom(42));
    expect(shuffled).toHaveLength(deck.length);
    for (const card of deck) {
      expect(shuffled).toContainEqual(card);
    }
  });

  it('is deterministic for a given seed', () => {
    const deck = buildScoundrelDeck();
    expect(shuffle(deck, createRandom(42))).toEqual(shuffle(deck, createRandom(42)));
    expect(shuffle(deck, createRandom(42))).not.toEqual(shuffle(deck, createRandom(1)));
  });

  it('shuffles the scoundrel deck to a known order', () => {
    const first = shuffle(buildScoundrelDeck(), createRandom(42))
      .slice(0, 10)
      .map(({ suit, rank }) => `${rank}_${suit}`);
    expect(first).toEqual([
      '6_spades',
      '6_diamonds',
      '2_diamonds',
      '4_hearts',
      '5_diamonds',
      '10_spades',
      '5_hearts',
      '10_hearts',
      '7_clubs',
      '7_hearts',
    ]);
  });

  it('swaps each card with itself when random always returns just under one', () => {
    const deck = buildScoundrelDeck();
    expect(shuffle(deck, () => 0.9999999)).toEqual(deck);
  });
});

describe('draw', () => {
  const deck = [card(1), card(2), card(3), card(4), card(5)];

  it('takes cards from the top of the deck', () => {
    expect(draw(deck, 3)).toEqual({
      drawn: [card(1), card(2), card(3)],
      remaining: [card(4), card(5)],
    });
  });

  it('draws the whole deck when asked for everything', () => {
    expect(draw(deck, 5)).toEqual({ drawn: deck, remaining: [] });
  });

  it('draws nothing when asked for nothing', () => {
    expect(draw(deck, 0)).toEqual({ drawn: [], remaining: deck });
  });
});

describe('canDraw', () => {
  const deck = [card(1), card(2), card(3)];

  it('allows drawing up to the size of the deck', () => {
    expect(canDraw(deck, 3)).toBe(true);
    expect(canDraw(deck, 4)).toBe(false);
    expect(canDraw(deck, 0)).toBe(true);
  });

  it('reports an empty deck as unable to draw', () => {
    expect(canDraw([], 1)).toBe(false);
  });
});

describe('putBottom', () => {
  const deck = [card(1), card(2)];

  it('places cards at the bottom, keeping their order', () => {
    expect(putBottom(deck, [card(3), card(4)])).toEqual([card(1), card(2), card(3), card(4)]);
  });

  it('fills an empty deck', () => {
    expect(putBottom([], [card(1)])).toEqual([card(1)]);
  });

  it('places nothing when there are no cards to place', () => {
    expect(putBottom(deck, [])).toEqual(deck);
  });
});
