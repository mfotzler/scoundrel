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
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const ROOT = join(import.meta.dirname, '..');
const CARTS = join(ROOT, 'web', 'emulators');
const PIN_FILE = join(CARTS, 'manifest.json');

// The ABI v4 field order of `wc_info_t`, in u32 slots (wasmcart/src/abi.js), read
// back out of both carts and confirmed against their values: a framebuffer pointer,
// an audio ring and its cursor, four 20-byte input pads, and timing.
const INFO = [
  'version', 'width', 'height', 'fbPtr', 'audioPtr', 'audioCap', 'audioWritePtr',
  'inputPtr', 'savePtr', 'saveSize', 'timePtr', 'hostInfoPtr', 'flags',
  'audioSampleRate', 'pointerPtr', 'keysPtr', 'gpuApi', 'wheelPtr',
];
const REQUIRED = ['memory', 'wc_get_info', 'wc_init', 'wc_render'];
// START is pad 0 bit 1<<6; pressing it for four frames is what a player does first.
const START_BUTTON = 0x40;
const FRAMES = 600;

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
    // The audio ring, read as bytes: whether a cart produces sound at all is
    // measured here, not assumed from the sample rate it declares.
    audio: () => new Uint8Array(buffer, meta.audioPtr, meta.audioCap * 4),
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

// The fields this script measures. Everything else in the manifest is authored.
const PINNED = [
  'romSha256', 'romBytes', 'cartSha256', 'cartBytes', 'abiVersion', 'imports',
  'exports', 'missing', 'memoryExport', 'screen', 'audioSampleRate', 'gpuApi', 'flags',
  'trapped', 'trappedAt', 'firstOutputFrame', 'frameSha256',
];

const flags = process.argv.slice(2);

const manifest = JSON.parse(readFileSync(PIN_FILE, 'utf8'));
const carts = manifest.carts;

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
  const rom = read(cart.rom);
  const bytes = read(`web/emulators/${cart.port}.wasm`);
  const host = openCart(bytes);
  const meta = host.meta;
  const played = play(host, FRAMES);
  const signature = frameSignature(host);
  /** Whether a cart emits sound at all is measured, not assumed from its sample rate. */
  const ring = host.audio();
  let audioBytes = 0;
  for (const byte of ring) {
    audioBytes += byte === 0 ? 0 : 1;
  }
  const measured = {
    romSha256: sha256(rom),
    romBytes: rom.length,
    cartSha256: sha256(bytes),
    cartBytes: bytes.length,
    abiVersion: meta.version,
    imports: host.imports,
    exports: host.exports.length,
    missing: host.missing,
    memoryExport: host.exports.some((entry) => entry.name === 'memory'),
    screen: { width: meta.width, height: meta.height },
    audioSampleRate: meta.audioSampleRate,
    gpuApi: meta.gpuApi,
    flags: meta.flags,
    trapped: host.trapped().trapped,
    trappedAt: host.trapped().at,
    firstOutputFrame: played.firstOutputFrame,
    frameSha256: signature.sha256,
    // Not pinned: these belong to the machine running this script, or to the
    // frame the measurement stops at.
    msPerFrame: played.msPerFrame,
    nonBlack: signature.nonBlack,
    contentBox: signature.box,
    colours: signature.colours,
    audioRingBytes: ring.length,
    audioNonZeroBytes: audioBytes,
  };
  /** The invariants the web host depends on, checked rather than assumed. */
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
    problems.push(`declares optional features (flags 0x${measured.flags.toString(16)}) the web host does not implement`);
  }
  if (measured.gpuApi !== 0) {
    problems.push(`asks the host for GPU API ${measured.gpuApi}; the web host only draws a 2D canvas`);
  }
  if (measured.trapped !== 0) {
    problems.push(`${measured.trapped} trapped arms (first at ${measured.trappedAt}): the interpreter gave up emulating`);
  }
  if (measured.firstOutputFrame === 0) {
    problems.push(`nothing drawn in ${FRAMES} frames`);
  }
  if (measured.nonBlack === 0) {
    problems.push('the last frame is all black');
  }
  results.push({ cart, measured, problems });
  for (const field of PINNED) {
    cart[field] = measured[field];
  }
}

for (const { cart, measured, problems } of results) {
  console.log(`\n${cart.port} (${cart.label}) web/emulators/${cart.port}.wasm`);
  for (const [field, value] of Object.entries(measured)) {
    console.log(`  ${field}: ${typeof value === 'object' ? JSON.stringify(value) : value}`);
  }
  for (const problem of problems) {
    console.log(`  PROBLEM: ${problem}`);
  }
}

if (flags.includes('--manifest')) {
  manifest.served = results.map(({ cart, measured }) => ({
    port: cart.port,
    label: cart.label,
    file: `web/emulators/${cart.port}.wasm`,
    bytes: measured.cartBytes,
    sha256: measured.cartSha256,
    screen: measured.screen,
    audioSampleRate: measured.audioSampleRate,
  }));
  writeFileSync(PIN_FILE, `${JSON.stringify(manifest, null, 2)}\n`);
  console.log(`\nwrote web/emulators/manifest.json`);
}

if (flags.includes('--check')) {
  const drift = [];
  const blocked = [];
  for (const [i, { cart, measured, problems }] of results.entries()) {
    for (const field of PINNED) {
      if (previous[i][field] === undefined) {
        drift.push(`${cart.port}.${field} (never pinned)`);
      } else if (JSON.stringify(previous[i][field]) !== JSON.stringify(measured[field])) {
        drift.push(`${cart.port}.${field} (pinned ${previous[i][field]}, measured ${measured[field]})`);
      }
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
  const ok = drift.length === 0 && blocked.length === 0;
  console.log(ok ? '\nCHECK OK: every cart matches its pin and a v4 host can run it.' : '');
  process.exit(ok ? 0 : 1);
}
