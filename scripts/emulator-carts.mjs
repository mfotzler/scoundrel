#!/usr/bin/env node
// The web frontend can run the console ports inside their own emulators, so this
// file's job is to keep those emulator carts honest: measure what a browser host
// will actually see, pin it, and check it again on every run.
//
//   node scripts/emulator-carts.mjs                     # measure, print the table
//   node scripts/emulator-carts.mjs --check             # the gate: fails on any drift
//   node scripts/emulator-carts.mjs --manifest          # rewrite the served manifest
//   node scripts/emulator-carts.mjs --import=gamegear=/path/cart.wasm
//
// A cart is the output of romdev's static recompile of that port's ROM of record
// (`disasm({target:'recompile', emit:'wasmcart'})`); research/wasm-emulators/README.md
// records the exact call and what it reported. Nothing here shells out to a compiler
// or an emulator: a wasmcart cart is a plain WebAssembly module, and the `openCart`
// function below is a complete host for it.
import { createHash } from 'node:crypto';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';

const ROOT = join(import.meta.dirname, '..');
const CARTS = join(ROOT, 'web', 'emulators');
const PIN_FILE = join(CARTS, 'manifest.json');

// The ABI v4 field order of `wc_info_t`, in u32 slots (wasmcart/src/abi.js), read
// back out of both carts and confirmed against their values: a framebuffer pointer,
// an audio ring and its cursor, four 20-byte input pads, and timing.
const INFO = [
  'version',
  'width',
  'height',
  'fbPtr',
  'audioPtr',
  'audioCap',
  'audioWritePtr',
  'inputPtr',
  'savePtr',
  'saveSize',
  'timePtr',
  'hostInfoPtr',
  'flags',
  'audioSampleRate',
  'pointerPtr',
  'keysPtr',
  'gpuApi',
  'wheelPtr',
];
const REQUIRED = ['memory', 'wc_get_info', 'wc_init', 'wc_render'];
// START is pad 0 bit 1<<6; pressing it for four frames is what a player does first.
const START_BUTTON = 0x40;
const FRAMES = 600;
/**
 * A playthrough far enough to make the port play a sound: the bits are wasmcart's
 * `WC_BTN_*` (include/wasmcart.h), which the core inside the cart maps onto the
 * cartridge's own pad, so START is 1<<6 here even though `gb_shim.h` spells its
 * port-side bit as 0x08. A card move plays SFX_MOVE, START starts the run.
 */
const PLAY_SCRIPT = [
  [START_BUTTON, 8],
  [1 << 11, 40],
  [1 << 0, 40],
  [1 << 9, 40],
  [1 << 0, 40],
  [1 << 10, 40],
  [1 << 1, 40],
];

/**
 * Run a cart the way a browser would: declare time and input before the frame,
 * read pixels and the audio cursor after `wc_render()` returns.
 * @param {Uint8Array} bytes
 * @returns {{meta: object, host: object}}
 */
const openCart = (bytes) => {
  const module = new WebAssembly.Module(bytes);
  const instance = new WebAssembly.Instance(module, {});
  const cart = instance.exports;
  const exports = WebAssembly.Module.exports(module);
  /** A memory export is a Global (`.value`) in a browser and carries `.buffer` in node. */
  const memory = cart.memory;
  const buffer = memory.value ?? memory.buffer ?? memory;
  const view = new DataView(buffer, 0, buffer.byteLength);
  const info = cart.wc_get_info();
  const field = (name) => view.getUint32(info + INFO.indexOf(name) * 4, true);
  const meta = Object.fromEntries(INFO.map((name) => [name, field(name)]));
  const counter = (name) => {
    const value = cart[name];
    if (typeof value === 'function') {
      return value();
    }
    return typeof value === 'object' ? (value.value ?? null) : (value ?? null);
  };
  return {
    meta,
    exports,
    imports: WebAssembly.Module.imports(module).length,
    missing: REQUIRED.filter((name) => !exports.some((entry) => entry.name === name)),
    init: () => cart.wc_init(),
    render: () => cart.wc_render(),
    writeTime: (frame) => {
      view.setFloat64(meta.timePtr, frame * (1000 / 60), true);
      view.setFloat64(meta.timePtr + 8, 1000 / 60, true);
      view.setUint32(meta.timePtr + 16, frame, true);
    },
    press: (port, buttons) => view.setUint32(meta.inputPtr + port * 20, buttons, true),
    // The audio ring. `audioCap` counts stereo frames, and with `flags` clear the
    // ring is int16 (`WC_FLAG_AUDIO_F32` would say float32), so it is cap*2 i16s
    // = cap*4 bytes. `audioWritePtr` is the address of the u32 the cart keeps its
    // write cursor in: the host reads that cell, then drains between its own read
    // cursor and the cart's write cursor, exactly as wasmcart's CartHostWeb does.
    audio: () => new Uint8Array(buffer, meta.audioPtr, meta.audioCap * 4),
    audioSamples: () => new Int16Array(buffer, meta.audioPtr, meta.audioCap * 2),
    audioCursor: () => view.getUint32(meta.audioWritePtr, true),
    zeroAudioCursor: () => view.setUint32(meta.audioWritePtr, 0, true),
    // The counters that say the interpreter gave up rather than emulated.
    trapped: () => ({ trapped: counter('dbg_trapped'), at: counter('dbg_trappc') }),
    fb: () => new Uint8Array(buffer, meta.fbPtr, meta.width * meta.height * 4),
  };
};

/**
 * A cheap "is the picture actually being drawn" measure over the current frame:
 * how many pixels are not the black the framebuffer starts at, where the drawn
 * pixels sit inside the declared frame, how many colours are on screen, and a hash
 * of the whole frame to pin the picture itself.
 */
const frameSignature = (host) => {
  const fb = host.fb();
  const { width, height } = host.meta;
  let nonBlack = 0;
  let minX = width;
  let minY = height;
  let maxX = -1;
  let maxY = -1;
  const colours = new Set();
  for (let y = 0, i = 0; y < height; y += 1) {
    for (let x = 0; x < width; x += 1, i += 4) {
      if (fb[i] !== 0 || fb[i + 1] !== 0 || fb[i + 2] !== 0) {
        nonBlack += 1;
        if (x < minX) {
          minX = x;
        }
        if (x > maxX) {
          maxX = x;
        }
        if (y < minY) {
          minY = y;
        }
        if (y > maxY) {
          maxY = y;
        }
      }
      colours.add(`${fb[i]},${fb[i + 1]},${fb[i + 2]}`);
    }
  }
  return {
    nonBlack,
    colours: colours.size,
    box: maxX === -1 ? null : { minX, minY, maxX, maxY },
    sha256: createHash('sha256').update(fb).digest('hex'),
  };
};

const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
const read = (file) => readFileSync(join(ROOT, file));

/**
 * Boot a cart, press START, and keep counting: what frame first shows anything,
 * what the frame looks like at the end, and how long a frame costs on this machine.
 */
const play = (host, frames) => {
  host.init();
  let firstOutput = 0;
  let start = 0n;
  let stop = 0n;
  for (let frame = 1; frame <= frames; frame += 1) {
    host.writeTime(frame);
    host.press(0, frame <= 4 ? START_BUTTON : 0);
    if (frame === 1) {
      start = process.hrtime.bigint();
    }
    host.render();
    stop = process.hrtime.bigint();
    if (firstOutput === 0 && frameSignature(host).nonBlack > 0) {
      firstOutput = frame;
    }
  }
  return {
    firstOutputFrame: firstOutput,
    msPerFrame: Number((Number(stop - start) / 1e6 / frames).toFixed(3)),
  };
};

/**
 * Whether the cart actually produces sound, measured the way the page would play it:
 * zero the cart's write cursor, then step a scripted playthrough and watch the cursor
 * and the ring. A declared sample rate is not evidence; a cursor that moves is. The
 * port plays `sfx_play(SFX_*)` on a card move, so the script reaches one.
 */
const audioProbe = (host, script) => {
  host.init();
  host.zeroAudioCursor();
  const cap = host.meta.audioCap;
  let frame = 0;
  let stereoFrames = 0;
  let firstSoundFrame = 0;
  let framesWriting = 0;
  for (const [buttons, run] of script) {
    for (let i = 0; i < run; i += 1) {
      frame += 1;
      host.writeTime(frame);
      host.press(0, buttons);
      const before = host.audioCursor();
      host.render();
      let written = host.audioCursor() - before;
      if (written < 0) {
        written += cap;
      }
      if (written > 0) {
        framesWriting += 1;
        if (firstSoundFrame === 0) {
          firstSoundFrame = frame;
        }
        stereoFrames += written;
      }
    }
  }
  // The ring as int16 stereo: the loudest sample in it, which says the sound is
  // real audio rather than a cursor that moves while the buffer stays empty.
  let peak = 0;
  for (const sample of host.audioSamples()) {
    const magnitude = sample < 0 ? -sample : sample;
    if (magnitude > peak) {
      peak = magnitude;
    }
  }
  return { stereoFrames, firstSoundFrame, framesWriting, peak };
};

/**
 * The frame drawn by the host the page actually ships: `src/ui/emulator/host.ts`,
 * compiled into `dist/`, driven over exactly the same frames with exactly the same
 * presses. Everything above measures this script's own host, which is a copy of it;
 * only a match with the shipped module means the menu would work in a browser.
 * @param {Uint8Array} bytes @param {number} frames
 * @returns {Promise<string|undefined>} the frame's sha256, or undefined when the
 * page's module has not been built and so cannot be checked
 */
const shippedFrame = async (bytes, frames) => {
  const module = join(ROOT, 'dist', 'ui', 'emulator', 'host.js');
  if (!existsSync(module)) {
    return undefined;
  }
  const { openCart: openBrowserCart } = await import(pathToFileURL(module).href);
  const cart = await openBrowserCart(
    bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength),
  );
  cart.init();
  for (let frame = 1; frame <= frames; frame += 1) {
    cart.writeTime(frame, frame * (1000 / 60), 1000 / 60);
    cart.press(frame <= 4 ? START_BUTTON : 0);
    cart.render();
  }
  return sha256(cart.pixels());
};

/**
 * Every field this script measures about a cart's bytes. The ROM's own hash and size
 * are the caller's to add: they are what the caller read to make this cart, and a
 * cart found on disk has no ROM beside it. Field order and the order of the passes
 * matter: `frameSignature` reads the frame `play` left behind, and `audioProbe`
 * re-inits and re-plays its own script, so the audio facts are about the script, not
 * about the frames the pin hashes.
 * @param {Uint8Array} bytes @param {number} frames @param {Array<[number, number]>} script
 */
const measureCart = async (bytes, frames, script) => {
  const host = openCart(bytes);
  const meta = host.meta;
  const played = play(host, frames);
  const signature = frameSignature(host);
  const sound = audioProbe(host, script);
  const shipped = await shippedFrame(bytes, frames);
  return {
    cartSha256: sha256(bytes),
    cartBytes: bytes.length,
    abiVersion: meta.version,
    imports: host.imports,
    exports: host.exports.length,
    missing: host.missing,
    memoryExport: host.exports.some((entry) => entry.name === 'memory'),
    screen: { width: meta.width, height: meta.height },
    audioSampleRate: meta.audioSampleRate,
    // Measured over `script`, not read from the header: whether this cart is
    // silent in the browser is a fact the page has to know.
    sound: {
      stereoFrames: sound.stereoFrames,
      firstSoundFrame: sound.firstSoundFrame,
      framesWriting: sound.framesWriting,
      peakSample: sound.peak,
    },
    gpuApi: meta.gpuApi,
    flags: meta.flags,
    trapped: host.trapped().trapped,
    trappedAt: host.trapped().at,
    firstOutputFrame: played.firstOutputFrame,
    frameSha256: signature.sha256,
    // Not pinned: the frame as the page's own host would draw it, compared with
    // `frameSha256` rather than stored.
    shippedFrameSha256: shipped,
    // Not pinned: these belong to the machine running this script, or to the
    // frame the measurement stops at.
    msPerFrame: played.msPerFrame,
    nonBlack: signature.nonBlack,
    contentBox: signature.box,
    colours: signature.colours,
    audioRingBytes: meta.audioCap * 4,
  };
};

/**
 * The invariants the page's host depends on, checked rather than assumed, from the
 * fields alone: what a cart that would make the menu offer something it cannot play
 * looks like. Used for a cart the manifest has never pinned too, so "it runs" is not
 * a guess there either.
 * @param {object} measured @returns {string[]} empty when the cart is hostable
 */
const hostProblems = (measured) => {
  const problems = [];
  if (measured.abiVersion !== 4) {
    problems.push(`ABI v${measured.abiVersion}, the web host speaks v4`);
  }
  if (measured.imports !== 0) {
    problems.push(`${measured.imports} WASM imports: the page would have to supply a JS host`);
  }
  if (measured.missing.length > 0) {
    problems.push(`missing exports: ${measured.missing.join(', ')}`);
  }
  if (!measured.memoryExport) {
    problems.push('no `memory` export: nothing to read pixels or audio from');
  }
  if (measured.flags !== 0) {
    problems.push(
      `declares optional features (flags 0x${measured.flags.toString(16)}) the web host does not implement`,
    );
  }
  if (measured.gpuApi !== 0) {
    problems.push(
      `asks the host for GPU API ${measured.gpuApi}; the web host only draws a 2D canvas`,
    );
  }
  if (measured.trapped !== 0) {
    problems.push(
      `${measured.trapped} trapped arms (first at ${measured.trappedAt}): the interpreter gave up emulating`,
    );
  }
  if (measured.firstOutputFrame === 0) {
    problems.push(`nothing drawn in ${FRAMES} frames`);
  }
  if (measured.nonBlack === 0) {
    problems.push('the last frame is all black');
  }
  if (measured.shippedFrameSha256 === undefined) {
    problems.push(
      'the page host is not built (run `npm run build`), so nothing checked what a browser would draw',
    );
  } else if (measured.shippedFrameSha256 !== measured.frameSha256) {
    problems.push(
      "the page's host draws a different frame: its reading of the ABI disagrees with this script's",
    );
  }
  return problems;
};

// The fields this script measures. Everything else in the manifest is authored.
const PINNED = [
  'romSha256',
  'romBytes',
  'cartSha256',
  'cartBytes',
  'abiVersion',
  'imports',
  'exports',
  'missing',
  'memoryExport',
  'screen',
  'audioSampleRate',
  'sound',
  'gpuApi',
  'flags',
  'trapped',
  'trappedAt',
  'firstOutputFrame',
  'frameSha256',
];

const flags = process.argv.slice(2);

// `--only=gamegear` measures one cart, which is how you iterate while another port's
// cart is still being regenerated.
const only = flags
  .filter((flag) => flag.startsWith('--only='))
  .map((flag) => flag.slice('--only='.length));

const manifest = JSON.parse(readFileSync(PIN_FILE, 'utf8'));
const carts = manifest.carts.filter((entry) => only.length === 0 || only.includes(entry.port));

for (const flag of flags.filter((flag) => flag.startsWith('--import='))) {
  const [port, path] = flag.slice('--import='.length).split('=');
  const cart = carts.find((entry) => entry.port === port);
  if (cart === undefined) {
    throw new Error(`no manifest entry for port ${port}`);
  }
  const bytes = readFileSync(path);
  writeFileSync(join(CARTS, `${port}.wasm`), bytes);
  console.log(`imported ${port}.wasm: ${bytes.length} bytes, sha256 ${sha256(bytes)}`);
}

const previous = structuredClone(carts);
const results = [];
for (const cart of carts) {
  // Two different absences. A port whose ROM of record is not on disk cannot be
  // measured here at all, which is normal: the SNES ROM comes from the container
  // toolchain, not from this machine. A port whose ROM is here and whose cart is
  // not is a build step that was skipped, and the manifest's promise would 404.
  const absent = [cart.rom, `web/emulators/${cart.port}.wasm`].filter(
    (file) => !existsSync(join(ROOT, file)),
  );
  if (absent.length > 0) {
    const stub = cart.cartSha256 === undefined;
    results.push({
      cart,
      measured: undefined,
      skipped: absent.includes(cart.rom),
      stub,
      problems: absent.includes(cart.rom)
        ? []
        : [
            stub
              ? `web/emulators/${cart.port}.wasm is not here, and this entry has no pin at all: the port is authored, not built`
              : `web/emulators/${cart.port}.wasm is not here, and the manifest pins this cart, so the page would fetch a 404: ` +
                'build it with scripts/build-emulators.mjs',
          ],
    });
    continue;
  }
  const rom = read(cart.rom);
  const bytes = read(`web/emulators/${cart.port}.wasm`);
  const measured = {
    romSha256: sha256(rom),
    romBytes: rom.length,
    ...(await measureCart(bytes, FRAMES, PLAY_SCRIPT)),
  };
  const problems = hostProblems(measured);
  // A stub: authored by hand, never measured. Its measured fields are `undefined` in
  // the manifest on purpose, so "never pinned" is the expected state for them here and
  // not a failure — the failure is a pin that moved.
  const stub = cart.cartSha256 === undefined;
  results.push({ cart, measured, skipped: false, stub, problems });
  for (const field of PINNED) {
    cart[field] = measured[field];
  }
}

for (const { cart, measured, skipped, stub, problems } of results) {
  if (measured === undefined) {
    console.log(
      `\n${cart.port} (${cart.label}) ${skipped ? 'not measured here: no ROM of record' : 'not built'}`,
    );
    for (const problem of problems) {
      console.log(`  PROBLEM: ${problem}`);
    }
    continue;
  }
  console.log(
    `\n${cart.port} (${cart.label}) web/emulators/${cart.port}.wasm${stub ? ' (stub: authored, awaiting its first pin)' : ''}`,
  );
  for (const [field, value] of Object.entries(measured)) {
    console.log(`  ${field}: ${typeof value === 'object' ? JSON.stringify(value) : value}`);
  }
  for (const problem of problems) {
    console.log(`  PROBLEM: ${problem}`);
  }
}

// A cart on disk the manifest does not pin: someone built a port this file has never
// measured, which is exactly what the first run that gains a port looks like. It is
// measured here anyway and printed as the entry to paste, so the first pin is a copy of
// a measurement rather than a guess. (`rom*` are not here: the ROM that produced this
// cart is named by `build-emulators.mjs`, not by this file.)
const PINNED_BY_HAND = ['romSha256', 'romBytes'];
const unpinned = [];
for (const entry of readdirSync(CARTS)) {
  if (!entry.endsWith('.wasm')) {
    continue;
  }
  const port = entry.slice(0, -'.wasm'.length);
  if (only.length > 0 && !only.includes(port)) {
    continue;
  }
  if (manifest.carts.some((cart) => cart.port === port)) {
    continue;
  }
  const bytes = readFileSync(join(CARTS, entry));
  const measured = await measureCart(bytes, FRAMES, PLAY_SCRIPT);
  unpinned.push({ port, measured, problems: hostProblems(measured) });
}
if (unpinned.length > 0) {
  console.log(`\nBUILT CARTS THE MANIFEST DOES NOT PIN:`);
  for (const { port, measured, problems } of unpinned) {
    console.log(
      `  ${port}: web/emulators/${port}.wasm was measured, and with no manifest entry the page cannot offer it. ` +
        `Add it to web/emulators/manifest.json "carts" with these measured fields, plus the ` +
        `authored ones (label, rom, note) and ${PINNED_BY_HAND.join(', ')} from that ROM:`,
    );
    console.log(`    ${JSON.stringify({ port, ...measured })}`);
    for (const problem of problems) {
      console.log(`    PROBLEM: ${problem}`);
    }
  }
}

if (flags.includes('--manifest')) {
  // Merge by port, so a `--only=` run measures one cart without dropping the others
  // from the served list.
  const by_port = new Map(manifest.served.map((entry) => [entry.port, entry]));
  for (const { cart, measured } of results) {
    if (measured === undefined) {
      // Left as the last measurement wrote it: this run has nothing to say about a
      // cart it could not run.
      continue;
    }
    by_port.set(cart.port, {
      port: cart.port,
      label: cart.label,
      file: `web/emulators/${cart.port}.wasm`,
      // The page's own path from `web/index.html`: `file` is this repository's. Two
      // names because the two readers are different, and the page must not learn
      // to strip prefixes.
      url: `emulators/${cart.port}.wasm`,
      bytes: measured.cartBytes,
      sha256: measured.cartSha256,
      screen: measured.screen,
      audioSampleRate: measured.audioSampleRate,
      // The page decides per cart whether to wire up an AudioContext from this
      // measured fact rather than from the sample rate the cart declares. A
      // cart that fills its ring with silence would pass a `stereoFrames`
      // test, so the peak sample is the thing that answers it.
      hasAudio: measured.sound.peakSample > 0,
    });
  }
  manifest.served = manifest.carts
    .map((entry) => by_port.get(entry.port))
    .filter((entry) => entry !== undefined);
  writeFileSync(PIN_FILE, `${JSON.stringify(manifest, null, 2)}\n`);
  console.log(`\nwrote web/emulators/manifest.json`);
}

if (flags.includes('--check')) {
  const drift = [];
  const blocked = unpinned.map(
    ({ port }) =>
      `${port}: built and measured, and the manifest has no entry for it, so the page cannot offer it`,
  );
  const notBuiltHere = [];
  const awaitingPin = [];
  for (const [i, { cart, measured, skipped, stub, problems }] of results.entries()) {
    if (measured === undefined) {
      if (skipped) {
        notBuiltHere.push(
          `${cart.port}: no ROM of record here, so nothing was measured (${cart.rom})`,
        );
      }
      continue;
    }
    for (const field of PINNED) {
      if (previous[i][field] === undefined) {
        // A stub has no measured fields yet: that is its authored state, and the run
        // that measures one is how a port gets its first pin.
        if (!stub) {
          drift.push(
            `${cart.port}.${field} (never pinned; measured ${JSON.stringify(measured[field])})`,
          );
        }
      } else if (JSON.stringify(previous[i][field]) !== JSON.stringify(measured[field])) {
        drift.push(
          `${cart.port}.${field} (pinned ${JSON.stringify(previous[i][field])}, measured ${JSON.stringify(measured[field])})`,
        );
      }
    }
    if (stub) {
      awaitingPin.push(
        `${cart.port}: declared and measured, with no pin yet. Run \`node scripts/emulator-carts.mjs --manifest\` ` +
          `(here, or read the entry this run prints) and commit it; until then the page does not offer it.`,
      );
    }
    for (const problem of problems) {
      blocked.push(`${cart.port}: ${problem}`);
    }
  }
  if (blocked.length > 0) {
    console.log(`\nCARTS NOT HOSTABLE:\n${blocked.map((line) => `  ${line}`).join('\n')}`);
  }
  if (drift.length > 0) {
    console.log(`\nPIN DRIFT:\n${drift.map((line) => `  ${line}`).join('\n')}`);
  }
  if (notBuiltHere.length > 0) {
    console.log(
      `\nNOT BUILT ON THIS MACHINE:\n${notBuiltHere.map((line) => `  ${line}`).join('\n')}\n` +
        '  a port whose ROM of record comes from another toolchain is checked where that runs;',
    );
  }
  if (awaitingPin.length > 0) {
    console.log(`\nAWAITING ITS FIRST PIN:\n${awaitingPin.map((line) => `  ${line}`).join('\n')}`);
  }
  const checked = results.filter(({ measured }) => measured !== undefined).length;
  const ok = drift.length === 0 && blocked.length === 0;
  console.log(
    ok
      ? `\nCHECK OK: ${checked} cart(s) match their pin, and the page host draws the pinned frame.` +
          (notBuiltHere.length > 0
            ? ` (${notBuiltHere.length} not measured on this machine)`
            : '') +
          (awaitingPin.length > 0 ? ` (${awaitingPin.length} awaiting its first pin)` : '')
      : '',
  );
  process.exit(ok ? 0 : 1);
}
