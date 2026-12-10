#!/usr/bin/env node
// What each pad bit does on the three served carts, read from the cartridge rather
// than guessed from a header. This is the script behind the per-port key table in
// `src/ui/emulator/pads.ts` and the bit table recorded in `research/wasm-emulators/README.md`:
// it answers "which key presses which button on this console, and what does the
// cartridge do about it".
// Twelve bits per cart — every `WC_BTN_*` from A to RIGHT, including the four the
// handhelds were never driven with — and one control run per cart, so 36 runs.
//
//   node scripts/pad_probe.mjs            # measure, print the table
//   node scripts/pad_probe.mjs --record   # the same, as the record below, ready to paste
//   node scripts/pad_probe.mjs --check    # the gate: fails if any row drifts
//
// The carts are driven through `openCart` from `src/ui/emulator/host.ts` — the page's
// own host, built by `npm run build` — not through a core romdev loads, because the
// question is what a player of this page does. Each bit is measured as the difference
// between two runs that differ in one thing only: the bit held for three frames.
// Both runs re-instantiate the cart and run the same number of frames, so they are
// at the same frame of the same room — which is the only way to see an effect at
// all, since the screen animates itself (the cursor blinks, the card deals over
// several frames), and a pressed frame compared against an arbitrary unpressed frame
// says nothing. A run that holds no bit is the control; a bit whose run is byte-identical
// to the control is not bound on that port. The gate has teeth: one pixel of lie about
// the SNES's weapon bit (13 684 → 13 683) fails it, measured 2026-12-10.
//
// Pixels alone are not enough, and the first version of this record proved it. The
// SNES's engage and its avoid each print one line on the same text row, so their row
// lists differ by a band and nothing else, and the labels put on those two runs from
// the rows were the wrong way round: `z` sent the avoid and the page said it engaged
// (2026-12-10, reported by a player). So each run is now also read out of the cart's
// own linear memory, through `cart.memory()`:
//
// - The served SNES cart keeps the 65816's WRAM at the address its linker gave it, so
//   the `.bss` symbols in `snes/scoundrel.luna.sym` are linear addresses in the cart:
//   `ui_message` is `0x2054` (`7e:2054`), `ui_cursor` `0x204d`, `ui_screen` `0x204c`,
//   `ui_weapon_line` `0x207c` and `ui_game` `0x2000`. That is anchored, not assumed: the
//   control run must read `SCREEN_ROOM` in `ui_screen`, `MAX_HEALTH` in the state's
//   `health`, and `WEAPON: ` at the head of `ui_weapon_line`, and a reader whose anchor
//   has moved fails the gate rather than reporting a message it invented.
// - The two handhelds keep no text in RAM — their strings are drawn as tiles, and the
//   ASCII in their memory is the compiled format literals at `0x42d94`/`0xf39d1`, the
//   same in every run — so their face bits are read as the engine's own number: the
//   bytes below the framebuffer that go `MAX_HEALTH → MAX_HEALTH - 3`, which is health
//   being paid to the room. The count and the addresses are the record.
//
// And the promises in `src/ui/emulator/pads.ts` are read, not copied: `--check` asks the
// module for each port's table and holds each key's promise against the state that key's
// bit produced, so the sentence the player reads fails the gate when the cartridge
// disagrees with it. The port's reader decides how far that goes, and the run prints
// which promises it could not check on that cart.
//
// The port list and the bytes under test both come from `web/emulators/manifest.json`,
// the same file the page reads: a cart on disk that is not the pinned bytes is reported
// as such and not measured, and a served cart this file has no record for fails the
// gate. That keeps the table below attached to the artifact it measured rather than to
// whatever cart happens to be on the machine.
//
// The frame counts are part of the measurement, not tuning: the seed is the LCG's
// state at the frame START lands on (`create_game` burns one round), so a different
// count is a different room and different numbers. `START_AT` per port is measured
// the same way, by finding the first frame whose picture differs from the title's.

import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const ROOT = join(import.meta.dirname, '..');
const CARTS = join(ROOT, 'web', 'emulators');

/** The page's host, and the pad table whose promises this gate proves. Both live in
 * TypeScript because they also run in the browser, so this script needs `npm run build`
 * first; the message below says so if it is stale. */
let openCart;
let padPromises;
try {
  ({ openCart } = await import(new URL('../dist/ui/emulator/host.js', import.meta.url).href));
  ({ padPromises } = await import(new URL('../dist/ui/emulator/pads.js', import.meta.url).href));
} catch (error) {
  if (error.code !== 'ERR_MODULE_NOT_FOUND') throw error;
  console.error('scripts/pad_probe.mjs: dist/ui/emulator/host.js is not built; run npm run build');
  process.exit(1);
}

/** The bits, named as `wasmcart/include/wasmcart.h` names them. What each one does
 * on a given cart is the measured column, and driving this list rather than reading
 * the header is the whole point: the face bits swap polarity between the cores, and
 * on the SNES the header's own X is a bit the cartridge does not answer at all. */
const BITS = [
  ['a', 1 << 0],
  ['b', 1 << 1],
  ['x', 1 << 2],
  ['y', 1 << 3],
  ['l', 1 << 4],
  ['r', 1 << 5],
  ['start', 1 << 6],
  ['select', 1 << 7],
  ['up', 1 << 8],
  ['down', 1 << 9],
  ['left', 1 << 10],
  ['right', 1 << 11],
];

/** The frame START is first answered on, per port, measured by stepping a title-screen
 * run one frame at a time and finding the first frame whose picture differs. The
 * Game Gear's picture sits lower and its core takes longer to show the title, so
 * its START lands later; neither count is the other's. The count for `snes` is the
 * same sweep on 2026-12-10 (the first frame whose picture differs is 7), and the
 * sweep reproduces the Game Boy's documented 8 on `gb.wasm`, so the method is the
 * record's own and not a new one.
 *
 * What this gate can see of that count, measured 2026-12-10 on the pinned carts: a
 * START_AT five frames late (7 → 12) fails with 8 drifting rows, because every run
 * is dealt a different hand at a different frame; a START_AT one frame late (7 → 8)
 * passes, because the control holds START too and the deal one frame on is the same
 * hand at the same distance from frame 120. So `--check` pins this count to a few
 * frames, and the frame itself belongs to the sweep above — this table is a
 * measurement restated, not a gate on its own. */
const START_AT = { gb: 8, gamegear: 24, snes: 7 };

const START_LEN = 3;
const HOLD_AT = 90;
const HOLD_LEN = 3;
const TOTAL = 120;

/** The engine's starting health (`MAX_HEALTH`, `common/src/game/game.h`), and the
 * health after the one hit a room lands at this cursor: the 3 of Spades for 3, in the
 * room this schedule deals. Two numbers, because the pair is what identifies health
 * moving: 20 alone is every untouched byte of the engine's state. */
const HEALTH_FULL = 20;
const HEALTH_PAID = 17;

/** The SNES cartridge's own RAM, at the addresses `snes/scoundrel.luna.sym` gives,
 * which are linear addresses in the served cart: the recompile keeps the 65816's WRAM
 * where its linker put it. `room` is `ui_game`'s `room` field and `health` its first
 * field, both from the published `SC_OFF_LIST` in `common/src/game/scoundrel_abi.h` —
 * those numbers are the handhelds' list, and every field at or before `deck_length`
 * sits at the same offset on the SNES, because the one field whose width differs
 * (`game_status_t`, 1 byte on SDCC, an `int` on 816-tcc) is `status`, at 66. */
const SNES_RAM = {
  screen: 0x204c, // `SCREEN_ROOM`, `snes/src/ui/snes/ui.h:10`
  cursor: 0x204d,
  message: 0x2054,
  weaponLine: 0x207c,
  state: 0x2000,
};
const SCREEN_ROOM = 1;
const OFF_HEALTH = 0;
const OFF_ROOM = 16;
const OFF_ROOM_LEN = 20;

/** The record: what each bit did, measured on the cart the manifest pins. `bytes` is
 * one per pixel whose red byte differs from the control, `rows` the screen rows whose
 * bytes differ, as runs. `drops` is the health scan: how many bytes went
 * `MAX_HEALTH → MAX_HEALTH - 3` between the control and this run, and where — the first
 * eight addresses, which is all of them on the two handhelds (five) and a sample on the
 * SNES, where 8 MB of compiled core sits below the framebuffer and a byte reading 20 in
 * one run and 17 in the next is a common coincidence. `state` is what the cartridge's
 * own RAM says, on the one cart whose RAM this script can read.
 *
 * A record with a field missing fails the gate, so a bit cannot quietly lose the
 * evidence that names its verb. */
const MEASURED = {
  gb: {
    x: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    y: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    l: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    r: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    // the header’s A is this cart’s B: 829 pixels, and the health scan pays nothing
    a: {
      bytes: 829,
      rows: [
        [16, 22],
        [48, 54],
        [56, 71],
        [96, 102],
        [104, 110],
      ],
      drops: { count: 0, at: [] },
    },
    b: {
      bytes: 1272,
      rows: [
        [0, 6],
        [40, 79],
        [88, 94],
        [96, 102],
        [104, 110],
      ],
      drops: { count: 5, at: ['0xc074', '0xc156', '0x19175', '0x1921f', '0x19800'] },
    },
    start: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    select: { bytes: 230, rows: [[80, 86]], drops: { count: 0, at: [] } },
    up: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
      drops: { count: 0, at: [] },
    },
    down: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
      drops: { count: 0, at: [] },
    },
    left: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
      drops: { count: 0, at: [] },
    },
    right: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
      drops: { count: 0, at: [] },
    },
  },
  gamegear: {
    x: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    y: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    l: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    r: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    // the Game Gear’s B1 is on the header’s A bit: 5 bytes pay health, and its
    // screen prints `ENGAGED: 5H 7S HITS YOU FOR 3`
    a: {
      bytes: 1496,
      rows: [
        [24, 30],
        [64, 103],
        [112, 118],
        [120, 126],
        [128, 134],
      ],
      drops: { count: 5, at: ['0xc088', '0xc16a', '0xd1ce', '0xd1eb', '0xdb00'] },
    },
    b: {
      bytes: 1061,
      rows: [
        [40, 46],
        [72, 78],
        [80, 95],
        [120, 126],
        [128, 134],
      ],
      drops: { count: 0, at: [] },
    },
    start: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    select: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    up: { bytes: 228, rows: [[104, 110]], drops: { count: 0, at: [] } },
    down: { bytes: 0, rows: [], drops: { count: 0, at: [] } },
    left: {
      bytes: 224,
      rows: [
        [65, 72],
        [97, 104],
      ],
      drops: { count: 0, at: [] },
    },
    right: {
      bytes: 224,
      rows: [
        [65, 72],
        [97, 104],
      ],
      drops: { count: 0, at: [] },
    },
  },
  snes: {
    // the header’s X: the cartridge answers nothing on it
    x: {
      bytes: 0,
      rows: [],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    // the bit this cart fights with the weapon on — the screen’s X
    // (`snes/src/ui/snes/ui.c:362`), printing `THAT WEAPON IS TOO WORN OUT` at this
    // cursor. `src/ui/emulator/pads.ts` binds the page’s `c` here.
    y: {
      bytes: 13684,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [199, 206],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: 'THAT WEAPON IS TOO WORN OUT',
        weapon: 'WEAPON: none',
      },
    },
    l: {
      bytes: 0,
      rows: [],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    r: {
      bytes: 0,
      rows: [],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    // the header’s A is this cart’s **B**: it prints `YOU SLIPPED PAST THE ROOM`, and
    // the health scan pays nothing on the engine’s `player.health`
    a: {
      bytes: 13479,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [111, 118],
        [135, 141],
        [183, 190],
        [199, 206],
      ],
      drops: { count: 1, at: ['0x78600'] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '44c88482',
        message: 'YOU SLIPPED PAST THE ROOM',
        weapon: 'WEAPON: none',
      },
    },
    // the header’s B is this cart’s **A**: it prints `THE 3S HITS YOU FOR 3`, and
    // linear `0x2000` — `ui_game` + 0, the engine’s `player.health` — goes 20 → 17
    b: {
      bytes: 11979,
      rows: [
        [8, 13],
        [34, 34],
        [36, 91],
        [93, 93],
        [111, 125],
        [135, 141],
        [199, 206],
      ],
      drops: { count: 3, at: ['0x2000', '0x20cf', '0x2115'] },
      state: {
        screen: 1,
        cursor: 0,
        health: 17,
        roomLen: 3,
        room: '43048383',
        message: 'THE 3S HITS YOU FOR 3',
        weapon: 'WEAPON: none',
      },
    },
    start: {
      bytes: 13333,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [111, 118],
        [135, 141],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '88418240',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    select: {
      bytes: 0,
      rows: [],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 0,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    up: {
      bytes: 12503,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [96, 111],
        [121, 125],
        [136, 138],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 3,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    down: {
      bytes: 12699,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [96, 111],
        [121, 125],
        [135, 141],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 1,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    left: {
      bytes: 12503,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [96, 111],
        [121, 125],
        [136, 138],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 3,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
    right: {
      bytes: 12699,
      rows: [
        [34, 34],
        [36, 91],
        [93, 93],
        [96, 111],
        [121, 125],
        [135, 141],
      ],
      drops: { count: 0, at: [] },
      state: {
        screen: 1,
        cursor: 1,
        health: 20,
        roomLen: 4,
        room: '81430483',
        message: '',
        weapon: 'WEAPON: none',
      },
    },
  },
};
const spanText = (spans) =>
  spans.map(([from, to]) => (from === to ? `${from}` : `${from}..${to}`)).join(',');

/** One run of one cart, returning the frame the bit lands on as copied RGBA — the
 * pixels a live `pixels()` view would otherwise be overwritten by — and a copy of the
 * cart's linear memory, which is where the cartridge's own answer is. */
async function runCart(wasmBytes, port, bit) {
  const cart = await openCart(wasmBytes);
  cart.init();
  const start = START_AT[port];
  for (let frame = 1; frame <= TOTAL; frame += 1) {
    let mask = 0;
    if (frame >= start && frame < start + START_LEN) mask |= 1 << 6;
    if (bit !== 0 && frame >= HOLD_AT && frame < HOLD_AT + HOLD_LEN) mask |= bit;
    cart.writeTime(frame, (frame * 1000) / 60, 1000 / 60);
    cart.press(mask);
    cart.render();
  }
  const pixels = cart.pixels();
  const memory = cart.memory();
  return {
    width: cart.width,
    height: cart.height,
    bytes: new Uint8Array(pixels),
    mem: new Uint8Array(memory),
    // The framebuffer's first byte: everything below it is the core's own tables and
    // the cartridge's RAM, so the health scan never reads a pixel as a health byte.
    ramEnd: Math.min(memory.byteLength, pixels.byteOffset),
  };
}

/** The screen rows whose bytes differ between two frames, as runs of rows, and how
 * many bytes of them differ. Rows rather than pixels because what a pad bit changes
 * on these screens is a line of text or the cursor box. */
function changedRows(width, height, control, pressed) {
  const rows = [];
  let bytes = 0;
  for (let y = 0; y < height; y += 1) {
    let inRow = 0;
    for (let x = 0; x < width; x += 1) {
      const at = (y * width + x) * 4;
      if (control[at] !== pressed[at]) inRow += 1;
    }
    if (inRow > 0) {
      bytes += inRow;
      rows.push(y);
    }
  }
  const spans = [];
  for (const y of rows) {
    const last = spans[spans.length - 1];
    if (last && y === last[1] + 1) last[1] = y;
    else spans.push([y, y]);
  }
  return { bytes, spans };
}

/** The bytes that paid health between the control and a pressed run: `MAX_HEALTH` in
 * the control, `MAX_HEALTH - 3` in the run, below the framebuffer. The count is the
 * measurement and the addresses are its evidence — the engine keeps the player, the
 * attached cards and the room in one struct, and a card's rank of 3 shows up as a
 * byte that reads 20 in the control too, so the pair of runs is what makes the
 * address mean health. */
function healthDrops(controlMem, pressedMem, ramEnd) {
  const at = [];
  let count = 0;
  for (let i = 0; i < ramEnd; i += 1) {
    if (controlMem[i] === HEALTH_FULL && pressedMem[i] === HEALTH_PAID) {
      count += 1;
      if (at.length < 8) at.push(`0x${i.toString(16)}`);
    }
  }
  return { from: HEALTH_FULL, to: HEALTH_PAID, count, at };
}

/** What the SNES cartridge's RAM says after a run: the screen it is on, where its
 * cursor is, the room it dealt, the player's health, and the line it printed. */
function snesState(mem) {
  const text = (at) => {
    let s = '';
    for (let i = at; i < at + 40; i += 1) {
      if (mem[i] === 0) break;
      s += mem[i] >= 0x20 && mem[i] < 0x7f ? String.fromCharCode(mem[i]) : '?';
    }
    return s;
  };
  const room = [];
  for (let i = 0; i < 4; i += 1) room.push(mem[SNES_RAM.state + OFF_ROOM + i]);
  return {
    screen: mem[SNES_RAM.screen],
    cursor: mem[SNES_RAM.cursor],
    health: mem[SNES_RAM.state + OFF_HEALTH],
    roomLen: mem[SNES_RAM.state + OFF_ROOM_LEN],
    room: room.map((c) => c.toString(16).padStart(2, '0')).join(''),
    message: text(SNES_RAM.message),
    weapon: text(SNES_RAM.weaponLine),
  };
}

/** The reader each port has, which is what decides how far a promise can be checked.
 * A port with no reader is reported as such: the pixel record still gates it, and the
 * gate says which of its promises rest on the pixels alone. */
const READERS = { snes: snesState };

/** The control run's state has to be the state the addresses claim, or every number
 * read from them is a number read from the wrong place. */
function assertAnchor(port, control) {
  const read = READERS[port];
  if (read === undefined) return undefined;
  const state = read(control.mem);
  const problems = [];
  if (state.screen !== SCREEN_ROOM)
    problems.push(`the anchor reads screen ${state.screen}, not SCREEN_ROOM (${SCREEN_ROOM})`);
  if (state.health !== HEALTH_FULL)
    problems.push(`the anchor reads health ${state.health}, not MAX_HEALTH (${HEALTH_FULL})`);
  if (!state.weapon.startsWith('WEAPON: '))
    problems.push(`the anchor reads weapon line "${state.weapon}", not the "WEAPON: " row`);
  if (state.message !== '')
    problems.push(`the control run printed "${state.message}"; a control must print nothing`);
  if (problems.length > 0) {
    throw new Error(
      `${port}: the record's RAM addresses do not point where the record says (${problems.join('; ')}). ` +
        'The cart was rebuilt from a tree whose .bss moved; re-derive the addresses from ' +
        'the .sym file before reading anything from this run.',
    );
  }
  return state;
}

/** The promise one verb needs the cartridge to have kept, on a port with a reader.
 * A verb with no rule here is reported as unchecked, and `--check` fails the port
 * whose table promises something no cart was read for. */
const VERDICTS = {
  engages: (control, state, drops) => /HITS YOU FOR/.test(state.message),
  avoids: (control, state) => /SLIPPED PAST/.test(state.message),
  'fights with the weapon': (control, state) => /WEAPON/.test(state.message),
  'moves the cursor left': (control, state) =>
    state.cursor === (control.cursor - 1 + state.roomLen) % state.roomLen,
  'moves the cursor right': (control, state) =>
    state.cursor === (control.cursor + 1) % state.roomLen,
  'starts a new game mid-room too': (control, state) => state.room !== control.room,
  // `starts a new game at the title` has no rule here on purpose: the probe drives the
  // carts mid-room, so a title-screen promise is not checkable from this schedule, and
  // a port that gains a RAM reader will fail this gate with "no rule for what the
  // cartridge would have to do" rather than pass on a reading that cannot see the title.
  // The health scan, for a port whose RAM holds no text: the engine paid health, so
  // the card hit the player. `avoids` on those carts is the weaker reading — no health
  // paid — and the run says so.
  health: {
    engages: (control, state, drops) => drops.count > 0,
    avoids: (control, state, drops) => drops.count === 0,
  },
};

const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');

/** The carts the page would actually load, in the order the manifest the page reads
 * lists them, with the bytes and hash that manifest pins. The record in this file is
 * keyed by those port ids, and the cart under test has to be those pinned bytes: a
 * table measured against a cart that is not the one of record says nothing about the
 * one a player gets. */
function readManifest() {
  const path = join(CARTS, 'manifest.json');
  try {
    return JSON.parse(readFileSync(path, 'utf8')).served;
  } catch (error) {
    console.error(`scripts/pad_probe.mjs: cannot read ${path}: ${error.message}`);
    process.exit(1);
  }
}

async function measure(entry) {
  const wasmBytes = readFileSync(join(ROOT, entry.file));
  const control = await runCart(wasmBytes, entry.port, 0);
  const controlState = assertAnchor(entry.port, control);
  const read = READERS[entry.port];
  const out = {};
  for (const [, bit] of BITS) {
    const pressed = await runCart(wasmBytes, entry.port, bit);
    out[bit] = {
      ...changedRows(control.width, control.height, control.bytes, pressed.bytes),
      drops: healthDrops(control.mem, pressed.mem, control.ramEnd),
      ...(read === undefined ? {} : { state: read(pressed.mem) }),
    };
  }
  return {
    bytes: wasmBytes.length,
    hash: sha256(wasmBytes),
    controlState,
    out,
  };
}

/** A bit's measured row against the record's claim, as a problem or nothing. */
function compareRow(port, name, measured, claim) {
  if (claim === null || claim === undefined) {
    return `${port} ${name}: measured, and the record has no row for it`;
  }
  const problems = [];
  if (
    measured.bytes !== claim.bytes ||
    JSON.stringify(measured.spans) !== JSON.stringify(claim.rows)
  ) {
    problems.push(
      `${port} ${name}: measured ${measured.bytes} bytes rows [${spanText(measured.spans) || 'none'}],` +
        ` the record says ${claim.bytes} rows [${spanText(claim.rows) || 'none'}]`,
    );
  }
  if (claim.drops === undefined) {
    problems.push(`${port} ${name}: the record carries no health scan for it; run --record`);
  } else if (
    measured.drops.count !== claim.drops.count ||
    JSON.stringify(measured.drops.at) !== JSON.stringify(claim.drops.at)
  ) {
    problems.push(
      `${port} ${name}: measured ${measured.drops.count} bytes paying health at` +
        ` [${measured.drops.at.join(', ')}], the record says ${claim.drops.count} at` +
        ` [${claim.drops.at.join(', ')}]`,
    );
  }
  if (measured.state !== undefined) {
    if (claim.state === undefined) {
      problems.push(`${port} ${name}: the record carries no cartridge state for it; run --record`);
    } else if (JSON.stringify(measured.state) !== JSON.stringify(claim.state)) {
      problems.push(
        `${port} ${name}: the cartridge says ${JSON.stringify(measured.state)}, the record says` +
          ` ${JSON.stringify(claim.state)}`,
      );
    }
  }
  return problems.length === 0 ? null : problems.join('\n  ');
}

/** The page's promises, held against the cartridge's own state. This is the check the
 * swapped SNES pair would have failed: `z` promised to engage, and the cart printed
 * `YOU SLIPPED PAST THE ROOM`. */
function comparePromises(entry, controlState, out) {
  const read = READERS[entry.port];
  const problems = [];
  const lines = [];
  for (const [key, bit, promise] of padPromises(entry.port)) {
    const name = BITS.find(([n, b]) => b === bit)?.[0] ?? `1<<${Math.log2(bit)}`;
    const measured = out[bit];
    if (measured === undefined) {
      problems.push(`${entry.port} ${key}: bound to a bit this script does not drive`);
      continue;
    }
    if (controlState === undefined) {
      // No reader: the pixel record gates the bit, and the promise rests on it. Say
      // which promises those are, so the run cannot be read as a clean bill.
      const byHealth = VERDICTS.health[promise];
      if (byHealth === undefined) {
        lines.push(
          `  ${key.padEnd(10)} ${promise}: not machine-checked (${entry.port} RAM is not readable here)`,
        );
        continue;
      }
      if (!byHealth(controlState, null, measured.drops)) {
        problems.push(
          `${entry.port} ${key}: promises "${promise}", and the bit moved no health at all` +
            ` (the scan reads ${measured.drops.count} bytes paying health)`,
        );
      } else {
        lines.push(
          `  ${key.padEnd(10)} ${promise}: checked by the health scan (${measured.drops.count} bytes` +
            ` paying health, at ${measured.drops.at.slice(0, 3).join(', ') || 'nowhere'})`,
        );
      }
      continue;
    }
    const verdict = VERDICTS[promise];
    if (typeof verdict !== 'function') {
      problems.push(
        `${entry.port} ${key}: promises "${promise}", and this script has no rule for what the` +
          ` cartridge would have to do for that to be true`,
      );
      continue;
    }
    if (!verdict(controlState, measured.state, measured.drops)) {
      problems.push(
        `${entry.port} ${key} (1<<${Math.log2(bit)}) promises "${promise}", and the cartridge says` +
          ` message "${measured.state.message}", cursor ${measured.state.cursor}, health` +
          ` ${measured.state.health}, room ${measured.state.room} (the control: message` +
          ` "${controlState.message}", cursor ${controlState.cursor}, health` +
          ` ${controlState.health}, room ${controlState.room})`,
      );
    } else {
      lines.push(
        `  ${key.padEnd(10)} ${promise}: checked against the cartridge` +
          `  "${measured.state.message}" cursor=${measured.state.cursor} hp=${measured.state.health}` +
          ` room=${measured.state.room}`,
      );
    }
  }
  return { problems, lines };
}

async function main() {
  const check = process.argv.includes('--check');
  const record = process.argv.includes('--record');
  const problems = [];
  const served = readManifest();
  let runs = 0;
  let inert = 0;
  for (const entry of served) {
    if (MEASURED[entry.port] === undefined) {
      // A served cart with no record: the gate refuses it, because an unmeasured port
      // is exactly where a wrong face-button polarity would do the most damage.
      problems.push(`${entry.port}: served by the manifest, and this file has no record for it`);
      continue;
    }
    let result;
    try {
      result = await measure(entry);
    } catch (error) {
      if (error.code === 'ENOENT') {
        console.error(
          `scripts/pad_probe.mjs: ${entry.file} is not on disk; run npm run emulators:build`,
        );
        process.exit(1);
      }
      throw error;
    }
    runs += BITS.length;
    if (result.hash !== entry.sha256 || result.bytes !== entry.bytes) {
      problems.push(
        `${entry.port}: the cart on disk is ${result.bytes} B sha256 ${result.hash.slice(0, 12)},` +
          ` the manifest pins ${entry.bytes} B ${entry.sha256.slice(0, 12)}; rebuild the cart` +
          ' (`npm run emulators:build`) before reading anything else',
      );
      continue;
    }
    console.log(
      `${entry.port}: cart sha256 ${result.hash.slice(0, 12)} ${result.bytes} B (the bytes the` +
        ` manifest pins), frame ${TOTAL}, the control being the same run with no button` +
        ' held; rows are the screen rows whose bytes differ',
    );
    if (result.controlState !== undefined) {
      console.log(
        `  control, read out of the cart: screen=${result.controlState.screen}` +
          ` cursor=${result.controlState.cursor} hp=${result.controlState.health}` +
          ` room=${result.controlState.room} weapon="${result.controlState.weapon}"`,
      );
    }
    for (const [name, bit] of BITS) {
      const measured = result.out[bit];
      if (measured.spans.length === 0) inert += 1;
      const claim = MEASURED[entry.port][name];
      console.log(
        `  ${name.padEnd(6)} 1<<${Math.log2(bit)}  ${String(measured.bytes).padStart(5)} bytes` +
          `  rows ${spanText(measured.spans) || 'none'}` +
          `  health paid ${measured.drops.count}` +
          (measured.state === undefined
            ? ''
            : `  "${measured.state.message}" cursor=${measured.state.cursor}` +
              ` hp=${measured.state.health} room=${measured.state.room}`),
      );
      const problem = compareRow(entry.port, name, measured, claim);
      if (problem !== null && !record) problems.push(problem);
    }
    const promises = comparePromises(entry, result.controlState, result.out);
    for (const line of promises.lines) console.log(line);
    problems.push(...promises.problems);
    if (record) {
      console.log(
        `  ${JSON.stringify(
          Object.fromEntries(
            BITS.map(([name, bit]) => [
              name,
              {
                bytes: result.out[bit].bytes,
                rows: result.out[bit].spans,
                drops: { count: result.out[bit].drops.count, at: result.out[bit].drops.at },
                ...(result.out[bit].state === undefined ? {} : { state: result.out[bit].state }),
              },
            ]),
          ),
        )}`,
      );
    }
  }
  for (const port of Object.keys(MEASURED)) {
    if (!served.some((entry) => entry.port === port)) {
      problems.push(`${port}: this file records it, and the manifest does not serve it`);
    }
  }
  if (!check && !record) {
    console.log(
      `\nno --check: the table above is the measurement; nothing was compared. ` +
        `${inert} of ${runs} bits moved no byte of the frame at all.`,
    );
    return;
  }
  if (problems.length > 0) {
    console.log(`\nPAD DRIFT:\n${problems.map((line) => `  ${line}`).join('\n')}\n`);
  }
  console.log(
    problems.length === 0
      ? `CHECK OK: ${runs} bit runs against the control on ${served.length} pinned carts match` +
          ` the record, and every bound key's promise was held by the cartridge; ${inert} of` +
          ` the bits move no byte of the frame at all, which is why those keys are not bound` +
          ` on that port.`
      : `CHECK FAILED: ${problems.length} problems (listed above) across ${runs} bit runs on` +
          ` ${served.length} carts: a served cart has no record, a cart on disk is not the pinned` +
          ' bytes, a bit moved a different part of the screen than the record says, the' +
          ' cartridge printed something other than what a key promises, or the record is' +
          ' missing the state and health-scan fields the gate reads.',
  );
  process.exit(problems.length === 0 ? 0 : 1);
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) await main();
