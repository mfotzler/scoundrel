/**
 * Web UI: drives the game logic module (`src/game`) in the browser, rendering
 * dungeon rooms as cards the player taps, and keeping finished runs in a
 * leaderboard stored in localStorage. It holds no game rules of its own.
 */

import {
  ENGAGEMENTS_PER_ROOM,
  InvalidAction,
  MAX_HEALTH,
  avoidRoom,
  canAvoidRoom,
  cardKind,
  cardValue,
  completeRoom,
  createGame,
  createRandom,
  engageCard,
  formatCard,
  gameStatus,
  score,
  type Card,
  type FightOptions,
  type Game,
} from '../../game/index.js';
import { KIND_LABELS, cardEffect, cardFace, previewFight, weaponStatus } from './display.js';
import { engagementMessages, scoreLine, statusMessage } from './messages.js';
import {
  clearLeaderboard,
  formatWhen,
  readLeaderboard,
  recordRun,
  type LeaderboardEntry,
} from './leaderboard.js';
import { dropSavedRun, readSavedRun, saveRun } from './save.js';
import { applyTheme, readTheme, toggleTheme, themeLabel } from './theme.js';
import { openCart } from '../emulator/host.js';
import { keysHint, padKey, Pads } from '../emulator/pads.js';

/** The seed the shuffle is dealt with stays under 32 bits, the size of its generator. */
const RANDOM_SEED_LIMIT = 2 ** 31;
const LOG_LINES = 8;
const SVG_NS = 'http://www.w3.org/2000/svg';

/** The leaderboard's backend: the browser's own storage, no server involved. */
const storage = localStorage;

const require = (id: string): HTMLElement => {
  const element = document.getElementById(id);
  if (element === null) {
    throw new Error(`The page is missing #${id}.`);
  }
  return element;
};

const dom = {
  health: require('health'),
  healthBar: require('health-bar') as HTMLDivElement,
  weapon: require('weapon'),
  potion: require('potion'),
  rooms: require('rooms'),
  deck: require('deck'),
  engagedCount: require('engaged-count'),
  room: require('room'),
  engaged: require('engaged'),
  avoid: require('avoid') as HTMLButtonElement,
  log: require('log'),
  themeToggle: require('theme-toggle') as HTMLButtonElement,
  leaderboardList: require('leaderboard-list'),
  newGame: require('new-game') as HTMLButtonElement,
  rules: require('rules') as HTMLButtonElement,
  scores: require('scores') as HTMLButtonElement,
  fight: require('fight') as HTMLDialogElement,
  fightTitle: require('fight-title'),
  fightNote: require('fight-note'),
  fightOptions: require('fight-options'),
  fightCancel: require('fight-cancel') as HTMLButtonElement,
  over: require('over') as HTMLDialogElement,
  overResult: require('over-result'),
  overScore: require('over-score'),
  overNewGame: require('over-new-game') as HTMLButtonElement,
  overScores: require('over-scores') as HTMLButtonElement,
  overBack: require('over-back') as HTMLButtonElement,
  leaderboardDialog: require('leaderboard') as HTMLDialogElement,
  leaderboardClear: require('leaderboard-clear') as HTMLButtonElement,
  leaderboardClose: require('leaderboard-close') as HTMLButtonElement,
  emulator: require('emulator') as HTMLButtonElement,
  emulatorDialog: require('emulator-dialog') as HTMLDialogElement,
  emulatorNote: require('emulator-note'),
  emulatorOptions: require('emulator-options'),
  emulatorCancel: require('emulator-cancel') as HTMLButtonElement,
  emulatorFrame: require('emulator-frame') as HTMLCanvasElement,
};

let game: Game | undefined;
let roomsCleared = 0;
/** A cartridge the page is running: its label, and how to stop its loop. */
let playing: { label: string; stop: () => void } | undefined;

/** Shows lines in the log, oldest first, newest on top, oldest dropped off. */
const say = (lines: readonly string[]): void => {
  for (const line of lines) {
    const item = document.createElement('li');
    item.textContent = line;
    dom.log.prepend(item);
    while (dom.log.childElementCount > LOG_LINES) {
      const oldest = dom.log.lastElementChild;
      if (oldest === null) {
        break;
      }
      oldest.remove();
    }
  }
};

/** The leaderboard screen: each score with the date and time it was earned. */
const renderLeaderboard = (): void => {
  const entries = readLeaderboard(storage);
  dom.leaderboardList.textContent = '';
  if (entries.length === 0) {
    const empty = document.createElement('li');
    empty.className = 'entry-empty';
    empty.textContent = 'No scores yet. Finish a run to fill the board.';
    dom.leaderboardList.append(empty);
    return;
  }
  for (const [rank, entry] of entries.entries()) {
    const item = document.createElement('li');
    item.className = 'entry';
    const rankSpan = document.createElement('span');
    rankSpan.className = 'entry-rank';
    rankSpan.textContent = `${rank + 1}.`;
    const scoreSpan = document.createElement('b');
    scoreSpan.className = 'entry-score';
    scoreSpan.textContent = `${entry.score}`;
    const when = document.createElement('time');
    when.className = 'entry-when';
    when.dateTime = entry.at;
    when.textContent = formatWhen(entry.at);
    item.append(rankSpan, scoreSpan, when);
    dom.leaderboardList.append(item);
  }
};

/** The game ended: its score goes on the leaderboard and onto the screen. */
const finish = (current: Game): void => {
  const entry: LeaderboardEntry = { score: score(current), at: new Date().toISOString() };
  recordRun(storage, entry);
  renderLeaderboard();
  dom.overResult.textContent = statusMessage(current);
  dom.overScore.textContent = scoreLine(current);
  dom.over.showModal();
};

const roomCardButton = (card: Card, playing: boolean): HTMLButtonElement => {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = `card card--${cardKind(card)}`;
  button.disabled = !playing;
  button.style.setProperty('--power', String(cardValue(card)));
  const cardType = cardKind(card);
  const art = document.createElementNS(SVG_NS, 'svg');
  art.setAttribute('class', `card-art card-art--${cardType}`);
  art.setAttribute('aria-hidden', 'true');
  const icon = document.createElementNS(SVG_NS, 'use');
  icon.setAttribute('href', `#art-${cardType}`);
  art.append(icon);
  const face = document.createElement('span');
  face.className = 'card-face';
  face.textContent = cardFace(card);
  const effect = document.createElement('span');
  effect.className = 'card-effect';
  effect.textContent = cardEffect(card);
  const kind = document.createElement('span');
  kind.className = 'card-kind';
  kind.textContent = KIND_LABELS[cardKind(card)];
  button.prepend(art);
  button.append(face, effect, kind);
  button.addEventListener('click', () => onCard(card));
  return button;
};

const render = (): void => {
  const current = game;
  if (current === undefined) {
    return;
  }
  const playing = gameStatus(current) === 'playing';
  // Graphical health bar: fill width based on health relative to max health.
  const healthPercent = (current.player.health / MAX_HEALTH) * 100;
  dom.healthBar.style.setProperty('--fill', String(healthPercent) + '%');
  dom.health.textContent = `♥ ${current.player.health}/${MAX_HEALTH}`;
  dom.weapon.textContent = weaponStatus(current.player.weapon);
  dom.potion.textContent = current.potionDrunk ? '♥ potion used' : '♥ potion free';
  dom.rooms.textContent = `rooms ${roomsCleared}`;
  dom.deck.textContent = `deck ${current.dungeon.deck.length}`;
  dom.engagedCount.textContent = `${current.dungeon.engaged.length}/${ENGAGEMENTS_PER_ROOM} engaged`;

  dom.room.textContent = '';
  for (const card of current.dungeon.room) {
    dom.room.append(roomCardButton(card, playing));
  }
  dom.engaged.hidden = current.dungeon.engaged.length === 0;
  dom.engaged.textContent = current.dungeon.engaged.map((card) => cardFace(card)).join('  ');

  dom.avoid.disabled = !canAvoidRoom(current);
  dom.avoid.title =
    current.dungeon.engaged.length > 0
      ? 'You engaged a card of this room: complete it.'
      : current.dungeon.lastRoomAvoided
        ? 'You may not avoid a room after avoiding one.'
        : '';

  if (playing) {
    saveRun(storage, current, roomsCleared);
  } else {
    dropSavedRun(storage);
  }
};

/** Engages a card, reports what it did, and completes the room after the third. */
const engage = (card: Card, options: FightOptions): void => {
  const current = game;
  if (current === undefined) {
    return;
  }
  try {
    let next = engageCard(current, card, options);
    say(engagementMessages(current, next, card));
    if (gameStatus(next) !== 'playing') {
      game = next;
      render();
      finish(next);
      return;
    }
    if (next.dungeon.engaged.length === ENGAGEMENTS_PER_ROOM) {
      next = completeRoom(next);
      roomsCleared += 1;
      say(['Room completed. A new room is dealt.']);
    }
    game = next;
    render();
  } catch (error) {
    say([error instanceof InvalidAction ? error.message : 'Cannot engage that card.']);
  }
};

/** Monsters are fought with the equipped weapon or not, with damage previews. */
const openFightSheet = (card: Card): void => {
  const current = game;
  if (current === undefined) {
    return;
  }
  const preview = previewFight(current.player, card);
  const equipped = current.player.weapon;
  dom.fightTitle.textContent = `Fight ${formatCard(card)}?`;
  dom.fightNote.textContent =
    preview.withWeapon === undefined && equipped !== undefined
      ? `Your ${formatCard(equipped.card)} cannot be used against ${formatCard(card)}.`
      : '';
  dom.fightOptions.textContent = '';
  const choices: Array<[string, FightOptions]> = [];
  if (preview.withWeapon !== undefined && equipped !== undefined) {
    choices.push([
      `Fight with ${cardFace(equipped.card)}: take ${preview.withWeapon} damage`,
      { useWeapon: true },
    ]);
  }
  choices.push([`Without a weapon: take ${preview.withoutWeapon} damage`, { useWeapon: false }]);
  for (const [label, options] of choices) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'big';
    button.textContent = label;
    button.addEventListener('click', () => {
      dom.fight.close();
      engage(card, options);
    });
    dom.fightOptions.append(button);
  }
  dom.fight.showModal();
};

/** Thinking better of it: the fight sheet closes without engaging anything. */
dom.fightCancel.addEventListener('click', () => dom.fight.close());

const onCard = (card: Card): void => {
  const current = game;
  if (current === undefined || gameStatus(current) !== 'playing') {
    return;
  }
  if (cardKind(card) === 'monster') {
    openFightSheet(card);
    return;
  }
  engage(card, { useWeapon: false });
};

/** Deals a new dungeon. Its seed stays random: scores are only ever earned on this device. */
const start = (): void => {
  roomsCleared = 0;
  game = createGame(createRandom(Math.floor(Math.random() * RANDOM_SEED_LIMIT)));
  dom.over.close();
  say(['A new dungeon is dealt.']);
  render();
};

const openLeaderboardDialog = (): void => {
  renderLeaderboard();
  dom.leaderboardDialog.showModal();
};

dom.avoid.addEventListener('click', () => {
  const current = game;
  if (current === undefined) {
    return;
  }
  try {
    game = avoidRoom(current);
    say(['Room avoided. Its cards go to the bottom of the deck.']);
  } catch (error) {
    say([error instanceof InvalidAction ? error.message : 'Cannot avoid the room.']);
  }
  render();
});

dom.newGame.addEventListener('click', start);
dom.rules.addEventListener('click', () => window.location.assign('rules.html'));

dom.scores.addEventListener('click', openLeaderboardDialog);
dom.leaderboardClear.addEventListener('click', () => {
  clearLeaderboard(storage);
  renderLeaderboard();
});
dom.leaderboardClose.addEventListener('click', () => dom.leaderboardDialog.close());

dom.overNewGame.addEventListener('click', () => {
  dom.over.close();
  start();
});
dom.overScores.addEventListener('click', openLeaderboardDialog);
dom.overBack.addEventListener('click', () => dom.over.close());

/** A console port the site actually serves. `web/emulators/manifest.json` is the only
 * source: the page never offers a cart that was not built and measured, and it learns
 * the label, the path and the size from that file rather than hard-coding a number
 * it would be stale the moment the cart is rebuilt. */
type ServedPort = { port: string; label: string; url: string; bytes: number };

const isServedPort = (value: unknown): value is ServedPort =>
  typeof value === 'object' &&
  value !== null &&
  typeof (value as { url?: unknown }).url === 'string' &&
  typeof (value as { label?: unknown }).label === 'string' &&
  typeof (value as { bytes?: unknown }).bytes === 'number';

const readPorts = async (): Promise<ServedPort[]> => {
  try {
    const response = await fetch('emulators/manifest.json');
    if (!response.ok) {
      return [];
    }
    const manifest = JSON.parse(await response.text()) as { served?: unknown[] };
    return (manifest.served ?? []).filter(isServedPort);
  } catch {
    return [];
  }
};

const formatBytes = (bytes: number): string =>
  bytes >= 1024 * 1024
    ? `${(bytes / (1024 * 1024)).toFixed(1)} MB`
    : `${Math.round(bytes / 1024)} KB`;

const putCartridgeAway = (): void => {
  const current = playing;
  if (current === undefined) {
    return;
  }
  current.stop();
  playing = undefined;
  document.body.classList.remove('emulator');
  say([`${current.label}: the cartridge is put away, the web game is where you left it.`]);
};

/** Runs a cartridge. The page supplies only a clock, a keyboard and a canvas: every
 * rule, every pixel and every sound is the ROM's own. The frame is copied as the
 * cart drew it, border and all, which for the Game Gear means the 8 pixels of black
 * its frame carries — see `contentBox` in the manifest. */
const playCartridge = (port: ServedPort): void => {
  void fetch(port.url)
    .then((response) =>
      response.ok
        ? response.arrayBuffer()
        : Promise.reject(new Error(`the cart is not on this device (HTTP ${response.status})`)),
    )
    .then((bytes) => openCart(bytes))
    .then((cart) => {
      dom.emulatorFrame.width = cart.width;
      dom.emulatorFrame.height = cart.height;
      const surface = dom.emulatorFrame.getContext('2d');
      if (surface === null) {
        throw new Error('no 2d canvas to draw the frame on');
      }
      cart.init();
      const pads = new Pads(port.port);
      let stopped = false;
      let frame = 0;
      let last = 0;
      const step = (now: number): void => {
        if (stopped) {
          return;
        }
        frame += 1;
        cart.writeTime(frame, now, last === 0 ? 1000 / 60 : now - last);
        last = now;
        cart.press(pads.bits());
        cart.render();
        const image = surface.createImageData(cart.width, cart.height);
        image.data.set(cart.pixels());
        surface.putImageData(image, 0, 0);
        window.requestAnimationFrame(step);
      };
      const press = (event: KeyboardEvent): void => {
        if (event.key === 'Escape') {
          putCartridgeAway();
          return;
        }
        pads.press(padKey(event));
      };
      const lift = (event: KeyboardEvent): void => {
        pads.release(padKey(event));
      };
      window.addEventListener('keydown', press);
      window.addEventListener('keyup', lift);
      window.requestAnimationFrame(step);
      playing = {
        label: port.label,
        stop: () => {
          stopped = true;
          window.removeEventListener('keydown', press);
          window.removeEventListener('keyup', lift);
        },
      };
      document.body.classList.add('emulator');
      say([
        `${port.label}: a ${formatBytes(port.bytes)} cartridge is running.`,
        keysHint(port.port),
        'The menu button again, or Escape, puts the cartridge away.',
      ]);
    })
    .catch((error: unknown) => {
      say([
        `${port.label}: cannot run here (${error instanceof Error ? error.message : 'no reason given'}).`,
      ]);
    });
};

/** Which cartridge: asked as a question the page already knows how to ask, one
 * button per option, only the options the manifest lists. */
const openCartridgePicker = (): void => {
  void readPorts().then((ports) => {
    if (ports.length === 0) {
      say(['No cartridge is on this device: this site was built without them.']);
      return;
    }
    dom.emulatorOptions.textContent = '';
    for (const port of ports) {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'big';
      button.textContent = `${port.label} (${formatBytes(port.bytes)})`;
      button.addEventListener('click', () => {
        dom.emulatorDialog.close();
        playCartridge(port);
      });
      dom.emulatorOptions.append(button);
    }
    dom.emulatorNote.textContent =
      'The port plays the same game on its own silicon, inside an emulator compiled for the browser. Nothing is translated: what you see is the frame the hardware would show.';
    dom.emulatorDialog.showModal();
  });
};

dom.emulator.addEventListener('click', () => {
  if (playing !== undefined) {
    putCartridgeAway();
    return;
  }
  openCartridgePicker();
});
dom.emulatorCancel.addEventListener('click', () => dom.emulatorDialog.close());

const boot = (): void => {
  // Apply the stored theme (dark or light) to the document body.
  const theme = readTheme(storage);
  applyTheme(theme, document.body);
  dom.themeToggle.setAttribute('aria-label', themeLabel(theme));
  renderLeaderboard();
  if ('serviceWorker' in navigator) {
    window.addEventListener('load', () => {
      void navigator.serviceWorker.register('sw.js').catch(() => undefined);
    });
  }
  const saved = readSavedRun(storage);
  if (saved === undefined) {
    start();
    return;
  }
  game = saved.game;
  roomsCleared = saved.roomsCleared;
  say(['The dungeon picks up where you left it.']);
  render();
};

// Theme toggle: flips the theme and updates the accessible name.
dom.themeToggle.addEventListener('click', () => {
  const next = toggleTheme(storage, document.body);
  dom.themeToggle.setAttribute('aria-label', themeLabel(next));
});

boot();
