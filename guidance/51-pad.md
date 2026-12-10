# 51. The pad

Answers: **which bit is which button on your core, how to find out, and how to build a gate that
catches a wrong table.** This is the phase that produced Scoundrel's worst bug, so it gets its own doc.

## 1. The input word, and why you cannot look it up

A wasm cart's input is a 32-bit **libretro bit field** (the enum in
[`libretro.h`](links.md)): the spatial directions are bits 0-3, then the face buttons, then L/R, SELECT,
START. The names in the cart's own headers are **not** that field: `wasmcart.h` names bit 0 `WC_BTN_A`,
Scoundrel's Game Boy shim names A `0x01`, the Game Gear shim names B1 `0x10`, and pvsneslib's `KEY_A` is
`0x0080` in a 16-bit word. Each core re-maps the mask into its own device's order, and **nothing in any
header predicts the result.**

So: the table is a measurement, per core, on your cart. The upstream field is the vocabulary
([`links.md`](links.md)); the answer is in your cartridge's behaviour.

## 2. What measuring produces (worked example)

Scoundrel, measured 2026-12-10 on the pinned carts: one bit held for three frames at frame 90 **against a
no-button control**, read at frame 120. Read it as a demonstration of the shape, not as a table for your
game.

| bit         | Game Boy                                          | Game Gear                                                    | SNES                                                                         |
| ----------- | ------------------------------------------------- | ------------------------------------------------------------ | ---------------------------------------------------------------------------- |
| `1 << 0`    | **B, the avoid**: 829 pixels, health pays nothing | **B1, the engage**: 5 bytes go 20 → 17                       | **B, the avoid**: prints `YOU SLIPPED PAST THE ROOM`                         |
| `1 << 1`    | **A, the engage**: 5 bytes go 20 → 17             | **B2, the avoid**: 1 061 pixels, no health                   | **A, the engage**: `THE 3S HITS YOU FOR 3`, health 20 → 17, room 4 cards → 3 |
| `1 << 2`    | nothing                                           | nothing                                                      | **dead**: no text, no health, 0 pixels (the header's X)                      |
| `1 << 3`    | nothing                                           | nothing                                                      | **X, the weapon attack**: `THAT WEAPON IS TOO WORN OUT`                      |
| `1 << 4`/5  | L and R, nothing on any cart                      | L and R, nothing                                             | L and R, nothing                                                             |
| `1 << 6`    | START, title only (0 bytes mid-room)              | START, title only                                            | START, **and mid-room it deals a new game**                                  |
| `1 << 7`    | SELECT: 230 pixels on the weapon row              | no such button                                               | nothing (the console has SELECT, the cartridge answers no action)            |
| `1 << 8`/10 | the cursor pair going left                        | `1 << 8` is the **weapon switch** (UP), `1 << 10` the cursor | `ui_cursor` 0 → 3 (one card left)                                            |
| `1 << 9`/11 | the cursor pair going right                       | neither moves the cursor                                     | `ui_cursor` 0 → 1                                                            |

Three findings only a measurement could produce: the two handhelds' face buttons are **opposite ways
round** (Game Boy engages on `1 << 1`, Game Gear on `1 << 0`); the SNES's face order is the **Game Boy's**,
not the Game Gear's, and its X is on the bit the header calls Y; and **16 of the 36 bit runs (12 bits ×
3 carts) move no byte of the frame at all** — and "no pixels moved" is not "the core ignores the bit",
because on the SNES the answer is in text and the D-pad's motion is at the cursor, not in a whole-frame
hash.

## 3. The method, in the order that worked

1. **Boot to a state you can interpret, and read the strongest signal available.** On the SNES that is
   **the game's own words**: the served cart keeps the 65816's WRAM at the address its linker gave it, so
   the message buffer is linear `0x2054` and health is an integer at the state's base + 0. A pixel scan is
   **weaker evidence**, and it produced the wrong answer here.
2. **One bit per run, and a control run immediately after each**, on the same boot: the input word
   persists, so a run without a control proves nothing.
3. **Name each bit by what the game says.** The SNES's help row prints `X FIGHT WITH WEAPON: %d DAMAGE`,
   so the bit that prints `THAT WEAPON IS TOO WORN OUT` is X. A bit that names no row and does nothing is
   dead, and gets no key.
4. **One key table per port.** A button that does not exist on one cartridge must not be reachable on it.
5. **Write a promise per key** (`z` _engages_) **in the console's own words**, and **generate the
   on-screen hint from the promises**, so the sentence a player reads and the bit a key sends are the same
   data. A hint written in prose drifts from the table within a week; a hint computed from it cannot.
6. **The gate re-reads the promises from the built artifact** and holds each against the cartridge:
   Scoundrel's `scripts/pad_probe.mjs --check` loads the **built** `dist/ui/emulator/pads.js` and maps each
   promise to the text the cart has to print. (Reading `dist/`, not the source, is the point: it proves the
   artifact ships the claim.)
7. **On the handhelds the byte scan _is_ the method**: they keep no text in RAM (their strings are tiles),
   so the engage bits are the ones that move bytes below the framebuffer — measured 5 bytes each, 20 → 17.
   The gate reports those rows as **unchecked-by-text** rather than claiming a string match.
8. **A report from a player is data.** Scoundrel's table above is the **second** SNES table: the first was
   built from pixel rows, shipped, and a player said "`x` is A and it engaged the card" — the opposite of
   what the rows implied, and the text read out of RAM agreed with the player
   (`SNES_TASKS.md:461-467`).

## 4. The START frame, and the seed that goes with it

The frame a press lands on is per core, found by sweeping the window (Scoundrel, measured 2026-12-10):
START engages at port frame **8** on the Game Boy, **24** on the Game Gear, **7** on the SNES. If your RNG
seeds from the frame counter, then **the seed a press buys is a measured property**: Scoundrel's
`create_game` burns one round of the LCG at the deal, so `seed_of(8)` is the seed to assert, and a "same
seed" claim has to name the frame it read.

The gate's bound here is delicate and worth stating: shifting the expected START frame by **one** passes,
because the control run holds START too and a table of differences cancels a shift both runs share; so
the gate **pins the count to a few frames and no further** (`SNES_TASKS.md:500-506`).

## 5. The gate, and its teeth

Scoundrel's shape (`scripts/pad_probe.mjs`, `src/ui/emulator/pads.ts`, `tests/emulator-pads.test.ts`):

- **36 bit runs** on 3 pinned carts, each with its control run, against a recorded expectation table;
- every bound key's **promise held against what the cartridge itself printed**;
- the host-side half: the on-screen hint is **recomputed from the table**, so a hint that disagrees with
  the bits fails a unit test;
- the runs are pinned to a cart hash, and a cart hash change re-measures the table.

Measured teeth (`SNES_TASKS.md:500-506`):

| Reversal                                                      | Result                                                                                                                            |
| ------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------- |
| swap two SNES **promises**, bits untouched                    | 2 named problems: `snes z (1 << 1) promises "avoids" … health 17` — and the **old pixel-diff gate could not see the swap at all** |
| swap the face bits in the table                               | `tests/emulator-pads.test.ts` fails (1 of 24)                                                                                     |
| one byte of a lie about the SNES weapon bit (13 684 → 13 683) | exits 1, naming `snes y`                                                                                                          |
| `START_AT.snes` 7 → 12                                        | exits 1, 8 problems (7 → 8 passes, see §4)                                                                                        |

## 6. The keyboard side of the pad

- Keys per port, one table, with the **console's own word** for each button in the row, so the hint can be
  generated from data.
- Do not bind keys that are browser/UI chrome (Ctrl+R, Ctrl+S, F5, F12) — the page has to keep working.
- Focus: the canvas is not a keyboard target by default. Put `tabindex="0"` on the container, show a
  "click to play" state, and make the first keypress the focus event.
- `preventDefault` on the keys you own, so the D-pad does not scroll the page.
- Gamepad hardware: the Gamepad API is poll-based (`navigator.getGamepads()` per frame), buttons are
  edges, and `gamepadconnected` is a user-gesture-gated event. Map hardware buttons to the **same** key
  table, not to raw libretro bits. See [`52-page-host.md`](52-page-host.md) §5.
- Not measured, and worth measuring on your project: a DOM-level pad test in a real browser (Scoundrel's
  gates drive the page's host in Node, never Chrome), and what a real gamepad's mapping looks like on each
  port.
