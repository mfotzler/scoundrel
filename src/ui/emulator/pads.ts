/** The keyboard this page has, mapped to the pad a cart expects.
 *
 * The bit values are wasmcart's — `WC_BTN_*` in `wasmcart/include/wasmcart.h` — because
 * the mask is what the cart's own core maps onto the cartridge's pad. A port's pad
 * constants are a different thing: `gb/gb_shim.h` spells START `0x08`, and sending that
 * bit to a cart is silent, the cart simply never hears the button.
 *
 * Only the buttons a Game Boy or a Game Gear actually answers are bound: the cross and
 * the two face buttons, plus START to begin a run. X, Y, L, R and SELECT have bits in
 * the ABI and no hardware on either cartridge, so no key reaches them.
 */

const BTN = {
  a: 1 << 0,
  b: 1 << 1,
  x: 1 << 2,
  y: 1 << 3,
  l: 1 << 4,
  r: 1 << 5,
  start: 1 << 6,
  select: 1 << 7,
  up: 1 << 8,
  down: 1 << 9,
  left: 1 << 10,
  right: 1 << 11,
} as const;

/** Matched against `KeyboardEvent.key` lower-cased, because the same physical key
 * arrives as `Z` or `z` and a phone's on-screen keyboard sends `enter` where a
 * desktop sends `Enter`. A Map rather than an object literal so a key named
 * `constructor` is no key at all instead of an inherited one.
 *
 * Two face buttons, side by side the way they sit on the cartridge: B left of A,
 * hence `z` for B and `x` for A. */
const KEYS = new Map<string, number>([
  ['arrowup', BTN.up],
  ['arrowdown', BTN.down],
  ['arrowleft', BTN.left],
  ['arrowright', BTN.right],
  ['z', BTN.b],
  ['x', BTN.a],
  ['enter', BTN.start],
]);

/** What the page tells the player, kept next to the table it describes. */
export const KEYS_HINT = 'Arrows move the cursor, z and x are the cartridge buttons, Enter starts.';

/** The bit one key stands for, or 0 for a key the cart would ignore. */
export const bitFor = (key: string): number => KEYS.get(key.toLowerCase()) ?? 0;

export class Pads {
  #held = 0;

  /** A key that means nothing to a cart is reported as such, so the page can say
   * the player pressed something the cartridge has no button for. */
  press(key: string): boolean {
    const bit = bitFor(key);
    if (bit === 0) {
      return false;
    }
    this.#held |= bit;
    return true;
  }

  release(key: string): boolean {
    const bit = bitFor(key);
    if (bit === 0) {
      return false;
    }
    this.#held &= ~bit;
    return true;
  }

  /** The mask a cart reads: what is down now, not what happened. Both carts want
   * it rewritten every frame, and an unheld pad is zero. A held pad is unchanged
   * by the repeats a browser sends while a key stays down. */
  bits(): number {
    return this.#held;
  }
}
