import { readFile } from 'node:fs/promises';
import { describe, expect, it } from 'vitest';
import {
  largestFitting,
  readScale,
  scaleFor,
  sizeAction,
  sizeHint,
  sizeKeys,
  sizeLine,
  stepScale,
  writeScale,
  MAX_SCALE,
  SCALE_KEY,
  type FrameSize,
} from '../src/ui/web/scale';
import { bitFor, boundKeys } from '../src/ui/emulator/pads';

/** The three served frames, taken from the manifest the page reads rather than written
 * out here: every number below was measured against those pixels, and if the manifest
 * ever names a different screen the numbers stop matching rather than going quiet. */
const web = new URL('../web/', import.meta.url);
const cartsManifest = new URL('emulators/manifest.json', web);

const servedFrames = async (): Promise<Record<string, { width: number; height: number }>> => {
  const manifest = JSON.parse(await readFile(cartsManifest, 'utf8')) as {
    served: Array<{ port: string; screen: { width: number; height: number } }>;
  };
  return Object.fromEntries(manifest.served.map((entry) => [entry.port, entry.screen]));
};

/** `main`'s side gutters, from `padding: 12px 12px 16px` in `web/styles.css`. The
 * widths below are that rule's arithmetic rather than numbers written out here, and
 * the CSS test in this file asserts the rule still says 12px on each side, so this
 * stops being true rather than going quiet if the stylesheet changes its gutters. */
const GUTTERS = 2 * 12;

/**
 * Rooms the page could leave for a frame, in CSS pixels. The widths are a viewport
 * less `GUTTERS`. The heights are assumed, not measured: what the log's lines and
 * `main`'s own padding take from a viewport is measured at runtime by `roomLeft` in
 * `src/ui/web/index.ts`, and no test in this repo runs a browser. What is measured
 * here is this module's answer for a named room.
 */
const ROOMS = {
  // A 390-wide phone's content width; the height is a number chosen for the test,
  // standing in for whatever the log's lines and the menu bar claim from that viewport.
  phone: { width: 390 - GUTTERS, height: 520 },
  laptop: { width: 800 - GUTTERS, height: 476 },
  // A 1440-wide desktop's content width, and the same kind of chosen height.
  desktop: { width: 1440 - GUTTERS, height: 800 },
  postage: { width: 120, height: 90 },
  wall: { width: 3000, height: 2000 },
} satisfies Record<string, { width: number; height: number }>;

/** The storage backend, faked like the leaderboard's and the save's tests do. */
const makeStorage = (): {
  getItem: (key: string) => string | null;
  setItem: (key: string, value: string) => void;
  removeItem: (key: string) => void;
} => {
  const box = new Map<string, string>();
  return {
    getItem: (key) => box.get(key) ?? null,
    setItem: (key, value) => {
      box.set(key, value);
    },
    removeItem: (key) => {
      box.delete(key);
    },
  };
};

/** The rooms this module is asked about, from smaller than either frame to larger
 * than a wall: every number here is a room the page might leave for a frame. */
const ROOM_SWEEP: Array<{ width: number; height: number }> = [];
for (let width = 120; width <= 2400; width += 47) {
  for (let height = 100; height <= 1400; height += 53) {
    ROOM_SWEEP.push({ width, height });
  }
}

/** What one room asks for, and what is wrong with that answer. Reported as a string
 * rather than asserted inside a loop, so the failure names the room. */
const roomProblem = (
  frame: FrameSize,
  room: { width: number; height: number },
): string | undefined => {
  const scale = largestFitting(frame, room);
  const name = `${room.width}x${room.height}`;
  if (!Number.isInteger(scale) || scale < 1 || scale > MAX_SCALE) {
    return `${name}: scale ${scale}`;
  }
  // A scale above 1 was chosen because the room takes it, so the frame fits.
  if (scale > 1 && (frame.width * scale > room.width || frame.height * scale > room.height)) {
    return `${name}: ${scale}x does not fit`;
  }
  return undefined;
};

/** Sweeps those rooms for one frame, and returns what it got wrong. */
const sweptProblems = (frame: FrameSize): string[] =>
  ROOM_SWEEP.map((room) => roomProblem(frame, room)).filter(
    (problem): problem is string => problem !== undefined,
  );

describe('the size a screen takes', () => {
  it('measures the frames the manifest lists, and none other', async () => {
    const frames = await servedFrames();
    expect(Object.keys(frames).sort()).toEqual(['gamegear', 'gb', 'snes']);
    expect(frames['gb']).toEqual({ width: 160, height: 144 });
    expect(frames['gamegear']).toEqual({ width: 256, height: 192 });
    expect(frames['snes']).toEqual({ width: 256, height: 224 });
  });

  it('takes the largest whole multiple that fits, for the three served frames', async () => {
    const frames = await servedFrames();
    // 2x and 1x in a phone's room: the Game Gear's 256 px frame has no second copy
    // across 366 px of width, and the Game Boy's third copy (480 px) does not fit
    // across 366 either, though it would fit twice inside 520 of height. The SNES is
    // the Game Gear's width and 32 px taller, so 1x.
    expect(largestFitting(frames['gb'], ROOMS.phone)).toBe(2);
    expect(largestFitting(frames['gamegear'], ROOMS.phone)).toBe(1);
    expect(largestFitting(frames['snes'], ROOMS.phone)).toBe(1);
    // 3x and 2x in an 800-wide room: height binds both, at 576 px of 476 for the
    // Game Gear and the same 576 for the Game Boy. The SNES is bound by height too —
    // 224*2 = 448 fits 476 and a third copy (672) does not.
    expect(largestFitting(frames['gb'], ROOMS.laptop)).toBe(3);
    expect(largestFitting(frames['gamegear'], ROOMS.laptop)).toBe(2);
    expect(largestFitting(frames['snes'], ROOMS.laptop)).toBe(2);
    // 5x and 4x in a desktop's room: height is what stops the Game Boy at 5, and the
    // Game Gear at 4, not width; the width here is 1440 less the page's gutters. The
    // SNES stops at 3 for the same reason: 224*3 = 672 fits 800, 896 does not.
    expect(largestFitting(frames['gb'], ROOMS.desktop)).toBe(5);
    expect(largestFitting(frames['gamegear'], ROOMS.desktop)).toBe(4);
    expect(largestFitting(frames['snes'], ROOMS.desktop)).toBe(3);
  });

  it('answers 1 rather than a fraction when the room cannot take a frame', async () => {
    const frames = await servedFrames();
    for (const frame of Object.values(frames)) {
      expect(largestFitting(frame, ROOMS.postage)).toBe(1);
      // A room of no size at all is a room, and the answer is still whole.
      expect(largestFitting(frame, { width: 0, height: 0 })).toBe(1);
    }
  });

  it('stops at the ceiling rather than filling a wall', async () => {
    const frames = await servedFrames();
    for (const frame of Object.values(frames)) {
      expect(largestFitting(frame, ROOMS.wall)).toBe(MAX_SCALE);
    }
    expect(MAX_SCALE).toBe(6);
  });

  it('draws no fractional pixel, in any room', async () => {
    const frames = await servedFrames();
    for (const [port, frame] of Object.entries(frames)) {
      expect(sweptProblems(frame), `${port}: ${sweptProblems(frame).join('; ')}`).toEqual([]);
    }
  });
});

describe('a size the player asks for', () => {
  it('is honoured while the room takes it', async () => {
    const frames = await servedFrames();
    const gameBoy = frames['gb'];
    expect(scaleFor(gameBoy, ROOMS.desktop, 3)).toBe(3);
    expect(sizeLine(gameBoy, ROOMS.desktop, 3)).toBe('3x (480x432 px): as asked');
  });

  it('is clamped to the room, and says so, when the room does not take it', async () => {
    const frames = await servedFrames();
    const gameBoy = frames['gb'];
    expect(scaleFor(gameBoy, ROOMS.desktop, 6)).toBe(5);
    expect(sizeLine(gameBoy, ROOMS.desktop, 6)).toBe(
      '5x (800x720 px): the most this screen takes, you asked for 6x',
    );
    expect(scaleFor(gameBoy, ROOMS.phone, 4)).toBe(2);
    expect(sizeLine(gameBoy, ROOMS.phone, 4)).toBe(
      '2x (320x288 px): the most this screen takes, you asked for 4x',
    );
  });

  it('says what the screen decided when it was asked to', async () => {
    const frames = await servedFrames();
    for (const room of [ROOMS.phone, ROOMS.laptop, ROOMS.desktop]) {
      for (const port of ['gb', 'gamegear', 'snes']) {
        // The lines `reportFrame` in `playCartridge` puts in the log, for the rooms
        // the document's table records.
        expect(sizeLine(frames[port], room, 'fit'), `${port} ${room.width}x${room.height}`).toMatch(
          /^(\d+)x \(\d+x\d+ px\): the largest this screen takes$/,
        );
      }
    }
    expect(sizeLine(frames['gb'], ROOMS.laptop, 'fit')).toBe(
      '3x (480x432 px): the largest this screen takes',
    );
    expect(sizeLine(frames['gamegear'], ROOMS.laptop, 'fit')).toBe(
      '2x (512x384 px): the largest this screen takes',
    );
    expect(sizeLine(frames['snes'], ROOMS.laptop, 'fit')).toBe(
      '2x (512x448 px): the largest this screen takes',
    );
    expect(sizeLine(frames['gb'], ROOMS.desktop, 'fit')).toBe(
      '5x (800x720 px): the largest this screen takes',
    );
    expect(sizeLine(frames['gamegear'], ROOMS.desktop, 'fit')).toBe(
      '4x (1024x768 px): the largest this screen takes',
    );
    expect(sizeLine(frames['snes'], ROOMS.desktop, 'fit')).toBe(
      '3x (768x672 px): the largest this screen takes',
    );
  });

  it('never draws smaller than one frame', async () => {
    const frames = await servedFrames();
    for (const frame of Object.values(frames)) {
      for (const asked of [1, 0, -7, 0.5]) {
        expect(scaleFor(frame, ROOMS.postage, asked), `${asked}`).toBe(1);
      }
    }
  });

  it('defaults to fitting the screen, and to fitting it for anything unreadable', () => {
    const storage = makeStorage();
    expect(readScale(storage)).toBe('fit');
    for (const stored of ['', 'banana', '3.5', '0', '-4', '99']) {
      storage.setItem(SCALE_KEY, stored);
      expect(readScale(storage), `${stored} read as something other than fit`).toBe('fit');
    }
  });

  it('round-trips a whole size, and stores a clamped one', () => {
    const storage = makeStorage();
    for (const choice of [1, 2, MAX_SCALE]) {
      writeScale(storage, choice);
      expect(readScale(storage)).toBe(choice);
    }
    writeScale(storage, 99);
    expect(readScale(storage)).toBe(MAX_SCALE);
    writeScale(storage, 'fit');
    expect(readScale(storage)).toBe('fit');
    // The key is versioned like the save's and the leaderboard's.
    expect(SCALE_KEY).toBe('scoundrel.scale.v1');
  });
});

describe('the keys that change it', () => {
  it('steps one from what is on screen', async () => {
    const frames = await servedFrames();
    const gameBoy = frames['gb'];
    expect(stepScale('fit', 'smaller', gameBoy, ROOMS.desktop)).toBe(4);
    expect(stepScale(3, 'larger', gameBoy, ROOMS.desktop)).toBe(4);
    expect(stepScale(1, 'smaller', gameBoy, ROOMS.phone)).toBe(1);
  });

  it('does nothing to a frame that already fits, and says so', async () => {
    const frames = await servedFrames();
    const gameBoy = frames['gb'];
    expect(stepScale('fit', 'larger', gameBoy, ROOMS.desktop)).toBe('fit');
    // The line the page then writes is the honest one: no larger frame fits.
    expect(sizeLine(gameBoy, ROOMS.desktop, 'fit')).toContain('the largest this screen takes');
  });

  it('hands the size back to the screen on 0', () => {
    expect(stepScale(3, 'fit', { width: 160, height: 144 }, ROOMS.desktop)).toBe('fit');
  });

  it('keeps an ask larger than this room, for a room that grows later', async () => {
    const frames = await servedFrames();
    const gameBoy = frames['gb'];
    const asked = stepScale(5, 'larger', gameBoy, ROOMS.desktop);
    expect(asked).toBe(6);
    // Drawn here at the room's 5, and at 6 on a wall-sized window.
    expect(scaleFor(gameBoy, ROOMS.desktop, asked)).toBe(5);
    expect(scaleFor(gameBoy, ROOMS.wall, asked)).toBe(6);
  });

  it('binds no key a cartridge has a button for', async () => {
    const frames = await servedFrames();
    for (const port of Object.keys(frames)) {
      for (const key of Object.keys(sizeKeys)) {
        // A key that were both a size key and a pad key would send a button bit to
        // the cart every time the player resized the frame.
        expect(bitFor(port, key), `${port} ${key}`).toBe(0);
        expect(boundKeys(port), `${port} bound ${key}`).not.toContain(key);
      }
      // Escape is the page's own "put the cartridge away" key, read before these.
      expect(sizeKeys).not.toHaveProperty('Escape');
    }
  });

  it('answers its three keys and nothing else', () => {
    expect(sizeAction('-')).toBe('smaller');
    expect(sizeAction('=')).toBe('larger');
    expect(sizeAction('0')).toBe('fit');
    for (const key of ['', 'q', 'minus', 'Enter', 'Escape', 'constructor', 'toString']) {
      expect(sizeAction(key), key).toBeUndefined();
    }
  });

  it('names a word for every key the line promises, and none it does not', () => {
    for (const key of Object.keys(sizeKeys)) {
      expect(sizeHint, `the line does not name ${key}`).toContain(` ${key} `);
    }
    // The other half: a key mentioned in the line but not bound is the defect this
    // file exists to stop on the pads, so the same rule runs here. Any single
    // non-letter token the line tells the player to press has to be a size key.
    const named = new Set(
      sizeHint
        .split(' ')
        .filter((token) => token.length === 1 && !/[a-z]/i.test(token))
        .map((token) => token.replace(/[:.,]/, '')),
    );
    expect([...named].sort()).toEqual(Object.keys(sizeKeys).sort());
  });

  it('promises the default it applies', () => {
    // The line tells the player how to get back to what the page chose, and the
    // default the page applies is the same thing: nothing stored is `fit`.
    expect(sizeHint).toContain('fits this screen');
    expect(readScale(makeStorage())).toBe('fit');
  });
});

describe('who decides the frame size on the page', () => {
  it('leaves the stylesheet no fixed cap the module cannot beat', async () => {
    const css = await readFile(new URL('styles.css', web), 'utf8');
    // The old rule capped the frame at 32rem whatever the screen was; that cap is the
    // thing being replaced, and it stays replaced.
    expect(css).not.toContain('width: min(100%, 32rem);');
    expect(css).toContain('width: min(100%, var(--frame-w, 32rem));');
    expect(css).toContain('height: var(--frame-h, auto);');
    // In emulator mode the frame is not kept to the 46rem column, which is what lets
    // a desktop take a 4x Game Gear frame at all.
    expect(css).toContain('width: min(100vw, var(--frame-w, 32rem));');
    expect(css).toContain('max-width: 46rem;');
    // And it is still nearest-neighbour: a fractional scale is what would blur it.
    expect(css).toContain('image-rendering: pixelated;');
    // The rooms this file measures against are computed from `main`'s gutters; this
    // is the rule those numbers read, and it fails here if that rule moves.
    expect(css).toContain('padding: 12px 12px 16px;');
  });

  it('sizes the frame from the cart the page loaded, and writes it to the page', async () => {
    const source = await readFile(new URL('../src/ui/web/index.ts', import.meta.url), 'utf8');
    // The frame's size comes from the loaded cart, not from the manifest's `screen`.
    expect(source).toContain(
      'const drawn: FrameSize = { width: cart.width, height: cart.height };',
    );
    expect(source).toContain("setProperty('--frame-w'");
    expect(source).toContain("setProperty('--frame-h'");
    // One measurement answers both the frame and the sentence about it: `applyFrameSize`
    // returns the line, so the numbers the page writes cannot describe a room other
    // than the one it sized the frame to.
    expect(source).toContain('const applyFrameSize = (frame: FrameSize): string');
    expect(source).toContain('frameLine.textContent = `Frame: ${applyFrameSize(drawn)}.`;');
    // The size keys are read through one place, so a new key cannot be added to
    // `sizeKeys` without the page answering it.
    expect(source).toContain('sizeAction(event.key)');
    expect(source).toContain('stepScale(');
  });
});
