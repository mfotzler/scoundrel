#!/usr/bin/env node
// What each pad bit does to the picture on the two served carts. This is the script
// behind the per-port key table in `src/ui/emulator/pads.ts` and the bit table
// recorded in `research/wasm-emulators/README.md`: it answers "which key presses
// which button on this console" instead of assuming the answer from a header file.
//
//   node scripts/pad_probe.mjs          # measure, print the table
//   node scripts/pad_probe.mjs --check  # the gate: fails if any row drifts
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
// to the control is not bound on that port.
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

/** The page's host. It lives in TypeScript because it also runs in the browser, so
 * this script needs `npm run build` first; the message below says so if it is stale. */
let openCart;
try {
  ({ openCart } = await import(new URL('../dist/ui/emulator/host.js', import.meta.url).href));
} catch (error) {
  if (error.code !== 'ERR_MODULE_NOT_FOUND') throw error;
  console.error('scripts/pad_probe.mjs: dist/ui/emulator/host.js is not built; run npm run build');
  process.exit(1);
}

/** The bits, named as `wasmcart/include/wasmcart.h` names them. What each one does
 * on a given cart is the measured column, and driving this list rather than reading
 * the header is the whole point: the face bits swap polarity between the two cores. */
const BITS = [
  ['a', 1 << 0],
  ['b', 1 << 1],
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
 * its START lands later; neither count is the other's. */
const START_AT = { gb: 8, gamegear: 24 };
const START_LEN = 3;
/** Hold the bit under test at frame 90 and read the frame at 120: far enough past
 * the deal that the room card is drawn and settled, and far enough past the press
 * that the state it changed is on screen. */
const HOLD_AT = 90;
const HOLD_LEN = 3;
const TOTAL = 120;

/**
 * The measured table, from `node scripts/pad_probe.mjs` on 2026-12-09 at the frame
 * counts above, against the carts then in `web/emulators/` (`gb.wasm` sha256
 * `734bfb59…` 1 866 015 B, `gamegear.wasm` sha256 `473295b3…` 4 614 274 B).
 * `bytes` is the count of RGBA bytes that differ from the control and `rows` the
 * screen rows they sit on; an empty list is a bit that changes nothing at all.
 * `null` is a bit no run has recorded yet, which `--check` refuses.
 */
const MEASURED = {
  gb: {
    a: {
      bytes: 829,
      rows: [
        [16, 22],
        [48, 54],
        [56, 71],
        [96, 102],
        [104, 110],
      ],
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
    },
    start: { bytes: 0, rows: [] },
    select: { bytes: 230, rows: [[80, 86]] },
    up: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
    },
    down: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
    },
    left: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
    },
    right: {
      bytes: 224,
      rows: [
        [40, 47],
        [72, 79],
      ],
    },
  },
  gamegear: {
    a: {
      bytes: 1496,
      rows: [
        [24, 30],
        [64, 103],
        [112, 118],
        [120, 126],
        [128, 134],
      ],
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
    },
    start: { bytes: 0, rows: [] },
    select: { bytes: 0, rows: [] },
    up: { bytes: 228, rows: [[104, 110]] },
    down: { bytes: 0, rows: [] },
    left: {
      bytes: 224,
      rows: [
        [65, 72],
        [97, 104],
      ],
    },
    right: {
      bytes: 224,
      rows: [
        [65, 72],
        [97, 104],
      ],
    },
  },
};

const spanText = (spans) =>
  spans.map(([from, to]) => (from === to ? `${from}` : `${from}..${to}`)).join(',');

/** One run of one cart, returning the frame the bit lands on as copied RGBA: the
 * pixels a live `pixels()` view would otherwise be overwritten by. */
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
  return { width: cart.width, height: cart.height, bytes: new Uint8Array(pixels) };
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
  const out = {};
  for (const [, bit] of BITS) {
    const pressed = await runCart(wasmBytes, entry.port, bit);
    out[bit] = changedRows(control.width, control.height, control.bytes, pressed.bytes);
  }
  return { bytes: wasmBytes.length, hash: sha256(wasmBytes), out };
}

async function main() {
  const check = process.argv.includes('--check');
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
    for (const [name, bit] of BITS) {
      const measured = result.out[bit];
      if (measured.spans.length === 0) inert += 1;
      const claim = MEASURED[entry.port][name];
      console.log(
        `  ${name.padEnd(6)} 1<<${Math.log2(bit)}  ${String(measured.bytes).padStart(5)} bytes` +
          `  rows ${spanText(measured.spans) || 'none'}`,
      );
      if (claim === null) {
        problems.push(`${entry.port} ${name}: measured, but no record to compare against`);
        continue;
      }
      if (
        measured.bytes !== claim.bytes ||
        JSON.stringify(measured.spans) !== JSON.stringify(claim.rows)
      ) {
        problems.push(
          `${entry.port} ${name}: measured ${measured.bytes} bytes rows [${spanText(measured.spans) || 'none'}],` +
            ` the record says ${claim.bytes} rows [${spanText(claim.rows) || 'none'}]`,
        );
      }
    }
  }
  for (const port of Object.keys(MEASURED)) {
    if (!served.some((entry) => entry.port === port)) {
      problems.push(`${port}: this file records it, and the manifest does not serve it`);
    }
  }
  if (!check) {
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
          ` the record; ${inert} of them move no byte of the frame at all, which is why those keys` +
          ` are not bound on that port.`
      : `CHECK FAILED: ${problems.length} problems (listed above) across ${runs} bit runs on` +
          ` ${served.length} carts: a served cart has no record, a cart on disk is not the pinned` +
          ' bytes, or a bit moved a different part of the screen than the record says.',
  );
  process.exit(problems.length === 0 ? 0 : 1);
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) await main();
