#!/usr/bin/env node
/**
 * Regenerates the expected states of the shared scenarios from the TypeScript rules.
 *
 * A case is written by hand: its deck order, its actions, and the `-> refused` markers saying which
 * of them the rules are expected to refuse. The expected state after them is not: this tool replays
 * the actions against the rules and writes the state down, so that the C runner (tests/fixture_runner.c)
 * and the TypeScript test (tests/snes-fixtures.test.ts) have one oracle to agree with.
 *
 * The checksum at the end of the file covers every byte above it, which is how both runners prove
 * they parsed the same file. The tool writes that line too.
 *
 * Needs the compiled rules: npm run build.
 */

import { readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { MAX_RANK, MIN_RANK, SUITS, isRemoved } from '../../dist/game/cards.js';
import { InvalidAction } from '../../dist/game/dungeon.js';
import {
  avoidRoom,
  completeRoom,
  createGameWithDeck,
  engageCard,
  gameStatus,
  score,
} from '../../dist/game/game.js';

const FIXTURE = fileURLToPath(new URL('../fixtures/cases.txt', import.meta.url));
/** The C deck is a fixed 44 card array, so a fixture deck longer than that has no C runner. */
const MAX_DECK = 44;

const FNV_OFFSET = 14695981039346656037n;
const FNV_PRIME = 1099511628211n;
const MASK_64 = (1n << 64n) - 1n;

const checksumOf = (bytes) => {
  let hash = FNV_OFFSET;
  for (const byte of bytes) {
    hash = ((hash ^ BigInt(byte)) * FNV_PRIME) & MASK_64;
  }
  return hash.toString(16).padStart(16, '0');
};

const wordsOf = (line) =>
  line
    .trim()
    .split(/\s+/)
    .filter((word) => word !== '');

const hexOf = (card) => ((SUITS.indexOf(card.suit) << 4) | card.rank).toString(16).padStart(2, '0');
const listOf = (cards) => (cards.length === 0 ? 'none' : cards.map(hexOf).join(' '));

const bytesOf = (words, field, where) => {
  if (words.length === 1 && words[0] === 'none') {
    return [];
  }
  return words.map((word) => {
    if (!/^[0-9a-f]{2}$/.test(word)) {
      throw new Error(`${where}: ${field} lists ${word}, which is not a card byte`);
    }
    return Number.parseInt(word, 16);
  });
};

/** Cards are one byte each: the suit in the high nibble, the rank in the low one. */
const cardOfByte = (byte, field, where) => {
  const suit = SUITS[byte >> 4];
  const rank = byte & 0x0f;
  if (suit === undefined || rank < MIN_RANK || rank > MAX_RANK) {
    throw new Error(`${where}: ${field} has ${byte.toString(16)}, which is not a card`);
  }
  const card = { suit, rank };
  if (isRemoved(card)) {
    throw new Error(`${where}: ${field} has ${byte.toString(16)}, a card no Scoundrel deck deals`);
  }
  return card;
};

const cardsOfBytes = (bytes, field, where) => bytes.map((byte) => cardOfByte(byte, field, where));

const parseDeck = (line, name) => {
  const bytes = bytesOf(wordsOf(line).slice(1), 'deck', name);
  if (bytes.length > MAX_DECK) {
    throw new Error(`${name}: its deck is ${bytes.length} cards, and the C deck holds ${MAX_DECK}`);
  }
  return cardsOfBytes(bytes, 'deck', name);
};

const parseAction = (line, name) => {
  const words = wordsOf(line);
  const arrow = words.indexOf('->');
  const refusal = arrow < 0 ? 'accepted' : words.slice(arrow + 1).join(' ');
  if (refusal !== 'accepted' && refusal !== 'refused') {
    throw new Error(
      `${name}: ${line.trim()} promises ${refusal}, and actions are accepted or refused`,
    );
  }
  const action = arrow < 0 ? words : words.slice(0, arrow);
  switch (action[0]) {
    case 'engage': {
      const card = cardOfByte(Number.parseInt(action[1], 16), 'action', name);
      const useWeapon =
        action[2] === 'with-weapon' ? true : action[2] === 'no-weapon' ? false : undefined;
      if (useWeapon === undefined) {
        throw new Error(
          `${name}: ${action[0]} ${action[1]} says ${action[2]}, and not with-weapon or no-weapon`,
        );
      }
      return { kind: 'engage', card, useWeapon, refused: refusal === 'refused', raw: line };
    }
    case 'avoid':
    case 'complete':
      return {
        kind: action[0],
        card: undefined,
        useWeapon: false,
        refused: refusal === 'refused',
        raw: line,
      };
    default:
      throw new Error(`${name}: ${action[0]} is not an action`);
  }
};

/** Splits the file into the header comments, kept as they are, and the cases, rewritten here. */
const parseFixture = (text) => {
  const lines = text.split('\n');
  const header = [];
  const cases = [];
  let current = undefined;
  for (const [index, line] of lines.entries()) {
    const name = `line ${index + 1}`;
    if (line.trim() === '') {
      continue;
    }
    if (line.trimStart().startsWith('#')) {
      if (current === undefined) {
        header.push(line);
      } else {
        current.comments.push(line);
      }
      continue;
    }
    const keyword = wordsOf(line)[0];
    if (keyword === 'checksum') {
      continue;
    }
    if (keyword === 'case') {
      current = {
        name: wordsOf(line).slice(1).join(' '),
        deck: undefined,
        actions: [],
        comments: [],
      };
      cases.push(current);
      continue;
    }
    if (current === undefined) {
      throw new Error(`${name}: ${line.trim()} is outside every case`);
    }
    if (keyword === 'deck') {
      current.deck = parseDeck(line, current.name);
      current.rawDeck = line;
      continue;
    }
    if (keyword === 'end') {
      current = undefined;
      continue;
    }
    if (keyword === 'expect') {
      continue;
    }
    if (keyword === 'engage' || keyword === 'avoid' || keyword === 'complete') {
      current.actions.push(parseAction(line, current.name));
      continue;
    }
    throw new Error(`${name}: ${keyword} is neither an action, an expectation nor a case`);
  }
  return { header, cases: cases.filter((fixtureCase) => fixtureCase !== undefined) };
};

const applyAction = (game, action) => {
  switch (action.kind) {
    case 'engage':
      return engageCard(game, action.card, { useWeapon: action.useWeapon });
    case 'avoid':
      return avoidRoom(game);
    case 'complete':
      return completeRoom(game);
  }
};

/** Applies the actions, and proves each one is refused exactly when the case says it is. */
const replay = (fixtureCase) => {
  let game = createGameWithDeck(fixtureCase.deck);
  for (const action of fixtureCase.actions) {
    let outcome;
    try {
      outcome = { refused: false, game: applyAction(game, action) };
    } catch (error) {
      if (!(error instanceof InvalidAction)) {
        throw error;
      }
      outcome = { refused: true, game };
    }
    if (outcome.refused !== action.refused) {
      const expected = action.refused ? 'refused' : 'accepted';
      throw new Error(`${fixtureCase.name}: ${action.raw.trim()} was not ${expected}`);
    }
    game = outcome.game;
  }
  return game;
};

/** The state the rules have to be in after the case, in one canonical order. */
const expectationsOf = (game) => [
  `expect deck ${listOf(game.dungeon.deck)}`,
  `expect room ${listOf(game.dungeon.room)}`,
  `expect engaged ${listOf(game.dungeon.engaged)}`,
  `expect health ${game.player.health}`,
  `expect weapon ${game.player.weapon === undefined ? '00' : hexOf(game.player.weapon.card)}`,
  `expect attached ${listOf(game.player.weapon?.attached ?? [])}`,
  `expect status ${gameStatus(game)}`,
  `expect score ${score(game)}`,
  `expect avoided ${game.dungeon.lastRoomAvoided ? 'yes' : 'no'}`,
  `expect potion-drunk ${game.potionDrunk ? 'yes' : 'no'}`,
];

const serialize = (fixtureCase) => [
  `case ${fixtureCase.name}`,
  fixtureCase.rawDeck.trimEnd(),
  ...fixtureCase.actions.map((action) => action.raw.trimEnd()),
  ...fixtureCase.comments,
  ...expectationsOf(replay(fixtureCase)),
  'end',
];

const main = () => {
  const { header, cases } = parseFixture(readFileSync(FIXTURE, 'utf8'));
  const body = [...header, ...cases.flatMap(serialize)].join('\n');
  const digest = checksumOf(Buffer.from(`${body}\n`, 'utf8'));
  writeFileSync(FIXTURE, `${body}\nchecksum ${digest}\n`);
  console.log(`${cases.length} scenarios replayed against the TypeScript rules`);
};

try {
  main();
} catch (error) {
  console.error(error.message);
  process.exitCode = 1;
}
