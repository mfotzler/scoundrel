/**
 * Command line terminal UI.
 *
 * This module drives the game logic module (`src/game`) and renders it to the
 * terminal. It holds no game rules of its own: every rule shown here is read
 * back from the game logic.
 */

import { createInterface } from 'node:readline/promises';
import { pathToFileURL } from 'node:url';
import {
  MAX_HEALTH,
  InvalidAction,
  canFightWithWeapon,
  cardKind,
  createGame,
  createRandom,
  avoidRoom,
  completeRoom,
  engageCard,
  formatCard,
  gameStatus,
  score,
  type Card,
  type Game,
  type GameStatus,
} from '../../game/index.js';

const MIN_ROOM_INDEX = 1;
const ENGAGEMENTS_PER_ROOM = 3;
const YES = 'y';
const NO = 'n';
const FRESH_WEAPON = 'fresh';

const KIND_LABELS: Record<string, string> = {
  weapon: 'weapon',
  potion: 'potion',
  monster: 'monster',
};

export interface Terminal {
  /** Writes a line of output. */
  write(line: string): void;
  /** Reads the next command, or null when the terminal is closed. */
  read(): Promise<string | null>;
  /** Closes the input stream once the game ends. */
  close(): void;
}

/** The room card the command selects, or nothing when it is not a card number. */
const roomIndex = (command: string, roomSize: number): number | undefined => {
  const index = Number(command);
  return Number.isInteger(index) && index >= MIN_ROOM_INDEX && index <= roomSize
    ? index
    : undefined;
};

const renderHealth = (game: Game): string => `Health: ${game.player.health}/${MAX_HEALTH}`;

const renderWeapon = (game: Game): string => {
  const weapon = game.player.weapon;
  if (!weapon) {
    return 'Weapon: none';
  }
  const attached = weapon.attached.map((card) => formatCard(card)).join(', ');
  return `Weapon: ${formatCard(weapon.card)} (fought: ${attached.length ? attached : FRESH_WEAPON})`;
};

const renderRoom = (game: Game): string[] => [
  `Room: ${game.dungeon.room
    .map((card, index) => `${index + 1}. ${formatCard(card)} (${KIND_LABELS[cardKind(card)]})`)
    .join('  ')}`,
  `Engaged: ${game.dungeon.engaged.length} of ${ENGAGEMENTS_PER_ROOM}`,
  `Deck: ${game.dungeon.deck.length} cards`,
];

const render = (game: Game, terminal: Terminal): void => {
  terminal.write(renderHealth(game));
  terminal.write(renderWeapon(game));
  terminal.write(`Potion used this room: ${game.potionDrunk ? 'yes' : 'no'}`);
  renderRoom(game).forEach((line) => terminal.write(line));
};

const renderGameOver = (game: Game, terminal: Terminal): void => {
  const messages: Record<GameStatus, string> = {
    playing: 'The game continues.',
    won: 'You beat the dungeon.',
    lost: 'You die in the dungeon.',
  };
  terminal.write(messages[gameStatus(game)]);
  terminal.write(`Score: ${score(game)}`);
};

const potionMessage = (drunkAlready: boolean, restored: number): string => {
  if (drunkAlready) {
    return 'You already drank a potion in this room.';
  }
  return restored > 0
    ? `The potion restores ${restored} hit points.`
    : 'The potion restores no hit points.';
};

/** Reports what the engaged card did, derived from how the player changed. */
const renderEngagement = (before: Game, after: Game, card: Card, terminal: Terminal): void => {
  terminal.write(`Engaged ${formatCard(card)}.`);
  switch (cardKind(card)) {
    case 'potion': {
      const restored = after.player.health - before.player.health;
      terminal.write(potionMessage(before.potionDrunk, restored));
      return;
    }
    case 'weapon': {
      const previous = before.player.weapon;
      if (previous) {
        terminal.write(
          `Your ${formatCard(previous.card)} is discarded with ${previous.attached.length} attached monster card(s).`,
        );
      }
      terminal.write(`You equip ${formatCard(card)}.`);
      return;
    }
    case 'monster': {
      const damage = before.player.health - after.player.health;
      terminal.write(damage ? `You take ${damage} damage.` : 'The monster deals no damage.');
      const attached = after.player.weapon?.attached.length ?? 0;
      if (attached > (before.player.weapon?.attached.length ?? 0)) {
        terminal.write(`${formatCard(card)} is now attached to your weapon.`);
      }
      return;
    }
  }
};

/** Asks whether to fight with the equipped weapon. */
const askAboutWeapon = async (card: Card, terminal: Terminal): Promise<boolean> => {
  for (;;) {
    terminal.write(`Fight ${formatCard(card)} with your weapon? (${YES}/${NO})`);
    const answer = await terminal.read();
    if (answer === null) {
      return false;
    }
    const normalized = answer.toLowerCase();
    if (normalized === YES) {
      return true;
    }
    if (normalized === NO) {
      return false;
    }
    terminal.write(`Answer ${YES} or ${NO}.`);
  }
};

/**
 * Plays the dungeon room by room: avoid the room, or engage its cards by
 * number, fighting monsters with or without the equipped weapon.
 */
export async function playGame(game: Game, terminal: Terminal): Promise<Game> {
  let current = game;
  // Stryker disable next-line EqualityOperator -- the game ends when the dungeon or the player is done
  for (;;) {
    render(current, terminal);
    const command = await terminal.read();
    if (command === null || command === 'quit') {
      terminal.write('You left the dungeon.');
      return current;
    }
    if (command === 'avoid') {
      try {
        current = avoidRoom(current);
        terminal.write('Room avoided. Its cards go to the bottom of the deck.');
      } catch (error) {
        terminal.write(error instanceof InvalidAction ? error.message : 'Cannot avoid the room.');
      }
      continue;
    }
    const index = roomIndex(command, current.dungeon.room.length);
    if (index === undefined) {
      terminal.write(`Unknown command: ${command}`);
      continue;
    }
    const card = current.dungeon.room[index - 1];
    const useWeapon = await chooseWeapon(card, current, terminal);
    const before = current;
    try {
      current = engageCard(current, card, { useWeapon });
    } catch (error) {
      terminal.write(error instanceof InvalidAction ? error.message : 'Cannot engage that card.');
      continue;
    }
    renderEngagement(before, current, card, terminal);
    const status = gameStatus(current);
    if (status !== 'playing') {
      renderGameOver(current, terminal);
      return current;
    }
    if (current.dungeon.engaged.length === ENGAGEMENTS_PER_ROOM) {
      current = completeRoom(current);
      terminal.write('Room completed. A new room is dealt.');
    }
  }
}

/** Weapons and potions need no answer; monsters are fought with the weapon or not. */
const chooseWeapon = async (card: Card, game: Game, terminal: Terminal): Promise<boolean> => {
  const weapon = game.player.weapon;
  if (cardKind(card) !== 'monster' || !weapon) {
    return false;
  }
  if (!canFightWithWeapon(weapon, card)) {
    terminal.write(`Your weapon cannot be used against ${formatCard(card)}.`);
    return false;
  }
  return askAboutWeapon(card, terminal);
};

/** The terminal the player sees: readline over stdin, writing to stdout. */
export function createTerminal(
  input: NodeJS.ReadableStream,
  output: NodeJS.WritableStream,
): Terminal {
  const reader = createInterface(input);
  reader.once('SIGINT', () => reader.close());
  // A player who pipes the game into another program can close the terminal
  // mid-game. Losing the terminal ends the game instead of crashing it.
  output.once('error', () => reader.close());
  const waiting: Array<string | null> = [];
  let waitingForLine: ((line: string | null) => void) | undefined;
  let closed = false;
  const offerLine = (line: string | null): void => {
    if (waitingForLine) {
      const resolve = waitingForLine;
      waitingForLine = undefined;
      resolve(line);
    } else {
      waiting.push(line);
    }
  };
  reader.on('line', (line) => offerLine(line));
  reader.once('close', () => {
    closed = true;
    offerLine(null);
  });
  return {
    write: (line) => {
      try {
        output.write(`${line}\n`);
      } catch {
        reader.close();
      }
    },
    read: async () => {
      const offered = waiting.shift();
      if (offered !== undefined) {
        return Promise.resolve(offered);
      }
      return closed
        ? Promise.resolve(null)
        : new Promise<string | null>((resolve) => {
            waitingForLine = resolve;
          });
    },
    close: () => reader.close(),
  };
}

export async function runGame(
  input: NodeJS.ReadableStream,
  output: NodeJS.WritableStream,
): Promise<void> {
  const terminal = createTerminal(input, output);
  output.write('Scoundrel: avoid a room, or engage its cards by number.\n');
  try {
    await playGame(createGame(createRandom(Date.now())), terminal);
  } finally {
    terminal.close();
  }
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  await runGame(process.stdin, process.stdout);
}
