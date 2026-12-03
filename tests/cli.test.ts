import { describe, expect, it } from 'vitest';
import { createPlayer } from '../src/game/player';
import { playGame, type Terminal } from '../src/ui/cli/index';
import type { Card } from '../src/game/cards';
import type { Game } from '../src/game/index';
import type { Weapon } from '../src/game/player';

const card = (suit: Card['suit'], rank: number): Card => ({ suit, rank });
const spades = (count: number): Card[] =>
  Array.from({ length: count }, (_, index) => card('spades', index + 2));
const weapon = (rank: number, attached: Card[] = []): Weapon => ({
  card: card('diamonds', rank),
  attached,
});
const playerAt = (health: number, equipped?: Weapon) => ({
  health,
  ...(equipped ? { weapon: equipped } : {}),
});

const deckCards = spades(10);

const game = (overrides: Partial<Game> = {}): Game => ({
  dungeon: {
    deck: deckCards,
    room: [card('hearts', 2), card('clubs', 4), card('diamonds', 5), card('spades', 9)],
    engaged: [],
    lastRoomAvoided: false,
  },
  player: createPlayer(),
  potionDrunk: false,
  ...overrides,
});

class FakeTerminal implements Terminal {
  readonly output: string[] = [];

  constructor(private readonly input: string[]) {}

  write(line: string): void {
    this.output.push(line);
  }

  read(): Promise<string | null> {
    return Promise.resolve(this.input.shift() ?? null);
  }

  close(): void {}
}

const run = async (input: string[], start: Game = game()): Promise<FakeTerminal> => {
  const terminal = new FakeTerminal(input);
  await playGame(start, terminal);
  return terminal;
};

describe('rendering', () => {
  it('shows health, the equipped weapon, the room and the deck', async () => {
    const terminal = await run(['quit']);
    expect(terminal.output.slice(0, 5)).toEqual([
      'Health: 20/20',
      'Weapon: none',
      'Potion used this room: no',
      'Room: 1. 2 of hearts (potion)  2. 4 of clubs (monster)  3. 5 of diamonds (weapon)  4. 9 of spades (monster)',
      'Engaged: 0 of 3',
    ]);
  });

  it('names the monsters attached to the weapon', async () => {
    const terminal = await run(
      ['quit'],
      game({ player: playerAt(20, weapon(4, [card('clubs', 6)])) }),
    );
    expect(terminal.output).toContain('Weapon: 4 of diamonds (fought: 6 of clubs)');
  });

  it('marks a fresh weapon as having fought nothing', async () => {
    const terminal = await run(['quit'], game({ player: playerAt(20, weapon(4)) }));
    expect(terminal.output).toContain('Weapon: 4 of diamonds (fought: fresh)');
  });

  it('reports leaving the dungeon when the player quits or input ends', async () => {
    expect((await run(['quit'])).output).toContain('You left the dungeon.');
    expect((await run([])).output.at(-1)).toBe('You left the dungeon.');
  });
});

describe('commands', () => {
  it('reports unknown commands, including an empty one', async () => {
    const terminal = await run(['dance', '', 'quit']);
    expect(terminal.output).toContain('Unknown command: dance');
    expect(terminal.output).toContain('Unknown command: ');
  });

  it('reports card numbers outside the room as unknown', async () => {
    const terminal = await run(['0', '5', 'quit']);
    expect(terminal.output).toContain('Unknown command: 0');
    expect(terminal.output).toContain('Unknown command: 5');
  });
});

describe('potions', () => {
  it('drinks the first potion of the room and restores its hit points', async () => {
    const terminal = await run(['1', 'quit'], game({ player: playerAt(15) }));
    expect(terminal.output).toContain('Engaged 2 of hearts.');
    expect(terminal.output).toContain('The potion restores 2 hit points.');
    expect(terminal.output).toContain('Health: 17/20');
    expect(terminal.output).toContain('Potion used this room: yes');
  });

  it('reports a potion that cannot heal beyond the cap', async () => {
    const terminal = await run(['1', 'quit']);
    expect(terminal.output).toContain('The potion restores no hit points.');
  });

  it('discards a second potion in the same room without restoring hit points', async () => {
    const terminal = await run(['1', 'quit'], game({ player: playerAt(15), potionDrunk: true }));
    expect(terminal.output).toContain('You already drank a potion in this room.');
    expect(terminal.output).toContain('Health: 15/20');
  });
});

describe('weapons', () => {
  it('equips the weapon engaged', async () => {
    const terminal = await run(['3', 'quit']);
    expect(terminal.output).toContain('You equip 5 of diamonds.');
    expect(terminal.output).toContain('Weapon: 5 of diamonds (fought: fresh)');
  });

  it('discards the weapon it replaces, attached monsters and all', async () => {
    const terminal = await run(
      ['3', 'quit'],
      game({ player: playerAt(20, weapon(4, [card('clubs', 6)])) }),
    );
    expect(terminal.output).toContain(
      'Your 4 of diamonds is discarded with 1 attached monster card(s).',
    );
  });
});

describe('fighting monsters', () => {
  it('takes the full damage without a weapon', async () => {
    const terminal = await run(['2', 'quit']);
    expect(terminal.output).toContain('You take 4 damage.');
    expect(terminal.output).toContain('Health: 16/20');
  });

  it('asks whether to fight with the equipped weapon', async () => {
    const terminal = await run(['2', 'quit'], game({ player: playerAt(20, weapon(2)) }));
    expect(terminal.output).toContain('Fight 4 of clubs with your weapon? (y/n)');
  });

  it('fights with the weapon, taking less damage and attaching the monster', async () => {
    const terminal = await run(['2', 'y', 'quit'], game({ player: playerAt(20, weapon(2)) }));
    expect(terminal.output).toContain('You take 2 damage.');
    expect(terminal.output).toContain('4 of clubs is now attached to your weapon.');
    expect(terminal.output).toContain('Weapon: 2 of diamonds (fought: 4 of clubs)');
  });

  it('fights without the weapon when the player answers no', async () => {
    const terminal = await run(['2', 'n', 'quit'], game({ player: playerAt(20, weapon(2)) }));
    expect(terminal.output).toContain('You take 4 damage.');
    expect(terminal.output).toContain('Weapon: 2 of diamonds (fought: fresh)');
  });

  it('asks again when the answer is neither yes nor no', async () => {
    const terminal = await run(['2', 'x', 'y', 'quit'], game({ player: playerAt(20, weapon(2)) }));
    expect(terminal.output).toContain('Answer y or n.');
    expect(terminal.output).toContain('You take 2 damage.');
  });

  it('does not ask when the weapon cannot be used against the monster', async () => {
    const terminal = await run(
      ['4', 'quit'],
      game({ player: playerAt(20, weapon(4, [card('clubs', 6)])) }),
    );
    expect(terminal.output).toContain('Your weapon cannot be used against 9 of spades.');
    expect(terminal.output).toContain('You take 9 damage.');
  });
});

describe('avoiding the room', () => {
  it('sends the room to the bottom of the deck and deals the next room', async () => {
    const terminal = await run(['avoid', 'quit']);
    expect(terminal.output).toContain('Room avoided. Its cards go to the bottom of the deck.');
    expect(terminal.output).toContain(
      'Room: 1. 2 of spades (monster)  2. 3 of spades (monster)  3. 4 of spades (monster)  4. 5 of spades (monster)',
    );
  });

  it('passes the no consecutive avoids rule through to the player', async () => {
    const terminal = await run(['avoid', 'avoid', 'quit']);
    expect(terminal.output).toContain('Cannot avoid the room.');
  });
});

describe('completing the room', () => {
  it('deals the next room once 3 cards are engaged', async () => {
    const terminal = await run(['1', '1', '1', 'quit']);
    expect(terminal.output).toContain('Room completed. A new room is dealt.');
    expect(terminal.output).toContain(
      'Room: 1. 2 of spades (monster)  2. 3 of spades (monster)  3. 4 of spades (monster)  4. 9 of spades (monster)',
    );
    expect(terminal.output).toContain('Potion used this room: no');
  });

  it('refuses a card number above the cards left in the room', async () => {
    const terminal = await run(['1', '4', 'quit']);
    expect(terminal.output).toContain('Engaged 2 of hearts.');
    expect(terminal.output).toContain('Unknown command: 4');
  });
});

describe('game over', () => {
  it('wins when the deck cannot deal the next room, scoring hit points and no monster penalty', async () => {
    const terminal = await run(
      ['1', '1', '1', 'quit'],
      game({
        player: playerAt(15),
        dungeon: {
          deck: spades(2),
          room: [card('diamonds', 5)],
          engaged: [card('hearts', 2), card('clubs', 4)],
          lastRoomAvoided: false,
        },
      }),
    );
    expect(terminal.output).toContain('You beat the dungeon.');
    expect(terminal.output).toContain('Score: 15');
  });

  it('loses at 0 hit points, with no hit point prize', async () => {
    const terminal = await run(['2', 'quit'], game({ player: playerAt(3) }));
    expect(terminal.output).toContain('You die in the dungeon.');
    expect(terminal.output).toContain('Score: -65');
  });
});
