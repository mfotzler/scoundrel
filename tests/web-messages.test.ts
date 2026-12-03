import { describe, expect, it } from 'vitest';
import { engagementMessages, scoreLine, statusMessage } from '../src/ui/web/messages';
import { createPlayer } from '../src/game/player';
import type { Card, Game } from '../src/game/index';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const engaged = (count: number): Card[] =>
  Array.from({ length: count }, (_, index) => card('hearts', index + 2));

const game = (overrides: Partial<Game> = {}): Game => ({
  dungeon: {
    deck: [card('spades', 4), card('clubs', 9)],
    room: [card('hearts', 2), card('clubs', 4), card('diamonds', 5), card('spades', 9)],
    engaged: [],
    lastRoomAvoided: false,
  },
  player: createPlayer(),
  potionDrunk: false,
  ...overrides,
});

describe('status message', () => {
  it('says the game continues while it does', () => {
    expect(statusMessage(game())).toBe('The game continues.');
  });

  it('says the dungeon was beaten when the deck cannot deal another room', () => {
    const won = game({
      dungeon: { deck: [], room: [], engaged: engaged(3), lastRoomAvoided: false },
    });
    expect(statusMessage(won)).toBe('You beat the dungeon.');
  });

  it('says the player died at zero health', () => {
    const lost = game({ player: { health: 0 } });
    expect(statusMessage(lost)).toBe('You die in the dungeon.');
  });
});

describe('score line', () => {
  it('names the monsters left in the deck', () => {
    expect(scoreLine(game())).toBe('Score: -13');
  });

  it('rewards a win with the remaining hit points', () => {
    const won = game({
      dungeon: { deck: [], room: [], engaged: engaged(3), lastRoomAvoided: false },
      player: { health: 8 },
    });
    expect(scoreLine(won)).toBe('Score: 8');
  });

  it('forgives the monsters a win left in the deck', () => {
    const won = game({
      dungeon: {
        deck: [card('spades', 4), card('clubs', 9)],
        room: [],
        engaged: engaged(3),
        lastRoomAvoided: false,
      },
      player: { health: 8 },
    });
    expect(scoreLine(won)).toBe('Score: 8');
  });
});

describe('engagement messages', () => {
  it('reports a potion that heals', () => {
    const before = game({ player: { health: 10 } });
    const after = game({ player: { health: 14 } });
    expect(engagementMessages(before, after, card('hearts', 4))).toEqual([
      'Engaged 4 of hearts.',
      'The potion restores 4 hit points.',
    ]);
  });

  it('reports a potion that cannot pass the cap', () => {
    expect(engagementMessages(game(), game(), card('hearts', 4))).toEqual([
      'Engaged 4 of hearts.',
      'The potion restores no hit points.',
    ]);
  });

  it('reports a second potion in the same room', () => {
    const drunk = game({ potionDrunk: true });
    expect(engagementMessages(drunk, drunk, card('hearts', 4))).toEqual([
      'Engaged 4 of hearts.',
      'You already drank a potion in this room.',
    ]);
  });

  it('reports equipping a weapon over a fresh one', () => {
    const before = game({
      player: { health: 20, weapon: { card: card('diamonds', 5), attached: [] } },
    });
    const after = game({
      player: { health: 20, weapon: { card: card('diamonds', 9), attached: [] } },
    });
    expect(engagementMessages(before, after, card('diamonds', 9))).toEqual([
      'Engaged 9 of diamonds.',
      'Your 5 of diamonds is discarded with 0 attached monster card(s).',
      'You equip 9 of diamonds.',
    ]);
  });

  it('reports the monsters discarded with the old weapon', () => {
    const before = game({
      player: {
        health: 20,
        weapon: { card: card('diamonds', 5), attached: [card('clubs', 3), card('spades', 4)] },
      },
    });
    const after = game({
      player: { health: 20, weapon: { card: card('diamonds', 5), attached: [] } },
    });
    expect(engagementMessages(before, after, card('diamonds', 5))[1]).toBe(
      'Your 5 of diamonds is discarded with 2 attached monster card(s).',
    );
  });

  it('reports the damage a monster deals', () => {
    const before = game({ player: { health: 10 } });
    const after = game({ player: { health: 6 } });
    expect(engagementMessages(before, after, card('spades', 9))).toEqual([
      'Engaged 9 of spades.',
      'You take 4 damage.',
    ]);
  });

  it('reports a monster the weapon kept at bay', () => {
    const before = game({ player: { health: 10 } });
    const after = game({ player: { health: 10 } });
    expect(engagementMessages(before, after, card('spades', 9))[1]).toBe(
      'The monster deals no damage.',
    );
  });

  it('reports a monster attached to the weapon', () => {
    const before = game({
      player: { health: 10, weapon: { card: card('diamonds', 9), attached: [] } },
    });
    const after = game({
      player: {
        health: 6,
        weapon: { card: card('diamonds', 9), attached: [card('spades', 9)] },
      },
    });
    expect(engagementMessages(before, after, card('spades', 9))).toEqual([
      'Engaged 9 of spades.',
      'You take 4 damage.',
      '9 of spades is now attached to your weapon.',
    ]);
  });
});
