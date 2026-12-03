/**
 * Presentation helpers for the web UI: card faces and fight damage previews.
 *
 * No game rules live here: every number shown is read back from the game
 * logic module (`src/game`).
 */

import {
  canFightWithWeapon,
  cardKind,
  cardValue,
  type Card,
  type CardKind,
  type Player,
  type Suit,
  type Weapon,
} from '../../game/index.js';

/** The suit symbol shown on a card. */
export const SUIT_SYMBOLS: Record<Suit, string> = {
  diamonds: '♦',
  hearts: '♥',
  spades: '♠',
  clubs: '♣',
};

/** The kind line shown under a card's face. */
export const KIND_LABELS: Record<CardKind, string> = {
  weapon: 'weapon',
  potion: 'potion',
  monster: 'monster',
};

const RANK_LETTERS: Readonly<Record<number, string>> = {
  11: 'J',
  12: 'Q',
  13: 'K',
  14: 'A',
};

/** Faces show their letter (J, Q, K, A); plain numbers show as themselves. */
export function rankLetter(rank: number): string {
  return RANK_LETTERS[rank] ?? String(rank);
}

export function suitSymbol(card: Card): string {
  return SUIT_SYMBOLS[card.suit];
}

/** A card's face as it appears on its button, e.g. "♠ 9" or "♦ K". */
export function cardFace(card: Card): string {
  return `${suitSymbol(card)} ${rankLetter(card.rank)}`;
}

/** What the card does when engaged, as shown under its face. */
export function cardEffect(card: Card): string {
  switch (cardKind(card)) {
    case 'weapon':
      return `blocks ${cardValue(card)}`;
    case 'potion':
      return `heals ${cardValue(card)}`;
    case 'monster':
      return `${cardValue(card)} dmg`;
  }
}

export interface FightPreview {
  /** Damage taken when the monster is fought without a weapon. */
  readonly withoutWeapon: number;
  /** Damage taken when it is fought with the equipped weapon, when it can be used. */
  readonly withWeapon?: number;
}

/** The damage previews shown on the fight sheet, read from the player's weapon. */
export function previewFight(player: Player, monster: Card): FightPreview {
  const withoutWeapon = cardValue(monster);
  const equipped = player.weapon;
  if (equipped === undefined || !canFightWithWeapon(equipped, monster)) {
    return { withoutWeapon };
  }
  return {
    withoutWeapon,
    withWeapon: Math.max(0, cardValue(monster) - cardValue(equipped.card)),
  };
}

/**
 * The weapon line of the status bar: its face, then the monsters hanging on
 * it, heaviest first, so the weakest reads off the last one. A fresh weapon
 * has nothing hanging, so it says none.
 */
export function weaponStatus(equipped: Weapon | undefined): string {
  if (equipped === undefined) {
    return 'no weapon';
  }
  const note =
    equipped.attached.length === 0
      ? ''
      : ` (${[...equipped.attached]
          .sort((left, right) => cardValue(right) - cardValue(left))
          .map((card) => cardFace(card))
          .join(', ')})`;
  return `${cardFace(equipped.card)}${note}`;
}
