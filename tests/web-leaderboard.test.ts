import { describe, expect, it } from 'vitest';
import {
  LEADERBOARD_KEY,
  MAX_ENTRIES,
  clearLeaderboard,
  formatWhen,
  readLeaderboard,
  recordRun,
  type KeyValueStorage,
  type LeaderboardEntry,
} from '../src/ui/web/leaderboard';

/** Storage as the leaderboard sees it, without a browser around. */
class MemoryStorage implements KeyValueStorage {
  readonly saved: Record<string, string> = {};

  getItem(key: string): string | null {
    return this.saved[key] ?? null;
  }

  setItem(key: string, value: string): void {
    this.saved[key] = value;
  }

  removeItem(key: string): void {
    delete this.saved[key];
  }
}

const stamp = (day: number): string => new Date(Date.UTC(2026, 0, day, 10)).toISOString();
const entry = (score: number, at: string): LeaderboardEntry => ({ score, at });
const scores = (entries: LeaderboardEntry[]): number[] => entries.map((saved) => saved.score);

describe('leaderboard', () => {
  it('is empty before the first run', () => {
    expect(readLeaderboard(new MemoryStorage())).toEqual([]);
  });

  it('shows the date and time a score was earned', () => {
    const at = '2026-01-04T09:30:00.000Z';
    expect(formatWhen(at)).toBe(new Date(at).toLocaleString());
  });

  it('records runs with the best score first', () => {
    const storage = new MemoryStorage();
    recordRun(storage, entry(12, stamp(1)));
    recordRun(storage, entry(40, stamp(2)));
    recordRun(storage, entry(30, stamp(3)));
    expect(scores(readLeaderboard(storage))).toEqual([40, 30, 12]);
  });

  it('shows the later run first when scores tie', () => {
    const storage = new MemoryStorage();
    recordRun(storage, entry(30, stamp(4)));
    recordRun(storage, entry(30, stamp(9)));
    expect(
      readLeaderboard(storage).map((saved) => `${saved.score}@${saved.at.slice(0, 10)}`),
    ).toEqual(['30@2026-01-09', '30@2026-01-04']);
  });

  it('keeps only the best 10 scores', () => {
    const storage = new MemoryStorage();
    for (let run = 0; run < MAX_ENTRIES + 5; run++) {
      recordRun(storage, entry(run + 2, stamp(run + 1)));
    }
    const entries = readLeaderboard(storage);
    expect(entries).toHaveLength(10);
    expect(scores(entries)).toEqual([16, 15, 14, 13, 12, 11, 10, 9, 8, 7]);
  });

  it('clears the board', () => {
    const storage = new MemoryStorage();
    recordRun(storage, entry(40, stamp(1)));
    clearLeaderboard(storage);
    expect(readLeaderboard(storage)).toEqual([]);
    expect(storage.saved[LEADERBOARD_KEY]).toBeUndefined();
  });

  it('ignores saved data that is not a leaderboard', () => {
    const storage = new MemoryStorage();
    storage.setItem(LEADERBOARD_KEY, 'not json at all');
    expect(readLeaderboard(storage)).toEqual([]);

    storage.setItem(LEADERBOARD_KEY, '{"json": "is no array"}');
    expect(readLeaderboard(storage)).toEqual([]);

    storage.setItem(
      LEADERBOARD_KEY,
      JSON.stringify([{ score: 'not a number' }, 42, { score: 9, at: '2026' }]),
    );
    expect(readLeaderboard(storage)).toEqual([entry(9, '2026')]);
  });
});
