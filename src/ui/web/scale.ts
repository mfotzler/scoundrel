/**
 * Scale module: decides how large a cartridge's frame is drawn, in whole multiples
 * of the pixels the cart drew. Whole, because `image-rendering: pixelated` cannot make
 * a half pixel: a frame 160 px wide shown at 320 px is two pixels, and at 354 px some
 * cart pixels are two CSS pixels wide and some are three.
 *
 * The default is `fit`: the largest whole multiple the room the page leaves can take.
 * That is what makes the same 160x144 Game Boy frame 2x in the room a phone leaves
 * and 5x in the room a desktop leaves — the numbers `tests/web-scale.test.ts` holds
 * for the rooms 366x520 and 1416x800 — and it is why the old fixed 32rem cap read
 * as too small the moment the display was big. A size the player asks for is persisted
 * under a versioned key, like the theme's and the leaderboard's, and is clamped to
 * what the room can take, so "6x" on a phone draws 2x rather than a frame the player
 * would have to scroll.
 *
 * `MAX_SCALE` is a ceiling the page imposes on itself so a 160x144 frame never runs
 * past 960x864 on a large display, pushing the page's own log off the screen. It is a
 * choice, not a measurement: no display is measured here, and nothing in this file
 * computes a room; the room is measured from the live page by `roomLeft` in
 * `src/ui/web/index.ts` and passed in.
 */

import { type KeyValueStorage } from './leaderboard.js';

/** The size the player picked, versioned like the save's and the leaderboard's. */
export const SCALE_KEY = 'scoundrel.scale.v1';

/** The ceiling this page applies to a size, whether it was fitted or asked for. */
export const MAX_SCALE = 6;

/** `fit` is "as large as this screen takes"; a number is a size the player asked for. */
export type ScaleChoice = 'fit' | number;

/** What a size key does to the frame: smaller, larger, or back to fitting. */
export type SizeAction = 'smaller' | 'larger' | 'fit';

/** The frame in the pixels the cart drew: `openCart` reports these, so nothing here
 * repeats the `screen` numbers from `web/emulators/manifest.json`. */
export type FrameSize = { width: number; height: number };

/** The room the page leaves for that frame, in CSS pixels. */
export type Room = { width: number; height: number };

/**
 * The keys the page listens for while a cartridge is running. None of them is a pad
 * key on either served port, and that is a claim, not an assumption: a key that were
 * both would send a button bit to the cart every time the player resized the frame.
 * The check is in `tests/web-scale.test.ts`, against `boundKeys` and `bitFor`.
 */
export const sizeKeys: Record<string, SizeAction> = {
  '-': 'smaller',
  '=': 'larger',
  '0': 'fit',
};

/** The line that tells the player how to change the frame. It names every key in
 * `sizeKeys` and no other key; both halves are tested, as the pad hint's are. */
export const sizeHint =
  'Frame: press - for a smaller frame, = for a larger one, or 0 for a frame that fits this screen';

const clampScale = (value: number): number =>
  Math.min(MAX_SCALE, Math.max(1, Math.floor(Number.isFinite(value) ? value : 1)));

/** Reads the stored size, defaulting to `fit`: the largest the screen takes, which is
 * what a first-time player on any display wants. Anything that is not a whole number
 * between 1 and `MAX_SCALE` is treated as no stored size. */
export function readScale(storage: KeyValueStorage): ScaleChoice {
  const stored = storage.getItem(SCALE_KEY);
  if (stored === null) {
    return 'fit';
  }
  const asked = Number(stored);
  return Number.isInteger(asked) && asked >= 1 && asked <= MAX_SCALE ? asked : 'fit';
}

/** Stores a size. An out-of-range number is stored clamped, so a stale large value
 * left by a bigger screen does not sit in storage claiming something else. */
export function writeScale(storage: KeyValueStorage, choice: ScaleChoice): void {
  storage.setItem(SCALE_KEY, choice === 'fit' ? 'fit' : String(clampScale(choice)));
}

/**
 * The largest whole multiple of a frame that fits a room, and 1 when none of it does:
 * a frame too big for the room is drawn too big and the page scrolls rather than
 * shrinking to a fractional scale. `min(100vw, …)` in `web/styles.css` is the last
 * guard on that. A room of no size, or a frame of no size, still answers 1.
 */
export function largestFitting(frame: FrameSize, room: Room): number {
  const across = Math.floor(Math.max(0, room.width) / Math.max(1, frame.width));
  const down = Math.floor(Math.max(0, room.height) / Math.max(1, frame.height));
  return Math.min(MAX_SCALE, Math.max(1, Math.min(across, down)));
}

/** The scale to draw at. A size the player asked for wins, up to what the room takes;
 * `fit` asks the room. */
export function scaleFor(frame: FrameSize, room: Room, choice: ScaleChoice): number {
  const cap = largestFitting(frame, room);
  return choice === 'fit' ? cap : Math.min(cap, clampScale(choice));
}

/** What a key does, or nothing at all when it is not a size key. */
export function sizeAction(key: string): SizeAction | undefined {
  return Object.hasOwn(sizeKeys, key) ? sizeKeys[key] : undefined;
}

/**
 * The line the page writes about a frame it has drawn. It says the scale, the size in
 * CSS pixels, and whether the room or the player decided it — including when the
 * player asked for more than the room can take, which is the one case where what
 * they asked for is not what they got.
 */
export function sizeLine(frame: FrameSize, room: Room, choice: ScaleChoice): string {
  const scale = scaleFor(frame, room, choice);
  const drawn = `${scale}x (${frame.width * scale}x${frame.height * scale} px)`;
  if (choice === 'fit') {
    return `${drawn}: the largest this screen takes`;
  }
  const asked = clampScale(choice);
  const cap = largestFitting(frame, room);
  if (asked > cap) {
    return `${drawn}: the most this screen takes, you asked for ${asked}x`;
  }
  return `${drawn}: as asked`;
}

/** Steps the stored choice: the two arrows move by one from what is on screen, `0`
 * hands the size back to the screen. Growing while `fit` changes nothing, because a
 * fitted frame is already the largest this screen takes — which is what the line the
 * page then writes says. A stepped value may exceed what the current room takes, and
 * `scaleFor` clamps at draw time: a window made larger later gives back the size that
 * was asked for. */
export function stepScale(
  choice: ScaleChoice,
  action: SizeAction,
  frame: FrameSize,
  room: Room,
): ScaleChoice {
  if (action === 'fit') {
    return 'fit';
  }
  if (choice === 'fit' && action === 'larger') {
    return 'fit';
  }
  return clampScale(scaleFor(frame, room, choice) + (action === 'larger' ? 1 : -1));
}
