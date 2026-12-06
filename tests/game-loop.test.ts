import { describe, expect, it } from 'vitest';
import type { Card } from '../src/game/cards';
import { createRandom } from '../src/game/deck';
import { createPlayer } from '../src/game/player';
import {
  avoidRoom,
  canAvoidRoom,
  canCompleteRoom,
  canEngageCard,
  completeRoom,
  createGame,
  engageCard,
  gameStatus,
  InvalidAction,
  score,
  type Game,
} from '../src/game/game';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const useWeapon = { useWeapon: true } as const;
const noWeapon = { useWeapon: false } as const;
const spades = (count: number): Card[] =>
  Array.from({ length: count }, (_, index) => card('spades', index + 2));
const playerAt = (health: number) => ({ health });

const game = (overrides: Partial<Game> = {}): Game => ({
  dungeon: {
    deck: spades(10),
    room: [card('hearts', 2), card('clubs', 4), card('diamonds', 5), card('spades', 9)],
    engaged: [],
    lastRoomAvoided: false,
  },
  player: createPlayer(),
  potionDrunk: false,
  ...overrides,
});

describe('createGame', () => {
  const started = createGame(createRandom(42));

  it('deals the first dungeon room for a healthy player', () => {
    expect(started.dungeon.room).toHaveLength(4);
    expect(started.player).toEqual(createPlayer());
    expect(started.potionDrunk).toBe(false);
    expect(gameStatus(started)).toBe('playing');
  });
});

describe('engaging a card', () => {
  it('drinks the first potion engaged in a room', () => {
    const drunk = engageCard(game({ player: playerAt(15) }), card('hearts', 2), noWeapon);
    expect(drunk.player.health).toBe(17);
    expect(drunk.potionDrunk).toBe(true);
    expect(drunk.dungeon.engaged).toEqual([card('hearts', 2)]);
  });

  it('discards a second potion engaged in the same room without healing', () => {
    const drunk = engageCard(
      game({ player: playerAt(15), potionDrunk: true }),
      card('hearts', 2),
      noWeapon,
    );
    expect(drunk.player.health).toBe(15);
    expect(drunk.dungeon.engaged).toEqual([card('hearts', 2)]);
  });

  it('equips a weapon and hangs on to it', () => {
    const equipped = engageCard(game(), card('diamonds', 5), noWeapon);
    expect(equipped.player.weapon).toEqual({ card: card('diamonds', 5), attached: [] });
  });

  it('discards the weapon it replaces, monsters attached and all', () => {
    const previous = {
      health: 20,
      weapon: { card: card('diamonds', 4), attached: [card('clubs', 6)] },
    };
    const equipped = engageCard(game({ player: previous }), card('diamonds', 5), noWeapon);
    expect(equipped.player.weapon).toEqual({ card: card('diamonds', 5), attached: [] });
  });

  it('takes the full damage from a monster when not fighting with the weapon', () => {
    expect(engageCard(game(), card('clubs', 4), noWeapon).player.health).toBe(16);
  });

  it('reduces monster damage by the weapon used and attaches the monster', () => {
    const equipped = { health: 20, weapon: { card: card('diamonds', 2), attached: [] } };
    const fought = engageCard(game({ player: equipped }), card('clubs', 4), useWeapon);
    expect(fought.player.health).toBe(18);
    expect(fought.player.weapon).toEqual({
      card: card('diamonds', 2),
      attached: [card('clubs', 4)],
    });
  });

  it('refuses to engage a card outside the room', () => {
    expect(canEngageCard(game(), card('hearts', 7))).toBe(false);
    expect(() => engageCard(game(), card('hearts', 7), noWeapon)).toThrow(InvalidAction);
  });

  it('does not engage a room card twice', () => {
    const engaged = engageCard(game(), card('hearts', 2), noWeapon);
    expect(() => engageCard(engaged, card('hearts', 2), noWeapon)).toThrow(InvalidAction);
  });
});

describe('game over', () => {
  const dead = game({ player: playerAt(0) });

  it('is lost at 0 hit points', () => {
    expect(gameStatus(dead)).toBe('lost');
  });

  it('leaves the player no moves once they are dead', () => {
    expect(canEngageCard(dead, card('hearts', 2))).toBe(false);
    expect(canAvoidRoom(dead)).toBe(false);
    expect(canCompleteRoom(dead)).toBe(false);
    expect(() => engageCard(dead, card('hearts', 2), noWeapon)).toThrow(InvalidAction);
    expect(() => avoidRoom(dead)).toThrow(InvalidAction);
    expect(() => completeRoom(dead)).toThrow(InvalidAction);
  });

  it('refuses a dead player even when the room itself is ready', () => {
    const ready = game({
      player: playerAt(0),
      dungeon: {
        deck: spades(10),
        room: [card('spades', 9)],
        engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
        lastRoomAvoided: false,
      },
    });
    expect(canEngageCard(ready, card('spades', 9))).toBe(false);
    expect(canAvoidRoom(ready)).toBe(false);
    expect(canCompleteRoom(ready)).toBe(false);
    expect(() => engageCard(ready, card('spades', 9), noWeapon)).toThrow(
      'Cannot engage 9 of spades.',
    );
    expect(() => avoidRoom(ready)).toThrow('Cannot avoid the room.');
    expect(() => completeRoom(ready)).toThrow('Cannot complete the room.');
  });

  it('is won when the deck cannot deal the next room', () => {
    expect(
      gameStatus(
        game({
          dungeon: {
            deck: spades(2),
            room: [],
            engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
            lastRoomAvoided: false,
          },
        }),
      ),
    ).toBe('won');
    expect(
      gameStatus(
        game({
          dungeon: {
            deck: spades(3),
            room: [],
            engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
            lastRoomAvoided: false,
          },
        }),
      ),
    ).toBe('playing');
  });

  it('is won by engaging the third card of a room that leaves no cards to deal', () => {
    const won = engageCard(
      game({
        dungeon: {
          deck: spades(2),
          room: [card('diamonds', 5)],
          engaged: [card('hearts', 2), card('clubs', 4)],
          lastRoomAvoided: false,
        },
      }),
      card('diamonds', 5),
      noWeapon,
    );
    expect(gameStatus(won)).toBe('won');
    expect(() => completeRoom(won)).toThrow(InvalidAction);
  });
});

describe('avoiding the room', () => {
  it('sends the room cards to the bottom of the deck', () => {
    const avoided = avoidRoom(game());
    expect(avoided.dungeon.deck.slice(-4)).toEqual(game().dungeon.room);
    expect(avoided.dungeon.room).toEqual(spades(4));
  });

  it('does not allow avoiding twice in a row', () => {
    expect(() => avoidRoom(avoidRoom(game()))).toThrow(InvalidAction);
  });

  it('does not allow avoiding a room once one of its cards is engaged', () => {
    const engaged = engageCard(game(), card('hearts', 2), noWeapon);
    expect(canAvoidRoom(engaged)).toBe(false);
    expect(() => avoidRoom(engaged)).toThrow('Cannot avoid the room.');
  });

  it('starts the next room with a fresh potion', () => {
    expect(avoidRoom(game({ potionDrunk: true })).potionDrunk).toBe(false);
  });
});

describe('completing the room', () => {
  const completed = (): Game =>
    game({
      dungeon: {
        deck: spades(10),
        room: [card('spades', 9)],
        engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
        lastRoomAvoided: true,
      },
    });

  it('deals 3 new cards alongside the last card of the room', () => {
    const next = completeRoom(completed());
    expect(next.dungeon.room).toEqual([
      spades(10)[0],
      spades(10)[1],
      spades(10)[2],
      card('spades', 9),
    ]);
  });

  it('lifts the avoid restriction and starts a fresh potion', () => {
    const next = completeRoom(completed());
    expect(next.dungeon.lastRoomAvoided).toBe(false);
    expect(next.potionDrunk).toBe(false);
  });

  it('does not complete a room without 3 cards engaged', () => {
    expect(canCompleteRoom(game())).toBe(false);
    expect(() => completeRoom(game())).toThrow(InvalidAction);
  });
});

describe('score', () => {
  const deckOf = (cards: Card[]): Dungeon['deck'] => cards;
  const inPlay = (cards: Card[]): Partial<Game> => ({
    dungeon: {
      deck: deckOf(cards),
      room: [card('spades', 9)],
      engaged: [],
      lastRoomAvoided: false,
    },
  });
  const outOfCards = (cards: Card[]): Partial<Game> => ({
    dungeon: {
      deck: deckOf(cards),
      room: [],
      engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
      lastRoomAvoided: false,
    },
  });

  it('counts the monsters left in the deck against the player', () => {
    const monsters = [card('spades', 2), card('clubs', 3), card('diamonds', 5), card('hearts', 4)];
    expect(score(game(inPlay(monsters)))).toBe(-5);
  });

  it('counts only the monsters left in the deck', () => {
    expect(score(game(inPlay([card('diamonds', 9), card('hearts', 10), card('spades', 2)])))).toBe(
      -2,
    );
  });

  it('rewards a win with the remaining hit points', () => {
    expect(
      score(game({ ...outOfCards([card('spades', 2), card('clubs', 3)]), player: playerAt(8) })),
    ).toBe(8);
  });

  it('forgives the monsters left in the deck when the dungeon is won', () => {
    expect(
      score(
        game({
          dungeon: {
            deck: [card('clubs', 2), card('clubs', 3)],
            room: [],
            engaged: [card('hearts', 2), card('clubs', 4), card('diamonds', 5)],
            lastRoomAvoided: false,
          },
          player: playerAt(4),
        }),
      ),
    ).toBe(4);
  });

  it('gives no hit point prize to a lost game', () => {
    expect(
      score(game({ ...inPlay([card('spades', 2), card('clubs', 3)]), player: playerAt(0) })),
    ).toBe(-5);
  });
});
