/**
 * Game logic module: pure, side-effect-free Scoundrel rules. No UI dependencies.
 */

export {
  cardKind,
  cardValue,
  formatCard,
  rankLabel,
  type Card,
  type CardKind,
  type Suit,
} from './cards.js';
export { createRandom, type Random } from './deck.js';
export {
  InvalidAction,
  CARDS_DEALT_PER_ROOM,
  ENGAGEMENTS_PER_ROOM,
  type Dungeon,
} from './dungeon.js';
export {
  INITIAL_HEALTH,
  MAX_HEALTH,
  canFightWithWeapon,
  isDead,
  type Player,
  type Weapon,
} from './player.js';
export {
  avoidRoom,
  canAvoidRoom,
  canCompleteRoom,
  canEngageCard,
  completeRoom,
  createGame,
  createGameWithDeck,
  engageCard,
  gameStatus,
  score,
  type FightOptions,
  type Game,
  type GameStatus,
} from './game.js';
