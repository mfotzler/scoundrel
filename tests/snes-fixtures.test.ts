/**
 * The shared scenarios: the same file the C runner reads (snes/tests/fixture_runner.c), replayed
 * against these rules.
 *
 * A case names the deck it deals from, top first, in the bytes the fixtures spell, and the actions
 * the player takes. Only those are written by hand: the state after the case is what
 * snes/tools/gen_fixtures.mjs replays out of these rules and writes back, so the C port has an
 * oracle it can be measured against. The checksum at the end of the file covers every byte above it,
 * which is how the two runners prove they read the same scenarios.
 */
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';
import { MAX_RANK, MIN_RANK, SUITS, isRemoved, type Card } from '../src/game/cards';
import { type Deck } from '../src/game/deck';
import {
  InvalidAction,
  avoidRoom,
  completeRoom,
  createGameWithDeck,
  engageCard,
  gameStatus,
  score,
  type Game,
  type GameStatus,
} from '../src/game/game';

const FIXTURE = fileURLToPath(new URL('../snes/fixtures/cases.txt', import.meta.url));

/** A card byte is the suit in the high nibble and the rank in the low one. */
const byteOf = (card: Card): string =>
  ((SUITS.indexOf(card.suit) << 4) | card.rank).toString(16).padStart(2, '0');

const cardsOf = (words: readonly string[], field: string, name: string): Card[] => {
  if (words[0] === 'none') {
    return [];
  }
  return words.map((word) => {
    if (!/^[0-9a-f]{2}$/.test(word)) {
      throw new Error(`${name}: ${field} lists ${word}, which is not a card byte`);
    }
    const byte = Number.parseInt(word, 16);
    const suit = SUITS[byte >> 4];
    const rank = byte & 0x0f;
    if (suit === undefined || rank < MIN_RANK || rank > MAX_RANK || isRemoved({ suit, rank })) {
      throw new Error(`${name}: ${field} has ${word}, which is no card of a Scoundrel deck`);
    }
    return { suit, rank };
  });
};

const wordsOf = (line: string): string[] =>
  line
    .trim()
    .split(/\s+/)
    .filter((word) => word !== '');

type Action = {
  readonly kind: 'engage' | 'avoid' | 'complete';
  readonly card?: Card;
  readonly useWeapon: boolean;
  readonly refused: boolean;
  readonly raw: string;
};

interface Case {
  readonly name: string;
  deck: Deck;
  readonly actions: Action[];
  /** The state the rules have to be in afterwards, as the tool wrote it. */
  readonly expect: Map<string, string[]>;
}

const parse = (text: string): { cases: Case[]; checksum: string; body: string } => {
  const lines = text.split('\n');
  const cases: Case[] = [];
  const body: string[] = [];
  let checksum = '';
  let current: Case | undefined;
  for (const [index, line] of lines.entries()) {
    const where = `line ${index + 1}`;
    if (line.trim() === '') {
      continue;
    }
    if (wordsOf(line)[0] === 'checksum') {
      checksum = wordsOf(line)[1] ?? '';
      break;
    }
    body.push(line);
    if (line.trimStart().startsWith('#')) {
      continue;
    }
    const keyword = wordsOf(line)[0];
    if (keyword === 'case') {
      current = {
        name: wordsOf(line).slice(1).join(' '),
        deck: [],
        actions: [],
        expect: new Map<string, string[]>(),
      };
      cases.push(current);
      continue;
    }
    if (current === undefined) {
      throw new Error(`${where}: ${line.trim()} is outside every case`);
    }
    current = parseCaseBody(current, line, where);
  }
  return { cases, checksum, body: `${body.join('\n')}\n` };
};

/** One line of a case's body: the deck it deals from, an action, an expectation, or the end of it. */
const parseCaseBody = (current: Case, line: string, where: string): Case | undefined => {
  const words = wordsOf(line);
  switch (words[0]) {
    case 'deck':
      current.deck = cardsOf(words.slice(1), 'deck', current.name);
      return current;
    case 'end':
      return undefined;
    case 'expect':
      current.expect.set(words[1], words.slice(2));
      return current;
    case 'engage':
    case 'avoid':
    case 'complete':
      current.actions.push(parseAction(line, current.name));
      return current;
    default:
      throw new Error(`${where}: ${words[0]} is neither an action, an expectation nor a case`);
  }
};

const parseAction = (line: string, name: string): Action => {
  const words = wordsOf(line);
  const arrow = words.indexOf('->');
  const refusal = arrow < 0 ? 'accepted' : words.slice(arrow + 1).join(' ');
  if (refusal !== 'accepted' && refusal !== 'refused') {
    throw new Error(
      `${name}: ${line.trim()} promises ${refusal}, and actions are accepted or refused`,
    );
  }
  const action = arrow < 0 ? words : words.slice(0, arrow);
  if (action[0] === 'engage') {
    const useWeapon =
      action[2] === 'with-weapon' ? true : action[2] === 'no-weapon' ? false : undefined;
    if (useWeapon === undefined) {
      throw new Error(
        `${name}: engage ${action[1]} says ${action[2]}, not with-weapon or no-weapon`,
      );
    }
    return {
      kind: 'engage',
      card: cardsOf([action[1]], 'action', name)[0],
      useWeapon,
      refused: refusal === 'refused',
      raw: line,
    };
  }
  if (action[0] === 'avoid' || action[0] === 'complete') {
    return { kind: action[0], useWeapon: false, refused: refusal === 'refused', raw: line };
  }
  throw new Error(`${name}: ${action[0]} is not an action`);
};

const FNV_OFFSET = 14695981039346656037n;
const FNV_PRIME = 1099511628211n;
const MASK_64 = (1n << 64n) - 1n;

const checksumOf = (bytes: Uint8Array): string => {
  let hash = FNV_OFFSET;
  for (const byte of bytes) {
    hash = ((hash ^ BigInt(byte)) * FNV_PRIME) & MASK_64;
  }
  return hash.toString(16).padStart(16, '0');
};

const { cases, checksum, body } = parse(readFileSync(FIXTURE, 'utf8'));

describe('the shared scenarios agree with themselves', () => {
  it('carries a checksum over every byte of it', () => {
    expect(checksum).toMatch(/^[0-9a-f]{16}$/);
    expect(checksumOf(Buffer.from(body, 'utf8'))).toBe(checksum);
  });

  it('is entirely made of cases this test can replay', () => {
    expect(cases.length).toBeGreaterThan(0);
    for (const fixtureCase of cases) {
      expect(fixtureCase.name).toBeTruthy();
      expect(fixtureCase.expect.size).toBe(10);
    }
  });
});

/** An empty list is spelled `none` in the fixtures, which is what the C runner reads too. */
const listOf = (cards: readonly Card[]): string[] =>
  cards.length === 0 ? ['none'] : cards.map(byteOf);

const stateOf = (game: Game): Map<string, string[]> =>
  new Map<string, string[]>([
    ['deck', listOf(game.dungeon.deck)],
    ['room', listOf(game.dungeon.room)],
    ['engaged', listOf(game.dungeon.engaged)],
    ['health', [String(game.player.health)]],
    ['weapon', [game.player.weapon === undefined ? '00' : byteOf(game.player.weapon.card)]],
    ['attached', listOf(game.player.weapon?.attached ?? [])],
    ['status', [gameStatus(game) as GameStatus]],
    ['score', [String(score(game))]],
    ['avoided', [game.dungeon.lastRoomAvoided ? 'yes' : 'no']],
    ['potion-drunk', [game.potionDrunk ? 'yes' : 'no']],
  ]);

describe('the shared scenarios', () => {
  for (const fixtureCase of cases) {
    it(fixtureCase.name, () => {
      let game = createGameWithDeck(fixtureCase.deck);
      for (const action of fixtureCase.actions) {
        const apply = (): Game =>
          action.kind === 'engage'
            ? engageCard(game, action.card as Card, { useWeapon: action.useWeapon })
            : action.kind === 'avoid'
              ? avoidRoom(game)
              : completeRoom(game);
        if (action.refused) {
          expect(apply).toThrow(InvalidAction);
        } else {
          game = apply();
        }
      }

      expect(Object.fromEntries(stateOf(game))).toEqual(Object.fromEntries(fixtureCase.expect));
    });
  }
});
