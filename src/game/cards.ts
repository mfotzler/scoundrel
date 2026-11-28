/**
 * Cards: the Scoundrel deck, card kinds, and card values.
 */

export type Suit = 'diamonds' | 'hearts' | 'spades' | 'clubs';

/** Diamonds are weapons, hearts are potions, spades and clubs are monsters. */
export type CardKind = 'weapon' | 'potion' | 'monster';

export interface Card {
  readonly suit: Suit;
  /** 2-14, where 11=jack, 12=queen, 13=king, 14=ace. */
  readonly rank: number;
}

export const SUITS: readonly Suit[] = ['clubs', 'diamonds', 'hearts', 'spades'];
export const MIN_RANK = 2;
export const MAX_RANK = 14;
/** Ranks jack and above are face cards. */
export const FACE_RANK = 11;

export function cardKind(card: Card): CardKind {
  switch (card.suit) {
    case 'diamonds':
      return 'weapon';
    case 'hearts':
      return 'potion';
    case 'spades':
    case 'clubs':
      return 'monster';
  }
}

/** Damage dealt (monsters) or strength/mitigation and healing (weapons and potions). */
export function cardValue(card: Card): number {
  return card.rank;
}

const FACE_LABELS: Readonly<Record<number, string>> = {
  [FACE_RANK]: 'jack',
  [12]: 'queen',
  [13]: 'king',
  [MAX_RANK]: 'ace',
};

export function rankLabel(rank: number): string {
  return FACE_LABELS[rank] ?? `${rank}`;
}

export function formatCard(card: Card): string {
  return `${rankLabel(card.rank)} of ${card.suit}`;
}

export function isSameCard(left: Card, right: Card): boolean {
  return left.suit === right.suit && left.rank === right.rank;
}

export function buildDeck(): Card[] {
  const cards: Card[] = [];
  for (const suit of SUITS) {
    for (let rank = MIN_RANK; rank <= MAX_RANK; rank++) {
      cards.push({ suit, rank });
    }
  }
  return cards;
}

/**
 * Red face cards (jack, queen, king of diamonds and hearts) are removed,
 * as are the ace of diamonds and the ace of hearts. Those are exactly the
 * red cards ranked jack or higher, so one check covers both rules.
 */
export function isRemoved(card: Card): boolean {
  const isRed = card.suit === 'diamonds' || card.suit === 'hearts';
  return isRed && card.rank >= FACE_RANK;
}

export function buildScoundrelDeck(): Card[] {
  return buildDeck().filter((card) => !isRemoved(card));
}
