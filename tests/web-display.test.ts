import { describe, expect, it } from 'vitest';
import {
  cardEffect,
  cardFace,
  previewFight,
  rankLetter,
  weaponStatus,
} from '../src/ui/web/display';
import type { Card } from '../src/game/cards';
import type { Weapon } from '../src/game/player';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const weapon = (rank: number, attached: Card[] = []): Weapon => ({
  card: card('diamonds', rank),
  attached,
});
const playerAt = (equipped?: Weapon): { health: number; weapon?: Weapon } => ({
  health: 20,
  ...(equipped ? { weapon: equipped } : {}),
});

describe('card faces', () => {
  it('shows numbered cards by their suit symbol and number', () => {
    expect(cardFace(card('spades', 9))).toBe('♠ 9');
    expect(cardFace(card('clubs', 2))).toBe('♣ 2');
  });

  it('shows face cards by their letter', () => {
    expect(rankLetter(11)).toBe('J');
    expect(rankLetter(12)).toBe('Q');
    expect(rankLetter(13)).toBe('K');
    expect(rankLetter(14)).toBe('A');
    expect(cardFace(card('diamonds', 14))).toBe('♦ A');
  });

  it('names what engaging the card does', () => {
    expect(cardEffect(card('diamonds', 6))).toBe('blocks 6');
    expect(cardEffect(card('hearts', 3))).toBe('heals 3');
    expect(cardEffect(card('clubs', 12))).toBe('12 dmg');
  });
});

describe('fight previews', () => {
  it('previews the full damage when no weapon is equipped', () => {
    expect(previewFight(playerAt(), card('spades', 9))).toEqual({ withoutWeapon: 9 });
  });

  it('previews the reduced damage when the weapon can be used', () => {
    expect(previewFight(playerAt(weapon(6)), card('spades', 9))).toEqual({
      withoutWeapon: 9,
      withWeapon: 3,
    });
  });

  it('never previews negative damage', () => {
    expect(previewFight(playerAt(weapon(10)), card('clubs', 2))).toEqual({
      withoutWeapon: 2,
      withWeapon: 0,
    });
  });

  it('offers no weapon option once monsters were attached to it', () => {
    const deteriorated = weapon(6, [card('clubs', 7)]);
    expect(previewFight(playerAt(deteriorated), card('spades', 8))).toEqual({
      withoutWeapon: 8,
    });
  });

  it('still offers the weapon against a weaker attached monster', () => {
    const deteriorated = weapon(6, [card('clubs', 7)]);
    expect(previewFight(playerAt(deteriorated), card('spades', 5))).toEqual({
      withoutWeapon: 5,
      withWeapon: 0,
    });
  });
});

describe('weapon status', () => {
  it('says there is no weapon when none is equipped', () => {
    expect(weaponStatus(undefined)).toBe('no weapon');
  });

  it('shows a fresh weapon with nothing hanging on it', () => {
    expect(weaponStatus(weapon(9))).toBe('♦ 9');
    expect(weaponStatus(weapon(13))).toBe('♦ K');
  });

  it('shows the monsters attached to it, heaviest first', () => {
    const worn = weapon(9, [card('clubs', 5), card('spades', 3), card('clubs', 6)]);
    expect(weaponStatus(worn)).toBe('♦ 9 (♣ 6, ♣ 5, ♠ 3)');
  });

  it('sorts by value wherever the monsters hang', () => {
    const worn = weapon(10, [card('spades', 11), card('clubs', 4), card('spades', 8)]);
    expect(weaponStatus(worn)).toBe('♦ 10 (♠ J, ♠ 8, ♣ 4)');
  });

  it('shows face monsters by their letter', () => {
    const worn = weapon(8, [card('spades', 11), card('clubs', 12)]);
    expect(weaponStatus(worn)).toBe('♦ 8 (♣ Q, ♠ J)');
  });
});
