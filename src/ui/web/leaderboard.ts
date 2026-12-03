/**
 * Leaderboard: finished runs kept in the browser's localStorage, showing each
 * score with the time it was earned. There is no server: storage is the backend.
 */

export interface LeaderboardEntry {
  readonly score: number;
  /** ISO timestamp of the moment the run ended. */
  readonly at: string;
}

/** The slice of localStorage the leaderboard uses, so tests can pass a fake. */
export interface KeyValueStorage {
  getItem(key: string): string | null;
  setItem(key: string, value: string): void;
  removeItem(key: string): void;
}

export const LEADERBOARD_KEY = 'scoundrel.leaderboard.v1';
/** Only the best of these many scores are kept. */
export const MAX_ENTRIES = 10;

const isEntry = (value: unknown): value is LeaderboardEntry =>
  typeof value === 'object' &&
  value !== null &&
  'score' in value &&
  typeof value.score === 'number' &&
  'at' in value &&
  typeof value.at === 'string';

/** Best score first; the later run first among ties. */
const byScore = (left: LeaderboardEntry, right: LeaderboardEntry): number =>
  right.score - left.score || right.at.localeCompare(left.at);

/** Entries as saved, ignoring anything stored that is not a run anymore. */
export function readLeaderboard(storage: KeyValueStorage): LeaderboardEntry[] {
  const saved = storage.getItem(LEADERBOARD_KEY);
  if (saved === null) {
    return [];
  }
  try {
    const parsed: unknown = JSON.parse(saved);
    if (!Array.isArray(parsed)) {
      return [];
    }
    return parsed.filter(isEntry).sort(byScore).slice(0, MAX_ENTRIES);
  } catch {
    return [];
  }
}

/** Records a finished run and keeps only the best scores. Returns the board. */
export function recordRun(storage: KeyValueStorage, entry: LeaderboardEntry): LeaderboardEntry[] {
  const entries = [...readLeaderboard(storage), entry].sort(byScore).slice(0, MAX_ENTRIES);
  storage.setItem(LEADERBOARD_KEY, JSON.stringify(entries));
  return entries;
}

export function clearLeaderboard(storage: KeyValueStorage): void {
  storage.removeItem(LEADERBOARD_KEY);
}

/** The date and time a score was earned, shown on the leaderboard. */
export function formatWhen(at: string): string {
  return new Date(at).toLocaleString();
}
