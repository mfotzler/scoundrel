/** The keyboard this page has, mapped to the pad one port's cartridge answers.
 *
 * The bits are wasmcart's — `WC_BTN_*` in `wasmcart/include/wasmcart.h` — because the
 * mask is what the cart's own core takes, and the core is what turns it into the
 * cartridge's pad. A port's pad constants are a different thing again: `gb/gb_shim.h`
 * spells START `0x08`, and sending that bit to a cart is silent — the cart never hears
 * the button. So the only spelling used below is `1 << n`, with the ABI name where a
 * reader would want it:
 *
 * ```text
 * 1 << 0  1 << 1     WC_BTN_A  WC_BTN_B     the two face buttons
 * 1 << 2  1 << 3     WC_BTN_X  WC_BTN_Y     (the SNES answers its X on bit 3)
 * 1 << 4  1 << 5     WC_BTN_L  WC_BTN_R
 * 1 << 6  1 << 7     WC_BTN_START  WC_BTN_SELECT
 * 1 << 8  1 << 9  1 << 10  1 << 11   WC_BTN_UP  DOWN  LEFT  RIGHT
 * ```
 *
 * **What a face bit does is not its name.** All three served carts were driven through
 * `openCart` in `host.ts` — the page's own channel, not a core romdev loaded — at the
 * same room card and the same frame, one bit at a time, and the bytes each bit moved
 * were read off the raw RGBA frames (`scripts/pad_probe.mjs`, twelve bits per cart and
 * a no-button control per cart, so 36 runs; the handhelds measured 2026-12-09 on
 * `web/emulators/gb.wasm` `734bfb59…` 1 866 015 B and `web/emulators/gamegear.wasm`
 * `473295b3…` 4 614 274 B, the SNES and the four bits those two had not been driven
 * with 2026-12-10 on `web/emulators/snes.wasm` `ff7bb5a0…` 42 698 264 B). A `byte` is
 * one pixel's red channel, so the count is a pixel count, and a `row` is a pixel row of
 * that frame — the SNES draws 8 px tall text, so a band like 183..190 is its text
 * row 23.
 *
 * | bit | Game Boy | Game Gear | SNES |
 * | --- | --- | --- | --- |
 * | `1 << 0` | its B: avoids. 829 bytes, rows 16..22, 48..54, 56..71, 96..102, 104..110; the card prints `THE ROOM WINS FAST` | its B1: engages. 1 496 bytes, rows 24..30, 64..103, 112..118, 120..126, 128..134; the mode line prints `ENGAGED: 5H 7S HITS YOU FOR 3` and the health line drops to 17/20 | its A: engages with the fist (`ui.c` `handle_input` → `engage(0)`). 13 479 bytes, rows 34, 36..91, 93, 111..118, 135..141, 183..190, 199..206 — the card band, the slot label, the card under the cursor, the row 23 line (`YOU MUST COMPLETE THIS ROOM`, `ui.c:368`) and the message row |
 * | `1 << 1` | its A: engages. 1 272 bytes, rows 0..6, 40..79, 88..94, 96..102, 104..110; `ENGAGED: 5H 7S HITS YOU FOR 3`, health 20/20 → 17/20 | its B2: avoids. 1 061 bytes, rows 40..46, 72..78, 80..95, 120..126, 128..134 | its B: avoids (`avoid()`). 11 979 bytes, rows 8..13, 34, 36..91, 93, 111..125, 135..141, 199..206 — including the `HEALTH %d/%d  DECK %d` row (text row 1, `ui.c:313`), which the other bits leave alone: the room answers an avoid |
 * | `1 << 2` | 0 bytes, no row moves | 0 bytes, no row moves | the header calls this `WC_BTN_X`; the cart answers nothing on it (its Y, and `handle_input` reads no `KEY_Y`). 0 bytes, no row moves |
 * | `1 << 3` | 0 bytes, no row moves | 0 bytes, no row moves | the header calls this `WC_BTN_Y`, and it is the SNES's **X**: engages with the weapon (`engage(1)`). 13 684 bytes, rows 34, 36..91, 93, 199..206 — the card band and the message row. The room's own name for this button is the line at `ui.c:362`, `X FIGHT WITH WEAPON: %d DAMAGE`, which that run did not print because it needs the cursor on a usable monster |
 * | `1 << 4`/`1 << 5` | 0 bytes each, no row moves | 0 bytes each, no row moves | its L and R: nothing. 0 bytes each, no row moves |
 * | `1 << 6` | START: at the title it deals a game (see `START_AT`); held at frame 90, mid-room, it moves 0 bytes | same: 0 bytes mid-room | START: at the title it deals a game, and **mid-room it deals a new one** — 13 333 bytes, rows 34, 36..91, 93, 111..118, 135..141. Its `handle_input` calls `new_game()` on START outside the title and game-over screens; the handhelds read START on the title only, which is why the same bit moves 0 bytes there |
 * | `1 << 7` | its SELECT: 230 bytes, rows 80..86, printing `FIGHT WITH WEAPON` on the weapon line | nothing: 0 bytes, no row of the frame moves | nothing: 0 bytes, no row moves |
 * | `1 << 8` | the cursor box: 224 bytes, rows 40..47 and 72..79 | its weapon switch: 228 bytes, rows 104..110, printing `FIGHT WITH WEAPON` | the cursor: 12 503 bytes, rows 34, 36..91, 93, 96..111, 121..125, 136..138 |
 * | `1 << 9` | the cursor box: 224 bytes, rows 40..47 and 72..79 | nothing: 0 bytes | the cursor: 12 699 bytes, rows 34, 36..91, 93, 96..111, 121..125, 135..141 |
 * | `1 << 10` | the cursor box: 224 bytes, rows 40..47 and 72..79 | the cursor box: 224 bytes, rows 65..72 and 97..104 | the cursor: 12 503 bytes, byte for byte what `1 << 8` moved |
 * | `1 << 11` | the cursor box: same as `1 << 8` | the cursor box: same as `1 << 10` | the cursor: 12 699 bytes, same as `1 << 9` |
 *
 * On the Game Boy all four arrows move the cursor and nothing else, because its
 * `handle_input` reads UP with LEFT and DOWN with RIGHT — which is why those four rows
 * are the identical byte count. The SNES reads the same two pairs, so its `1 << 8` and
 * `1 << 10` are byte for byte the same run (12 503) and `1 << 9` and `1 << 11` are the
 * other pair (12 699). The Game Gear reads only LEFT and RIGHT, so only those two move
 * its cursor (the same 224 bytes, 24 px lower because its layout sits lower), UP is its
 * weapon switch and DOWN moves nothing.
 *
 * The face-button polarity is reversed between the two handhelds, and the SNES agrees
 * with the Game Gear: `1 << 0` engages and `1 << 1` avoids on the SNES and the Game
 * Gear, and the other way round on the Game Boy. No header predicts any of it:
 * `wasmcart.h` names bit 0 `WC_BTN_A`, `gb/gb_shim.h` names A `0x01`,
 * `gamegear/src/ui/gg/gg_shim.h` names B1 `0x10`, and `pvsneslib`'s `KEY_A` is `0x0080`
 * in a 16-bit word — the recompiled SNES cart's pad shim is what re-maps the 32-bit
 * wasmcart mask into that word, and it is what the measurement reads. Each core re-maps
 * the mask into its own device's button order, and those orders differ, so the polarity
 * is only knowable by measurement. That is why this file has one table per port rather
 * than one table, why the key hints are per-port, and why `scripts/pad_probe.mjs` exists:
 * a key bound to the wrong bit presses the other cartridge's face button. The SNES has
 * the sharpest case: `wasmcart.h` calls `1 << 2` `WC_BTN_X`, and on the served cart
 * that bit moves nothing, while `1 << 3`, which the header calls Y, is the button the
 * screen calls X.
 *
 * The words in the rows are what the cartridges themselves print — `gb/src/ui/gb/play.c`,
 * `gamegear/src/ui/gg/play.c` and `snes/src/ui/snes/ui.c` `handle_input` name the pads
 * they read, and the help rows at `gb/src/ui/gb/screen.c:575` (`A ENGAGE  B AVOID`,
 * `SEL WEAPON`), `gamegear/src/ui/gg/screen.c:631` (`B1 ENGAGE  B2 AVOID`, `UP WEAPON`)
 * and `snes/src/ui/snes/ui.c:366,362` (`A ENGAGE   B AVOID   START NEW`, `X FIGHT WITH
 * WEAPON`) name them again for the player. The page's hint lines reuse those words,
 * because they are the only names for those actions that both the screen and the page
 * agree on.
 */

/** A port's pad: which keys it answers, and what to tell the player about them.

 * Matched against `KeyboardEvent.key` lower-cased, because the same physical key
 * arrives as `Z` or `z` and a phone's on-screen keyboard sends `enter` where a
 * desktop sends `Enter`. A `Map` rather than an object literal so a key named
 * `constructor` is no key at all instead of an inherited one.
 *
 * A table per port rather than one table with a port argument sprinkled through it:
 * a button that does not exist on one cartridge must not be reachable on it, and
 * `press` reports an unbound key as unbound. */
type PortPad = { keys: [string, number][]; hint: string };

/** A Game Boy's pad, in its screen's own words — `A ENGAGE  B AVOID` and
 * `SEL WEAPON START NEW` (`gb/src/ui/gb/screen.c:575-576`). All four arrow keys move
 * the cursor, because its `handle_input` reads UP with LEFT and DOWN with RIGHT.
 *
 * The key only this cartridge has is SELECT. It is bound to Shift, on the right side
 * of the letter row next to Enter, the way SELECT sits next to the face buttons on
 * the console, and the hint says "right Shift" because a left Shift is bound to
 * nothing: two keys doing one action makes the line shown to the player a lie about
 * the other one. Deciding which Shift a key event is cannot come from
 * `KeyboardEvent.key`, which spells both of them `Shift` — see `padKey` below. */
const GB: PortPad = {
  keys: [
    ['z', 1 << 0], // its B: avoid
    ['x', 1 << 1], // its A: engage
    ['shift', 1 << 7], // its SELECT: the weapon line
    ['arrowleft', 1 << 10], // cursor −1
    ['arrowup', 1 << 8], // cursor −1, the same branch as LEFT
    ['arrowright', 1 << 11], // cursor +1
    ['arrowdown', 1 << 9], // cursor +1, the same branch as RIGHT
    ['enter', 1 << 6], // its START: a new game
  ],
  hint:
    'Left, right, up and down move the cursor, x is A and engages, z is B and avoids, ' +
    'right Shift is SELECT and toggles the weapon, Enter starts a new game.',
};

/** A Game Gear's pad, in its screen's own words — `B1 ENGAGE  B2 AVOID` and
 * `UP WEAPON START NEW` (`gamegear/src/ui/gg/screen.c:631-632`). The face-button
 * polarity is the other way round from the Game Boy's, which is the clearest single
 * reason this file cannot hold one table: `z` engages here and avoids there.
 *
 * No Shift, and no DOWN. The Game Gear has no SELECT — its weapon switch is the d-pad's
 * UP, already bound — and a Game Gear's `handle_input` reads only LEFT and RIGHT, so
 * both keys were measured moving no byte of the frame at all. */
const GAMEGEAR: PortPad = {
  keys: [
    ['z', 1 << 0], // its B1: engage
    ['x', 1 << 1], // its B2: avoid
    ['arrowup', 1 << 8], // its weapon switch, not a cursor move
    ['arrowleft', 1 << 10], // cursor −1
    ['arrowright', 1 << 11], // cursor +1
    ['enter', 1 << 6], // its START: a new game
  ],
  hint:
    'Left and right move the cursor, up toggles the weapon, ' +
    'z is B1 and engages, x is B2 and avoids, Enter starts a new game.',
};

/** A SNES's pad, in its screen's own words — `A ENGAGE   B AVOID   START NEW` and
 * `X FIGHT WITH WEAPON` (`snes/src/ui/snes/ui.c:366,373`).
 *
 * The face polarity is the Game Gear's, not the Game Boy's: `z` engages, `x` avoids —
 * measured 2026-12-10 on `web/emulators/snes.wasm` `ff7bb5a0…` 42 698 264 B, at
 * `START_AT` 7, one bit held at frames 90..92 against a run that holds nothing, read at
 * frame 120 (`scripts/pad_probe.mjs`).
 *
 * Two things this port does that the handhelds do not, both of them measured and both
 * of them the reason its table is its own:
 *
 * - `c` is the third face button. The bit that fights with the weapon is `1 << 3`, which
 *   `wasmcart/include/wasmcart.h` names `WC_BTN_Y`, and the bit it names `WC_BTN_X`
 *   (`1 << 2`) moves 0 bytes; `ui.c`'s `handle_input` reads `KEY_X` and no `KEY_Y`, so
 *   the served cart's shim answers the screen's X on bit 3. Keying `c` to `1 << 2` would
 *   be a key that does nothing, on the row the help text says to press.
 * - START is live mid-room. `1 << 6` moved 13 333 bytes at frame 120 — its
 *   `handle_input` calls `new_game()` on START outside the title and game-over screens,
 *   where the Game Boy and the Game Gear read START on the title only and move 0 bytes
 *   mid-room. The hint says so, because the page's Enter is that button and a player
 *   who means to pause loses the run.
 *
 * All four arrows are bound: `1 << 8` and `1 << 10` moved byte for byte the same
 * 12 503 pixels, and `1 << 9` and `1 << 11` the same 12 699, because `handle_input`
 * reads `KEY_LEFT | KEY_UP` as one branch and `KEY_RIGHT | KEY_DOWN` as the other. The
 * bits that moved nothing are not bound: `1 << 2` (its Y), `1 << 4`/`1 << 5` (its L and
 * R) and `1 << 7` (its SELECT — a SNES has one, and this cartridge answers no action
 * on it, so binding a key to it would promise a button that is not there). */
const SNES: PortPad = {
  keys: [
    ['z', 1 << 0], // its A: engage
    ['x', 1 << 1], // its B: avoid
    ['c', 1 << 3], // its X: fight with the equipped weapon
    ['arrowleft', 1 << 10], // cursor −1
    ['arrowup', 1 << 8], // cursor −1, the same branch as LEFT
    ['arrowright', 1 << 11], // cursor +1
    ['arrowdown', 1 << 9], // cursor +1, the same branch as RIGHT
    ['enter', 1 << 6], // its START: a new game, mid-room included
  ],
  hint:
    'Left, right, up and down move the cursor, z is A and engages, x is B and avoids, ' +
    'c is X and fights with the weapon, Enter is START and starts a new game — mid-room too.',
};

/** A port the manifest may add later (the manifest's N64 entry has no measured cart, so
 * it is not served) gets the buttons every cartridge is known to answer, a hint that
 * claims nothing about what its face buttons do, and no invented extras. A first
 * measurement of a new port is a table of its own, with what each bit moved
 * recorded beside it. */
const UNSWEPT: PortPad = {
  keys: [
    ['z', 1 << 0],
    ['x', 1 << 1],
    ['arrowup', 1 << 8],
    ['arrowdown', 1 << 9],
    ['arrowleft', 1 << 10],
    ['arrowright', 1 << 11],
    ['enter', 1 << 6],
  ],
  hint: 'Left, right, up and down move the cursor, z and x are the face buttons, Enter starts a new game.',
};

/** The three carts this page serves, by the id `web/emulators/manifest.json` gives them.
 * `served` in `src/ui/web/index.ts` filters the manifest by these ids, so a port in
 * that list without an entry here gets `UNSWEPT` and no measured claims. */
const PORTS = new Map<string, PortPad>([
  ['gb', GB],
  ['gamegear', GAMEGEAR],
  ['snes', SNES],
]);

/** The table one port answers, plus the unswept table for a port this file has not
 * measured. Both are built once, at module load: opening and putting away a cartridge
 * must not rebuild a table it already has. */
const TABLES = new Map<string, Map<string, number>>(
  [...PORTS.entries()].map(([port, pad]): [string, Map<string, number>] => [
    port,
    new Map(pad.keys),
  ]),
);
const UNSWEPT_TABLE = new Map(UNSWEPT.keys);
const tableFor = (port: string): Map<string, number> => TABLES.get(port) ?? UNSWEPT_TABLE;
const padFor = (port: string): PortPad => PORTS.get(port) ?? UNSWEPT;

/** The bit one key stands for on one port's pad, or 0 for a key that cart ignores. */
export const bitFor = (port: string, key: string): number =>
  tableFor(port).get(key.toLowerCase()) ?? 0;

/** The keys one port answers, as the list its hint is expected to name. */
export const boundKeys = (port: string): string[] => [...tableFor(port).keys()];

/** What the page tells the player about one port's pad. The wording follows the
 * cartridge's own help rows: a line that names no key for an action is a line the
 * player cannot follow, and a line that promises a button the cartridge has not got
 * is a lie about its hardware. */
export const keysHint = (port: string): string => padFor(port).hint;

/** The table entry a key event names, which is not always its `key`.
 *
 * Both Shifts arrive as `key: 'Shift'`; the side comes from `code` (`ShiftLeft`) or
 * `location` (`1` left, `2` right). A left Shift is answered as `shiftLeft`, a name no
 * port binds, because returning `Shift` would match the Game Boy's `shift` entry once
 * `press` lower-cases it: the left Shift would work, and the line shown to the player
 * would be wrong about the one key it names. A right Shift, and a Shift the browser
 * will not say the side of, is answered as `shift`.
 *
 * Accepting an unlocated Shift is deliberate: a phone's on-screen keyboard has one
 * Shift and reports it as a plain key, and refusing it would make the Game Boy's weapon
 * toggle unreachable on exactly the devices that have no other way to reach it.
 *
 * The `location` check rather than `code === 'ShiftRight'`: some layouts report
 * `code: 'Shift'` for a Shift they do locate, and a key located on the right is the
 * key the player was told to press. */
export const padKey = (event: Pick<KeyboardEvent, 'key' | 'code' | 'location'>): string => {
  if (event.key !== 'Shift') {
    return event.key;
  }
  return event.code === 'ShiftLeft' || event.location === 1 ? 'shiftLeft' : 'shift';
};

export class Pads {
  #held = 0;
  #table: Map<string, number>;

  /** Which cartridge this pad is for, so no key reaches a button it has not got.
   * The page has the port id at the call site: `ServedPort.port` is what the manifest
   * lists. */
  constructor(port: string) {
    this.#table = tableFor(port);
  }

  /** A key that means nothing to a cart is reported as such, so the page can say
   * the player pressed something the cartridge has no button for. */
  press(key: string): boolean {
    const bit = this.#table.get(key.toLowerCase()) ?? 0;
    if (bit === 0) {
      return false;
    }
    this.#held |= bit;
    return true;
  }

  release(key: string): boolean {
    const bit = this.#table.get(key.toLowerCase()) ?? 0;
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
