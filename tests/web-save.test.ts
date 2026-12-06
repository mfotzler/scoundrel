import { describe, expect, it } from 'vitest';
import { dropSavedRun, readSavedRun, SAVE_KEY, saveRun, type GameSave } from '../src/ui/web/save';
import type { Card } from '../src/game/cards';
import type { Dungeon } from '../src/game/dungeon';
import type { Game } from '../src/game/game';

/** The storage backend, faked like the leaderboard tests do. */
const makeStorage = (): {
  getItem(key: string): string | null;
  setItem(key: string, value: string): void;
  removeItem(key: string): void;
} => {
  const box = new Map<string, string>();
  return {
    getItem: (key) => box.get(key) ?? null,
    setItem: (key, value) => {
      box.set(key, value);
    },
    removeItem: (key) => {
      box.delete(key);
    },
  };
};

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const dungeon = (deck: Card[], room: Card[], engaged: Card[] = []): Dungeon => ({
  deck,
  room,
  engaged,
  lastRoomAvoided: false,
});
const playingGame: Game = {
  dungeon: dungeon([card('spades', 2)], [card('clubs', 3)]),
  player: { health: 20 },
  potionDrunk: false,
};
/** The deck has run out the moment the third card is engaged: the won game. */
const wonGame: Game = {
  dungeon: dungeon(
    [card('spades', 2), card('clubs', 2)],
    [card('clubs', 3)],
    [card('spades', 2), card('clubs', 2), card('spades', 3)],
  ),
  player: { health: 20 },
  potionDrunk: false,
};
const lostGame: Game = { ...playingGame, player: { health: 0 } };

describe('the save', () => {
  it('keeps a dungeon in play, read back room and all', () => {
    const storage = makeStorage();
    saveRun(storage, playingGame, 4);
    expect(readSavedRun(storage)).toEqual<GameSave>({
      game: playingGame,
      roomsCleared: 4,
    });
  });

  it('keeps nothing the won game leaves behind', () => {
    const storage = makeStorage();
    saveRun(storage, wonGame, 9);
    expect(readSavedRun(storage)).toBeUndefined();
  });

  it('keeps nothing the lost game leaves behind', () => {
    const storage = makeStorage();
    saveRun(storage, lostGame, 2);
    expect(readSavedRun(storage)).toBeUndefined();
  });

  it('reads nothing from storage with no save', () => {
    expect(readSavedRun(makeStorage())).toBeUndefined();
  });

  it('shrugs at a save that is no dungeon', () => {
    const storage = makeStorage();
    storage.setItem(SAVE_KEY, 'nonsense');
    expect(readSavedRun(storage)).toBeUndefined();
    storage.setItem(SAVE_KEY, JSON.stringify({ game: 4, roomsCleared: 'none' }));
    expect(readSavedRun(storage)).toBeUndefined();
  });

  it('shrugs at a save with a dungeon that is no shape', () => {
    const storage = makeStorage();
    // deck is null, room is null, health is a string — all fail isDungeon/isPlayer
    storage.setItem(
      SAVE_KEY,
      JSON.stringify({
        game: {
          dungeon: { deck: null, room: null, engaged: [], lastRoomAvoided: false },
          player: { health: 'x', weapon: undefined },
          potionDrunk: true,
        },
        roomsCleared: 3,
      }),
    );
    expect(readSavedRun(storage)).toBeUndefined();
    // room is not an array, health is a number — isDungeon fails on room
    storage.setItem(
      SAVE_KEY,
      JSON.stringify({
        game: {
          dungeon: { deck: [], room: 'nope', engaged: [], lastRoomAvoided: false },
          player: { health: 20, weapon: undefined },
          potionDrunk: false,
        },
        roomsCleared: 5,
      }),
    );
    expect(readSavedRun(storage)).toBeUndefined();
    // weapon.card is not an object, weapon.attached is not an array — isWeapon fails
    storage.setItem(
      SAVE_KEY,
      JSON.stringify({
        game: {
          dungeon: { deck: [], room: [], engaged: [], lastRoomAvoided: false },
          player: { health: 20, weapon: { card: 'nope', attached: 'nope' } },
          potionDrunk: false,
        },
        roomsCleared: 2,
      }),
    );
    expect(readSavedRun(storage)).toBeUndefined();
  });

  it('drops the save for good', () => {
    const storage = makeStorage();
    saveRun(storage, playingGame, 1);
    dropSavedRun(storage);
    expect(storage.getItem(SAVE_KEY)).toBeNull();
    expect(readSavedRun(storage)).toBeUndefined();
  });
});
