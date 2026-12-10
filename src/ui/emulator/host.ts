/** The browser's half of an emulator cart: what the page writes into a cart every
 * frame and what it reads back.
 *
 * A cart is one WebAssembly module containing the emulator core and the cartridge,
 * with no JavaScript imports of its own — measured for both of this project's carts
 * (`imports: 0` in `web/emulators/manifest.json`), which is what makes this file
 * a complete host rather than a shim over someone else's host. The contract below
 * is wasmcart's ABI v4, and every offset in it was read out of a real cart:
 * `scripts/emulator-carts.mjs --check` pins that reading, and `research/wasm-emulators/README.md`
 * holds the numbers.
 *
 * What this host does *not* do is audio. The ring would start at `audioPtr`, `audioCap`
 * counts stereo frames so the ring is `audioCap * 4` bytes of int16 while `flags` is
 * clear, and `audioWritePtr` is the address of the u32 the cart keeps its write
 * cursor in. Both carts fill that ring with silence (`sound.peakSample: 0`), which is
 * a measured fact rather than an assumption, so no `AudioContext` is wired.
 */

/** `wc_info_t`, in u32 slots. `wc_get_info()` returns the address of this struct in
 * the cart's own memory; only the fields below are read, by index. */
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
] as const;

/** A v4 cart a canvas host can run must export all of these. */
const REQUIRED = ['memory', 'wc_get_info', 'wc_init', 'wc_render'] as const;

export type Cart = {
  width: number;
  height: number;
  init(): void;
  /** Port 0's pad, as the `WC_BTN_*` bitmask — see `pads.ts` for the keys. */
  press(buttons: number): void;
  /** The clock: `time_ms`, `delta_ms` in milliseconds, then the frame counter. */
  writeTime(frame: number, timeMs: number, deltaMs: number): void;
  render(): void;
  /** The frame as RGBA, top-down, `width * height * 4` bytes: a fresh view on
   * every call, in case the cart grew its memory and detached an older view. */
  pixels(): Uint8ClampedArray;
  /** The cart's whole linear memory, as one `ArrayBuffer`: the framebuffer, the
   * core's tables, and the cartridge's own RAM. The page draws and presses and never
   * reads this; `scripts/pad_probe.mjs` does, because what a pad bit decides is on the
   * cartridge's side of the core — the text `ui_message` holds is not recoverable from
   * the pixels, which is how a face button got labelled with the other button's action.
   * A fresh view on every call, for the same reason as `pixels()`. */
  memory(): ArrayBuffer;
};

const arrayBuffer = (exported: unknown): ArrayBuffer => {
  const value =
    typeof exported === 'object' && exported !== null
      ? ((exported as Record<string, unknown>).value ??
        (exported as Record<string, unknown>).buffer ??
        exported)
      : exported;
  if (!(value instanceof ArrayBuffer)) {
    throw new Error('the cart exports no memory this host can read pixels from');
  }
  return value;
};

export const openCart = async (bytes: ArrayBuffer): Promise<Cart> => {
  const compiled = await WebAssembly.compile(bytes);
  const names = WebAssembly.Module.exports(compiled).map((entry) => entry.name);
  const missing = REQUIRED.filter((name) => !names.includes(name));
  if (missing.length > 0) {
    throw new Error(`not a cart this page can run: missing ${missing.join(', ')}`);
  }
  if (WebAssembly.Module.imports(compiled).length > 0) {
    throw new Error('this cart needs a JavaScript host, and the page provides none');
  }
  const exports = new WebAssembly.Instance(compiled, {}).exports as unknown as Record<
    string,
    unknown
  >;
  const callable = (name: string): CallableFunction => {
    const value = exports[name];
    if (typeof value !== 'function') {
      throw new Error(`${name} is not a function this host can call`);
    }
    return value;
  };
  const buffer = arrayBuffer(exports.memory);
  const view = new DataView(buffer, 0, buffer.byteLength);
  const info = (callable('wc_get_info') as () => number)();
  const field = (name: (typeof INFO)[number]): number =>
    view.getUint32(info + INFO.indexOf(name) * 4, true);
  if (field('version') !== 4) {
    throw new Error(`the cart speaks ABI v${field('version')}, this host speaks v4`);
  }
  // The same invariants the pinning script checks, checked again in the browser:
  // a cart served from a cache is not the cart that was pinned.
  for (const [name, label] of [
    ['flags', 'features this host does not implement'],
    ['gpuApi', 'a GPU pipeline this host does not run'],
    ['pointerPtr', 'pointer input this host does not track'],
    ['keysPtr', 'a keyboard channel this host does not use'],
    ['wheelPtr', 'a mouse wheel this host does not read'],
  ] as const) {
    if (field(name) !== 0) {
      throw new Error(`the cart asks for ${name}: ${label}`);
    }
  }
  const width = field('width');
  const height = field('height');
  const fbPtr = field('fbPtr');
  const inputPtr = field('inputPtr');
  const timePtr = field('timePtr');
  return {
    width,
    height,
    init: () => {
      callable('wc_init')();
    },
    press: (buttons: number): void => {
      view.setUint32(inputPtr, buttons, true);
    },
    writeTime: (frame: number, timeMs: number, deltaMs: number): void => {
      view.setFloat64(timePtr, timeMs, true);
      view.setFloat64(timePtr + 8, deltaMs, true);
      view.setUint32(timePtr + 16, frame, true);
    },
    render: () => {
      callable('wc_render')();
    },
    pixels: () => new Uint8ClampedArray(buffer, fbPtr, width * height * 4),
    memory: () => buffer,
  };
};
