import { describe, expect, it } from 'vitest';
import type { Card } from '../src/game/cards';
import {
  INITIAL_HEALTH,
  MAX_HEALTH,
  canFightWithWeapon,
  createPlayer,
  drinkPotion,
  equipWeapon,
  fightMonster,
  isDead,
  type Weapon,
} from '../src/game/player';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const weapon = (rank: number, attached: Card[] = []): Weapon => ({
  card: card('diamonds', rank),
  attached,
});
const player = (health: number, equipped?: Weapon) => ({
  health,
  ...(equipped ? { weapon: equipped } : {}),
});

describe('createPlayer', () => {
  it('starts at full health with nothing equipped', () => {
    expect(createPlayer()).toEqual({ health: INITIAL_HEALTH });
  });

  it('starts at 20 health, the maximum', () => {
    expect(INITIAL_HEALTH).toBe(MAX_HEALTH);
  });
});

describe('equipWeapon', () => {
  it('hangs on to the new weapon with nothing attached to it', () => {
    expect(equipWeapon(createPlayer(), card('diamonds', 7))).toEqual({
      health: MAX_HEALTH,
      weapon: { card: card('diamonds', 7), attached: [] },
    });
  });

  it('discards the previous weapon along with the monsters attached to it', () => {
    const equipped = player(MAX_HEALTH, weapon(4, [card('clubs', 6)]));
    expect(equipWeapon(equipped, card('diamonds', 9)).weapon).toEqual({
      card: card('diamonds', 9),
      attached: [],
    });
  });
});

describe('canFightWithWeapon', () => {
  it('fights any monster with a fresh weapon', () => {
    expect(canFightWithWeapon(weapon(4), card('spades', 14))).toBe(true);
  });

  it('may not fight the monster it just fought, nor a higher one', () => {
    const used = weapon(4, [card('clubs', 6)]);
    expect(canFightWithWeapon(used, card('spades', 5))).toBe(true);
    expect(canFightWithWeapon(used, card('spades', 6))).toBe(false);
    expect(canFightWithWeapon(used, card('spades', 7))).toBe(false);
  });

  it('becomes less effective with every monster attached to it', () => {
    const used = weapon(4, [card('clubs', 6), card('spades', 5)]);
    expect(canFightWithWeapon(used, card('clubs', 4))).toBe(true);
    expect(canFightWithWeapon(used, card('clubs', 5))).toBe(false);
  });
});

describe('fightMonster', () => {
  it('takes the full damage without a weapon', () => {
    expect(fightMonster(createPlayer(), card('spades', 6), false).health).toBe(14);
  });

  it('takes the full damage when asked to use a weapon that is not equipped', () => {
    const fought = fightMonster(createPlayer(), card('spades', 6), true);
    expect(fought.health).toBe(14);
    expect(fought.weapon).toBeUndefined();
  });

  it('takes no damage from a monster weaker than the weapon', () => {
    const equipped = player(MAX_HEALTH, weapon(4));
    expect(fightMonster(equipped, card('spades', 2), true).health).toBe(MAX_HEALTH);
  });

  it('reduces the damage by the rank of the weapon used', () => {
    const equipped = player(MAX_HEALTH, weapon(2));
    const fought = fightMonster(equipped, card('clubs', 4), true);
    expect(fought.health).toBe(18);
    expect(fought.weapon).toEqual({ card: card('diamonds', 2), attached: [card('clubs', 4)] });
  });

  it('takes no damage beyond zero', () => {
    const equipped = player(MAX_HEALTH, weapon(10));
    expect(fightMonster(equipped, card('clubs', 4), true).health).toBe(MAX_HEALTH);
  });

  it('takes the full damage when the weapon cannot be used against the monster', () => {
    const equipped = player(MAX_HEALTH, weapon(4, [card('clubs', 6)]));
    const fought = fightMonster(equipped, card('spades', 7), true);
    expect(fought.health).toBe(13);
    expect(fought.weapon).toEqual({ card: card('diamonds', 4), attached: [card('clubs', 6)] });
  });

  it('does not attach the monster when fighting without the weapon', () => {
    const equipped = player(MAX_HEALTH, weapon(4));
    const fought = fightMonster(equipped, card('spades', 6), false);
    expect(fought.health).toBe(14);
    expect(fought.weapon).toEqual({ card: card('diamonds', 4), attached: [] });
  });

  it('attaches every monster fought with the weapon', () => {
    let fought = fightMonster(player(MAX_HEALTH, weapon(10)), card('spades', 5), true);
    fought = fightMonster(fought, card('clubs', 4), true);
    expect(fought.health).toBe(MAX_HEALTH);
    expect(fought.weapon).toEqual({
      card: card('diamonds', 10),
      attached: [card('spades', 5), card('clubs', 4)],
    });
  });

  it('floors health at 0', () => {
    expect(fightMonster(player(8), card('spades', 14), false).health).toBe(0);
  });
});

describe('drinkPotion', () => {
  it('restores health by the rank of the potion', () => {
    expect(drinkPotion(player(8), card('hearts', 7)).health).toBe(15);
  });

  it('cannot surpass 20 hit points', () => {
    expect(drinkPotion(player(18), card('hearts', 10)).health).toBe(MAX_HEALTH);
    expect(drinkPotion(player(MAX_HEALTH), card('hearts', 2)).health).toBe(MAX_HEALTH);
  });
});

describe('isDead', () => {
  it('treats 0 or less hit points as dead', () => {
    expect(isDead(player(0))).toBe(true);
    expect(isDead(player(1))).toBe(false);
  });
});
