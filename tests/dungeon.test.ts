import { describe, expect, it } from 'vitest';
import type { Card } from '../src/game/cards';
import { createRandom } from '../src/game/deck';
import {
  avoidRoom,
  canAvoidRoom,
  canCompleteRoom,
  canEngageCard,
  completeRoom,
  createDungeon,
  engageCard,
  InvalidAction,
  type Dungeon,
} from '../src/game/dungeon';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });

const spades = (count: number): Card[] =>
  Array.from({ length: count }, (_, index) => card('spades', index + 2));

const fixture = (overrides: Partial<Dungeon> = {}): Dungeon => ({
  deck: spades(10),
  room: [card('hearts', 2), card('diamonds', 3), card('clubs', 4), card('spades', 5)],
  engaged: [],
  lastRoomAvoided: false,
  ...overrides,
});

describe('createDungeon', () => {
  const dungeon = createDungeon(createRandom(42));

  it('deals a room of 4 cards from the top of the shuffled deck', () => {
    expect(dungeon.room).toEqual([
      card('spades', 6),
      card('diamonds', 6),
      card('diamonds', 2),
      card('hearts', 4),
    ]);
  });

  it('leaves the rest of the 44 card deck to be dealt later', () => {
    expect(dungeon.deck).toHaveLength(40);
  });

  it('starts the room with nothing engaged and nothing avoided', () => {
    expect(dungeon.engaged).toEqual([]);
    expect(dungeon.lastRoomAvoided).toBe(false);
  });
});

describe('avoidRoom', () => {
  it('sends the room cards to the bottom of the deck', () => {
    const avoided = avoidRoom(fixture());
    expect(avoided.deck.slice(-4)).toEqual(fixture().room);
  });

  it('deals the next room from the top of the deck', () => {
    const avoided = avoidRoom(fixture());
    expect(avoided.room).toEqual(spades(4));
    expect(avoided.deck).toHaveLength(10);
  });

  it('records that the room was avoided', () => {
    expect(avoidRoom(fixture()).lastRoomAvoided).toBe(true);
  });

  it('does not allow avoiding two rooms in a row', () => {
    expect(canAvoidRoom(fixture({ lastRoomAvoided: true }))).toBe(false);
    expect(canAvoidRoom(fixture())).toBe(true);
    expect(() => avoidRoom(fixture({ lastRoomAvoided: true }))).toThrow(InvalidAction);
    expect(() => avoidRoom(fixture({ lastRoomAvoided: true }))).toThrow(
      'You may not avoid a room after avoiding one.',
    );
  });

  it('does not allow avoiding a room once one of its cards is engaged', () => {
    const half = { engaged: [card('diamonds', 3)] };
    expect(canAvoidRoom(fixture(half))).toBe(false);
    expect(canAvoidRoom(fixture())).toBe(true);
    expect(() => avoidRoom(fixture(half))).toThrow(InvalidAction);
    expect(() => avoidRoom(fixture(half))).toThrow(
      'You may not avoid a room after engaging one of its cards.',
    );
  });

  it('engages nothing in the new room', () => {
    expect(avoidRoom(fixture()).engaged).toEqual([]);
  });

  it('accounts for every card in the dungeon', () => {
    const avoided = avoidRoom(fixture());
    expect(avoided.deck.length + avoided.room.length).toBe(14);
  });
});

describe('engageCard', () => {
  it('allows engaging any card of the room', () => {
    const dungeon = fixture();
    for (const roomCard of dungeon.room) {
      expect(canEngageCard(dungeon, roomCard)).toBe(true);
    }
  });

  it('does not allow engaging a card outside the room', () => {
    expect(canEngageCard(fixture(), card('hearts', 9))).toBe(false);
    expect(() => engageCard(fixture(), card('hearts', 9))).toThrow(InvalidAction);
    expect(() => engageCard(fixture(), card('hearts', 9))).toThrow('Cannot engage 9 of hearts.');
  });

  it('removes the engaged card from the room and records the engagement', () => {
    const engaged = engageCard(fixture(), card('diamonds', 3));
    expect(engaged.room).toEqual([card('hearts', 2), card('clubs', 4), card('spades', 5)]);
    expect(engaged.engaged).toEqual([card('diamonds', 3)]);
  });

  it('records engagements in the order they happened', () => {
    let dungeon = fixture();
    dungeon = engageCard(dungeon, card('clubs', 4));
    dungeon = engageCard(dungeon, card('hearts', 2));
    expect(dungeon.engaged).toEqual([card('clubs', 4), card('hearts', 2)]);
    expect(dungeon.room).toEqual([card('diamonds', 3), card('spades', 5)]);
  });

  it('does not allow engaging more than 3 cards', () => {
    const full = fixture({ engaged: [card('clubs', 4), card('hearts', 2), card('spades', 5)] });
    expect(canEngageCard(full, card('diamonds', 3))).toBe(false);
    expect(() => engageCard(full, card('diamonds', 3))).toThrow(InvalidAction);
    expect(() => engageCard(full, card('diamonds', 3))).toThrow('Cannot engage 3 of diamonds.');
  });

  it('does not allow engaging the same card twice', () => {
    const engaged = engageCard(fixture(), card('hearts', 2));
    expect(canEngageCard(engaged, card('hearts', 2))).toBe(false);
  });
});

describe('completeRoom', () => {
  const deckCards = spades(10);
  const completed = (): Dungeon =>
    fixture({
      deck: deckCards,
      room: [card('spades', 9)],
      engaged: [card('hearts', 2), card('diamonds', 3), card('clubs', 4)],
    });

  it('requires 3 cards engaged and enough cards left to deal the next room', () => {
    expect(canCompleteRoom(completed())).toBe(true);
    expect(canCompleteRoom(fixture({ engaged: [card('hearts', 2), card('diamonds', 3)] }))).toBe(
      false,
    );
    expect(canCompleteRoom({ ...completed(), deck: spades(2) })).toBe(false);
    expect(canCompleteRoom({ ...completed(), deck: [] })).toBe(false);
  });

  it('deals 3 new cards and keeps the last card of the room', () => {
    const next = completeRoom(completed());
    expect(next.room).toEqual([deckCards[0], deckCards[1], deckCards[2], card('spades', 9)]);
    expect(next.deck).toEqual(deckCards.slice(3));
  });

  it('removes the engaged cards from the dungeon', () => {
    const next = completeRoom(completed());
    expect(next.engaged).toEqual([]);
    expect(next.room).toHaveLength(4);
  });

  it('lifts the avoid restriction once a room is completed', () => {
    const next = completeRoom({ ...completed(), lastRoomAvoided: true });
    expect(next.lastRoomAvoided).toBe(false);
    expect(canAvoidRoom(next)).toBe(true);
  });

  it('refuses to complete a room that was not engaged enough', () => {
    expect(() => completeRoom(fixture())).toThrow(InvalidAction);
    expect(() => completeRoom(fixture())).toThrow('Cannot complete the room.');
  });

  it('refuses to complete a room when the deck cannot deal the next one', () => {
    expect(() => completeRoom({ ...completed(), deck: spades(2) })).toThrow(InvalidAction);
    expect(() => completeRoom({ ...completed(), deck: spades(2) })).toThrow(
      'Cannot complete the room.',
    );
  });

  it('accounts for every card in the dungeon', () => {
    const next = completeRoom(completed());
    expect(next.deck.length + next.room.length + next.engaged.length).toBe(11);
  });
});
