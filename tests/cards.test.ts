import { describe, expect, it } from 'vitest';
import {
  buildDeck,
  buildScoundrelDeck,
  cardKind,
  cardValue,
  formatCard,
  isRemoved,
  isSameCard,
  rankLabel,
  type Card,
} from '../src/game/cards';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });

describe('deck construction', () => {
  it('builds the standard 52 card deck', () => {
    expect(buildDeck()).toHaveLength(52);
  });

  it('removes every red card ranked jack or higher', () => {
    const removed = buildDeck().filter(isRemoved);
    expect(removed).toHaveLength(8);
    expect(removed.map(formatCard).sort()).toEqual([
      'ace of diamonds',
      'ace of hearts',
      'jack of diamonds',
      'jack of hearts',
      'king of diamonds',
      'king of hearts',
      'queen of diamonds',
      'queen of hearts',
    ]);
  });

  it('keeps the black face cards and the ace of each black suit', () => {
    const deck = buildScoundrelDeck();
    for (const suit of ['clubs', 'spades'] as const) {
      for (const rank of [11, 12, 13, 14]) {
        expect(deck).toContainEqual(card(suit, rank));
      }
    }
  });

  it('removes exactly 8 cards from the 52 card deck', () => {
    expect(buildScoundrelDeck()).toHaveLength(44);
  });

  it('keeps every red card ranked 2 through 10', () => {
    const deck = buildScoundrelDeck();
    for (const suit of ['diamonds', 'hearts'] as const) {
      for (let rank = 2; rank <= 10; rank++) {
        expect(deck).toContainEqual(card(suit, rank));
      }
    }
  });
});

describe('card kinds', () => {
  it('treats diamonds as weapons', () => {
    expect(cardKind(card('diamonds', 10))).toBe('weapon');
  });

  it('treats hearts as potions', () => {
    expect(cardKind(card('hearts', 7))).toBe('potion');
  });

  it('treats spades and clubs as monsters', () => {
    expect(cardKind(card('spades', 2))).toBe('monster');
    expect(cardKind(card('clubs', 14))).toBe('monster');
  });
});

describe('card values', () => {
  it('values numbered cards at their number', () => {
    expect(cardValue(card('clubs', 2))).toBe(2);
    expect(cardValue(card('spades', 10))).toBe(10);
  });

  it('values jack at 11, queen at 12, king at 13 and ace at 14', () => {
    expect(cardValue(card('spades', 11))).toBe(11);
    expect(cardValue(card('spades', 12))).toBe(12);
    expect(cardValue(card('clubs', 13))).toBe(13);
    expect(cardValue(card('clubs', 14))).toBe(14);
  });

  it('labels the face cards by name', () => {
    expect(rankLabel(2)).toBe('2');
    expect(rankLabel(10)).toBe('10');
    expect(rankLabel(11)).toBe('jack');
    expect(rankLabel(12)).toBe('queen');
    expect(rankLabel(13)).toBe('king');
    expect(rankLabel(14)).toBe('ace');
  });

  it('formats a card for display', () => {
    expect(formatCard(card('spades', 14))).toBe('ace of spades');
    expect(formatCard(card('diamonds', 2))).toBe('2 of diamonds');
  });
});

describe('card identity', () => {
  it('compares cards by suit and rank', () => {
    expect(isSameCard(card('hearts', 3), card('hearts', 3))).toBe(true);
    expect(isSameCard(card('hearts', 3), card('diamonds', 3))).toBe(false);
    expect(isSameCard(card('hearts', 3), card('hearts', 4))).toBe(false);
  });
});
