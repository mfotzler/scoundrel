/**
 * Game: the dungeon rooms and the player together, including what engaging a
 * card does, when the game is won or lost, and the final score.
 */

import { cardKind, cardValue, formatCard, type Card } from './cards.js';
import { canDraw, type Deck, type Random } from './deck.js';
import {
  CARDS_DEALT_PER_ROOM,
  ENGAGEMENTS_PER_ROOM,
  avoidRoom as avoidDungeonRoom,
  canAvoidRoom as canAvoidDungeonRoom,
  canCompleteRoom as canCompleteDungeonRoom,
  canEngageCard as canEngageDungeonCard,
  completeRoom as completeDungeonRoom,
  createDungeon,
  createDungeonWithDeck,
  engageCard as engageDungeonCard,
  InvalidAction,
  type Dungeon,
} from './dungeon.js';
import {
  createPlayer,
  drinkPotion,
  equipWeapon,
  fightMonster,
  isDead,
  type Player,
} from './player.js';

export type GameStatus = 'playing' | 'won' | 'lost';

export interface Game {
  readonly dungeon: Dungeon;
  readonly player: Player;
  /** Only one potion is consumed per room; a second one is discarded instead. */
  readonly potionDrunk: boolean;
}

export interface FightOptions {
  /** Fight the monster with the equipped weapon, if it can be used against it. */
  readonly useWeapon: boolean;
}

export function createGame(random: Random): Game {
  return { dungeon: createDungeon(random), player: createPlayer(), potionDrunk: false };
}

/** Creates a game out of a deck in the order it deals its cards, so a shared scenario can name the
 * deck instead of a seed the two implementations cannot share. */
export function createGameWithDeck(deck: Deck): Game {
  return { dungeon: createDungeonWithDeck(deck), player: createPlayer(), potionDrunk: false };
}

/** The game is lost at 0 health, won when the deck cannot deal the next room. */
export function gameStatus(game: Game): GameStatus {
  if (isDead(game.player)) {
    return 'lost';
  }
  if (
    game.dungeon.engaged.length === ENGAGEMENTS_PER_ROOM &&
    !canDraw(game.dungeon.deck, CARDS_DEALT_PER_ROOM)
  ) {
    return 'won';
  }
  return 'playing';
}

/** The player may only act while the game is still being played. */
export function canAvoidRoom(game: Game): boolean {
  return gameStatus(game) === 'playing' && canAvoidDungeonRoom(game.dungeon);
}

export function canEngageCard(game: Game, card: Card): boolean {
  return gameStatus(game) === 'playing' && canEngageDungeonCard(game.dungeon, card);
}

export function canCompleteRoom(game: Game): boolean {
  return gameStatus(game) === 'playing' && canCompleteDungeonRoom(game.dungeon);
}

/**
 * Engages one of the room's cards and applies its effect: the first potion of
 * a room heals, weapons are equipped, monsters deal damage.
 */
export function engageCard(game: Game, card: Card, options: FightOptions): Game {
  if (!canEngageCard(game, card)) {
    throw new InvalidAction(`Cannot engage ${formatCard(card)}.`);
  }
  const dungeon = engageDungeonCard(game.dungeon, card);
  switch (cardKind(card)) {
    case 'potion':
      return {
        ...game,
        dungeon,
        player: game.potionDrunk ? game.player : drinkPotion(game.player, card),
        potionDrunk: true,
      };
    case 'weapon':
      return { ...game, dungeon, player: equipWeapon(game.player, card) };
    case 'monster':
      return { ...game, dungeon, player: fightMonster(game.player, card, options.useWeapon) };
  }
}

/** The engaged cards leave the game; a new room is dealt and the next potion is free. */
export function completeRoom(game: Game): Game {
  if (!canCompleteRoom(game)) {
    throw new InvalidAction('Cannot complete the room.');
  }
  return { ...game, dungeon: completeDungeonRoom(game.dungeon), potionDrunk: false };
}

/** Avoiding the room sends its cards to the bottom of the deck. */
export function avoidRoom(game: Game): Game {
  if (!canAvoidRoom(game)) {
    throw new InvalidAction('Cannot avoid the room.');
  }
  return { ...game, dungeon: avoidDungeonRoom(game.dungeon), potionDrunk: false };
}

/**
 * Score: winning pays the hit points left and forgives the deck's leftovers;
 * only a loss pays for the monsters still sitting in the dungeon deck.
 */
export function score(game: Game): number {
  const won = gameStatus(game) === 'won';
  const remainingMonsters = won
    ? 0
    : game.dungeon.deck
        .filter((card) => cardKind(card) === 'monster')
        .reduce((total, card) => total + cardValue(card), 0);
  return (won ? game.player.health : 0) - remainingMonsters;
}
