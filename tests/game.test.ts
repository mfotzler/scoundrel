import { describe, expect, it } from 'vitest';
import { INITIAL_HEALTH, MAX_HEALTH } from '../src/game/index.js';

describe('game scaffold', () => {
  it('exposes initial and max health constants', () => {
    expect(INITIAL_HEALTH).toBe(20);
    expect(MAX_HEALTH).toBe(20);
  });
});
