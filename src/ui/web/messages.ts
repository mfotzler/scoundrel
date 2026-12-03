/**
 * Toast messages for the web UI: what an engaged card did, and how a game
 * ended. They are derived from how the game changed, never from guessed rules.
 */

import { cardKind, formatCard, gameStatus, score, type Card, type Game } from '../../game/index.js';

/** The line telling the player where the dungeon stands. */
export function statusMessage(game: Game): string {
  const messages: Record<string, string> = {
    playing: 'The game continues.',
    won: 'You beat the dungeon.',
    lost: 'You die in the dungeon.',
  };
  return messages[gameStatus(game)];
}

/** The final score line shown on the game over screen. */
export function scoreLine(game: Game): string {
  return `Score: ${score(game)}`;
}

/** What the potion did: the first one of a room heals, the next is only discarded. */
function potionMessages(before: Game, after: Game): string[] {
  if (before.potionDrunk) {
    return ['You already drank a potion in this room.'];
  }
  const restored = after.player.health - before.player.health;
  return [
    restored > 0
      ? `The potion restores ${restored} hit points.`
      : 'The potion restores no hit points.',
  ];
}

/** What equipping the weapon did: the old weapon goes with the monsters on it. */
function weaponMessages(before: Game, card: Card): string[] {
  const messages: string[] = [];
  const previous = before.player.weapon;
  if (previous) {
    messages.push(
      `Your ${formatCard(previous.card)} is discarded with ${previous.attached.length} attached monster card(s).`,
    );
  }
  messages.push(`You equip ${formatCard(card)}.`);
  return messages;
}

/** What the monster did: the damage it dealt, and the weapon it wore down. */
function monsterMessages(before: Game, after: Game, card: Card): string[] {
  const damage = before.player.health - after.player.health;
  const messages: string[] = [
    damage ? `You take ${damage} damage.` : 'The monster deals no damage.',
  ];
  const attached = after.player.weapon?.attached.length ?? 0;
  if (attached > (before.player.weapon?.attached.length ?? 0)) {
    messages.push(`${formatCard(card)} is now attached to your weapon.`);
  }
  return messages;
}

/** What the engaged card did, derived from how the game changed. */
export function engagementMessages(before: Game, after: Game, card: Card): string[] {
  const messages: string[] = [`Engaged ${formatCard(card)}.`];
  switch (cardKind(card)) {
    case 'potion':
      return [...messages, ...potionMessages(before, after)];
    case 'weapon':
      return [...messages, ...weaponMessages(before, card)];
    case 'monster':
      return [...messages, ...monsterMessages(before, after, card)];
  }
}
