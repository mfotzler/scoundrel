/**
 * Player: health, the equipped weapon, and what engaging a card does to them.
 */

import { type Card } from './cards.js';

export const MAX_HEALTH = 20;
export const INITIAL_HEALTH = MAX_HEALTH;

export interface Weapon {
  readonly card: Card;
  /**
   * Monsters fought with this weapon. Each one narrows what the weapon can
   * still be used against, without changing the damage it mitigates.
   */
  readonly attached: readonly Card[];
}

export interface Player {
  readonly health: number;
  readonly weapon?: Weapon;
}

export function createPlayer(): Player {
  return { health: INITIAL_HEALTH };
}

/** Health is capped at 20 and floored at 0 (0 or less ends the game). */
const capHealth = (health: number): number => Math.max(0, Math.min(MAX_HEALTH, health));

/**
 * Equipping a new weapon discards the old one along with the monsters
 * attached to it.
 */
export function equipWeapon(player: Player, card: Card): Player {
  return { ...player, weapon: { card, attached: [] } };
}

/**
 * A weapon deteriorates with every monster fought with it: it may only be used
 * against monsters lower than every monster already attached to it.
 */
export function canFightWithWeapon(weapon: Weapon, monster: Card): boolean {
  return weapon.attached.every((attached) => monster.rank < attached.rank);
}

/**
 * Fights a monster. Using the weapon reduces the damage by the weapon's rank
 * and attaches the monster to it. A weapon that cannot be used against the
 * monster means the player takes the full damage.
 */
export function fightMonster(player: Player, monster: Card, useWeapon: boolean): Player {
  const equipped = player.weapon;
  const used =
    equipped !== undefined && useWeapon && canFightWithWeapon(equipped, monster)
      ? equipped
      : undefined;
  const damage = used ? Math.max(0, monster.rank - used.card.rank) : monster.rank;
  return {
    ...player,
    health: capHealth(player.health - damage),
    weapon: used ? { card: used.card, attached: [...used.attached, monster] } : player.weapon,
  };
}

/** A potion restores health up to the cap. */
export function drinkPotion(player: Player, potion: Card): Player {
  return { ...player, health: capHealth(player.health + potion.rank) };
}

/** Reaching 0 health ends the game. */
export function isDead(player: Player): boolean {
  return player.health <= 0;
}
