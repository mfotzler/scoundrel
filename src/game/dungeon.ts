/**
 * Dungeon rooms: dealing a room of 4 cards, avoiding a room, and completing
 * a room by engaging 3 of its 4 cards.
 *
 * Card effects (healing, equipping, damage) are out of scope here; engaging a
 * card only records that it was engaged.
 */

import { buildScoundrelDeck, formatCard, isSameCard, type Card } from './cards.js';
import { canDraw, draw, putBottom, shuffle, type Deck, type Random } from './deck.js';

export const ROOM_SIZE = 4;
/** Engaging this many of the room's cards completes the room. */
export const ENGAGEMENTS_PER_ROOM = 3;
/** A completed room keeps its last card, so only this many cards are dealt anew. */
export const CARDS_DEALT_PER_ROOM = ROOM_SIZE - 1;

export interface Dungeon {
  readonly deck: readonly Card[];
  /** The cards of the room in play, minus those already engaged. */
  readonly room: readonly Card[];
  /** Room cards engaged so far, in the order they were engaged. */
  readonly engaged: readonly Card[];
  readonly lastRoomAvoided: boolean;
}

/** Thrown when an action is not allowed in the current state of the dungeon. */
export class InvalidAction extends Error {}

/** Deals the room of 4 cards from the top of a deck that is already in the order it deals them. */
export function createDungeonWithDeck(deck: Deck): Dungeon {
  const { drawn, remaining } = draw(deck, ROOM_SIZE);
  return { deck: remaining, room: drawn, engaged: [], lastRoomAvoided: false };
}

export function createDungeon(random: Random): Dungeon {
  return createDungeonWithDeck(shuffle(buildScoundrelDeck(), random));
}

/** The player may not avoid two rooms in a row, nor a room they already engaged a card of. */
export function canAvoidRoom(dungeon: Dungeon): boolean {
  return !dungeon.lastRoomAvoided && dungeon.engaged.length === 0;
}

/** Avoids the room: its cards go to the bottom of the deck and a new room is dealt. */
export function avoidRoom(dungeon: Dungeon): Dungeon {
  if (!canAvoidRoom(dungeon)) {
    throw new InvalidAction(
      dungeon.engaged.length > 0
        ? 'You may not avoid a room after engaging one of its cards.'
        : 'You may not avoid a room after avoiding one.',
    );
  }
  const { drawn, remaining } = draw(putBottom(dungeon.deck, dungeon.room), ROOM_SIZE);
  return { deck: remaining, room: drawn, engaged: [], lastRoomAvoided: true };
}

export function canEngageCard(dungeon: Dungeon, card: Card): boolean {
  return (
    dungeon.engaged.length < ENGAGEMENTS_PER_ROOM &&
    dungeon.room.some((roomCard) => isSameCard(roomCard, card))
  );
}

/** Engages one of the room's cards. Room cards can be engaged in any order. */
export function engageCard(dungeon: Dungeon, card: Card): Dungeon {
  if (!canEngageCard(dungeon, card)) {
    throw new InvalidAction(`Cannot engage ${formatCard(card)}.`);
  }
  return {
    ...dungeon,
    room: dungeon.room.filter((roomCard) => !isSameCard(roomCard, card)),
    engaged: [...dungeon.engaged, card],
  };
}

/**
 * A room is completed by engaging exactly 3 of its cards, and the next room
 * needs enough cards left in the deck to deal.
 */
export function canCompleteRoom(dungeon: Dungeon): boolean {
  return (
    dungeon.engaged.length === ENGAGEMENTS_PER_ROOM && canDraw(dungeon.deck, CARDS_DEALT_PER_ROOM)
  );
}

/**
 * Completes the room: the 3 engaged cards leave the game, the last card of the
 * room is kept, and 3 new cards are dealt alongside it to form the next room.
 */
export function completeRoom(dungeon: Dungeon): Dungeon {
  if (!canCompleteRoom(dungeon)) {
    throw new InvalidAction('Cannot complete the room.');
  }
  const [keptCard] = dungeon.room;
  const { drawn, remaining } = draw(dungeon.deck, CARDS_DEALT_PER_ROOM);
  return {
    deck: remaining,
    room: [...drawn, keptCard],
    engaged: [],
    lastRoomAvoided: false,
  };
}
