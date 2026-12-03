/**
 * Saves the unfinished dungeon in the browser's localStorage so the player
 * may leave — for the rules page, for the night — and come back to the same
 * room. A finished game is not kept here: by then the score is the
 * leaderboard's to hold. No server again: storage is the backend.
 */

import { gameStatus, type Game } from '../../game/index.js';
import { type KeyValueStorage } from './leaderboard.js';

/** The slice of localStorage the save uses, versioned like the leaderboard's. */
export const SAVE_KEY = 'scoundrel.save.v1';

export interface GameSave {
  readonly game: Game;
  /** Rooms cleared this dungeon: a number the UI counts and the game does not hold. */
  readonly roomsCleared: number;
}

const isGame = (value: unknown): value is Game =>
  typeof value === 'object' &&
  value !== null &&
  'dungeon' in value &&
  'player' in value &&
  'potionDrunk' in value &&
  typeof value.potionDrunk === 'boolean';

const isSave = (value: unknown): value is GameSave =>
  typeof value === 'object' &&
  value !== null &&
  'game' in value &&
  isGame(value.game) &&
  'roomsCleared' in value &&
  typeof value.roomsCleared === 'number';

/** The saved dungeon, when one is stored and still being played. */
export function readSavedRun(storage: KeyValueStorage): GameSave | undefined {
  const saved = storage.getItem(SAVE_KEY);
  if (saved === null) {
    return undefined;
  }
  try {
    const parsed: unknown = JSON.parse(saved);
    if (!isSave(parsed) || gameStatus(parsed.game) !== 'playing') {
      return undefined;
    }
    return parsed;
  } catch {
    return undefined;
  }
}

/** Keeps the dungeon in play, rooms cleared and all, for the next opening. */
export function saveRun(storage: KeyValueStorage, game: Game, roomsCleared: number): void {
  storage.setItem(SAVE_KEY, JSON.stringify({ game, roomsCleared }));
}

export function dropSavedRun(storage: KeyValueStorage): void {
  storage.removeItem(SAVE_KEY);
}
