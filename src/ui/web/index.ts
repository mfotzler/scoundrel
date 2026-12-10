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
import {
  readScale,
  writeScale,
  scaleFor,
  sizeAction,
  sizeHint,
  sizeLine,
  stepScale,
  type FrameSize,
  type Room,
  type SizeAction,
} from './scale.js';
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

/** Puts one line at the top of the log, oldest dropped off, and hands the element
 * back: a line about a measurement the page has not taken yet can be filled in once
 * it has been, which is how `reportFrame` in `playCartridge` keeps its numbers true
 * instead of describing a page that no longer exists. */
const sayLine = (text: string): HTMLLIElement => {
  const item = document.createElement('li');
  item.textContent = text;
  dom.log.prepend(item);
  while (dom.log.childElementCount > LOG_LINES) {
    const oldest = dom.log.lastElementChild;
    if (oldest === null) {
      break;
    }
    oldest.remove();
  }
  return item;
};

/** Shows lines in the log, oldest first, newest on top, oldest dropped off. */
const say = (lines: readonly string[]): void => {
  for (const line of lines) {
    sayLine(line);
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

/** The room the page leaves a frame, every number read from the live page so a change
 * to `web/styles.css` moves this with it instead of quietly making the frame too large
 * for the room it was fitted to. In emulator mode three things share the viewport with
 * the frame, and each is measured rather than assumed: `main`'s own padding and the
 * gap between its children, the log — a port reports what it is doing there, so a
 * frame that filled the screen would push those lines off it — and the sticky menu
 * bar, which is how the player reaches the button that puts the cartridge away.
 * Width is the one allowance not taken: in emulator mode the frame is let outside
 * `main`'s 46rem column up to the viewport, which is what `min(100vw, …)` in the
 * stylesheet says, and the column is centred, so a wider frame overflows it
 * symmetrically and stays on the page. It is the height that binds for both served
 * frames. The 1px border around the frame needs no allowance of its own:
 * `box-sizing: border-box` is set for every element in that file. The frame's own
 * box is never read: it is what these numbers decide, so reading it would let the
 * page shrink the room towards nothing, frame by frame. */
const roomLeft = (): Room => {
  const host = dom.emulatorFrame.parentElement;
  if (host === null) {
    return { width: window.innerWidth, height: window.innerHeight };
  }
  // A computed length is a string, and `rowGap` spells "normal" when a container
  // has no gap; either way the allowance it asks for is none.
  const allowance = (spelling: string): number => {
    const read = Number.parseFloat(spelling);
    return Number.isFinite(read) ? read : 0;
  };
  // An element the page does not have asks for nothing rather than throwing: the
  // room is a nicety, and a page without one of these still runs a cartridge.
  const chrome = (element: Element | null): number =>
    element === null ? 0 : element.getBoundingClientRect().height;
  const box = window.getComputedStyle(host);
  const page = window.getComputedStyle(document.body);
  const taken =
    allowance(box.paddingTop) +
    allowance(box.paddingBottom) +
    allowance(box.rowGap) +
    allowance(page.rowGap) +
    // The menu bar holds the "Console ports" button as a direct child, so that
    // button's own parent is the bar, and the bar is sticky at the bottom of the
    // page: it is in the flow, and takes its height from the viewport.
    chrome(dom.emulator.parentElement);
  return {
    width: window.innerWidth,
    height: Math.max(1, window.innerHeight - taken - chrome(dom.log)),
  };
};

/** Writes the frame's CSS size and returns the line that says what it drew: the scale,
 * the size in CSS pixels, and whether the room or the player decided it. One
 * measurement answers both, so the frame and the sentence about it cannot drift
 * apart. The stylesheet owns no number of its own beyond the fallback and the
 * guard that a frame never exceeds the viewport (`min(100vw, …)`). Width and
 * height are both written, each a whole multiple of the cart's own pixels, rather
 * than letting one axis be derived from the other. */
const applyFrameSize = (frame: FrameSize): string => {
  const room = roomLeft();
  const choice = readScale(storage);
  const scale = scaleFor(frame, room, choice);
  dom.emulatorFrame.style.setProperty('--frame-w', `${frame.width * scale}px`);
  dom.emulatorFrame.style.setProperty('--frame-h', `${frame.height * scale}px`);
  return sizeLine(frame, room, choice);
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
      // The pixels the cart draws, as it reports them: the frame's size on screen is
      // derived from these, never from the manifest's `screen` numbers.
      const drawn: FrameSize = { width: cart.width, height: cart.height };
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
      /** The page's line about the frame it drew, in one place so resizing the
       * window updates that line instead of adding another: a page being dragged
       * wider fires `resize` many times. The line goes into the log before the
       * size is measured, because its own height is part of the room a frame
       * shares, and the numbers are filled in after that measurement — so the
       * sentence cannot describe a page that is not the one being drawn. */
      let frameLine: HTMLLIElement | undefined;
      const reportFrame = (): void => {
        // The log keeps its last eight lines, so this one may have scrolled away;
        // a detached element would keep being updated invisibly, so it is remade.
        if (!frameLine?.isConnected) {
          frameLine = sayLine('Frame: sizing this screen.');
        }
        frameLine.textContent = `Frame: ${applyFrameSize(drawn)}.`;
      };
      /** `-`, `=` and `0` while the cartridge runs: a frame too small to read is the
       * player's own to fix, and the size they pick is kept for the next cartridge.
       * Stepping uses the room as it is now; what is then drawn uses the room as
       * it is after the line reporting it is on the page. */
      const resizeFrame = (action: SizeAction): void => {
        writeScale(storage, stepScale(readScale(storage), action, drawn, roomLeft()));
        reportFrame();
      };
      const press = (event: KeyboardEvent): void => {
        if (event.key === 'Escape') {
          putCartridgeAway();
          return;
        }
        const action = sizeAction(event.key);
        if (action === undefined) {
          pads.press(padKey(event));
          return;
        }
        // A held key repeats, and a held `-` would walk the frame down to 1x. The pads
        // take repeats as one press of a button by design, so this guard is only here.
        if (!event.repeat) {
          resizeFrame(action);
        }
      };
      const lift = (event: KeyboardEvent): void => {
        pads.release(padKey(event));
      };
      const resized = (): void => {
        reportFrame();
      };
      window.addEventListener('keydown', press);
      window.addEventListener('keyup', lift);
      window.addEventListener('resize', resized);
      window.requestAnimationFrame(step);
      playing = {
        label: port.label,
        stop: () => {
          stopped = true;
          window.removeEventListener('keydown', press);
          window.removeEventListener('keyup', lift);
          window.removeEventListener('resize', resized);
          dom.emulatorFrame.style.removeProperty('--frame-w');
          dom.emulatorFrame.style.removeProperty('--frame-h');
        },
      };
      document.body.classList.add('emulator');
      say([
        `${port.label}: a ${formatBytes(port.bytes)} cartridge is running.`,
        keysHint(port.port),
        sizeHint,
        'The menu button again, or Escape, puts the cartridge away.',
      ]);
      // Sized last: the log is part of the room a frame has to share, so its lines
      // are on the page before the room that fits is measured — and `reportFrame`
      // then says the scale it chose, measured with that sentence on the page too,
      // which is how a first-time player is told the frame is as large as this
      // screen takes and what to press to change it.
      reportFrame();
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
