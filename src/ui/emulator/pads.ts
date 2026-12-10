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
 * **What a face bit does is not its name, and the pixels cannot tell you.** Each key
 * below carries a promise — `z` *engages* — and the promise is checked against what the
 * cartridge's own RAM says it did. `scripts/pad_probe.mjs` runs each served cart on the
 * page's own channel (`openCart` in `host.ts`, not a core romdev loads), one bit at a
 * time against a no-button control, and reads the cartridge's state out of the cart's
 * linear memory: the served SNES cart keeps the 65816's WRAM at the address its linker
 * gave it, so `ui_message` is linear `0x2054`, which is `7e:2054` in
 * `snes/scoundrel.luna.sym`. The handhelds keep no text in RAM — their strings are
 * drawn as tiles, and the ASCII in their memory is the compiled format literals — so
 * their face bits are read as the engine's own number: the bytes that go `20 → 17`
 * under the framebuffer, which is health being paid to the room. Measured on the pinned
 * carts, that scan reads 5 bytes at `0xc074 0xc156 0x19175 0x1921f 0x19800` on the Game
 * Boy's `1 << 1` and none on its `1 << 0`, and 5 bytes at `0xc088 0xc16a 0xd1ce 0xd1eb
 * 0xdb00` on the Game Gear's `1 << 0` and none on its `1 << 1` — the same 20 → 17 the
 * SNES pays at `ui_game` + 0. What a handheld's line *says* is not machine-checked on a
 * handheld, and the gate says so on those rows rather than reporting a string match.
 *
 * Measured 2026-12-10 on the three carts the manifest pins, one bit held for three
 * frames at frame 90 (`120` for the SNES) against the same run holding nothing, read at
 * frame 120:
 *
 * | bit | What the cartridge does with it |
 * | --- | --- |
 * | `1 << 0` | Game Boy: 829 pixels and the health scan pays **nothing** — its B, the avoid, the line `gb/src/ui/gb/play.c:200` prints as `YOU SLIPPED PAST THE ROOM`. Game Gear: **5 bytes go 20 → 17** — its B1, the engage. SNES: prints `YOU SLIPPED PAST THE ROOM` — **its B, the avoid** |
 * | `1 << 1` | Game Boy: **5 bytes go 20 → 17** — its A, the engage, `THE <card> HITS YOU FOR <n>` at `gb/src/ui/gb/play.c:97`. Game Gear: 1 061 pixels and **no byte** of health — its B2, the avoid. SNES: prints `THE 3S HITS YOU FOR 3`, health 20 → 17 at linear `0x2000`, the room 4 cards → 3 — **its A, the engage** |
 * | `1 << 2` | Nothing on any of the three: no text, no health, 0 moved pixels. It is the SNES's Y, and `snes/src/ui/snes/ui.c` reads no `KEY_Y` |
 * | `1 << 3` | SNES: prints `THAT WEAPON IS TOO WORN OUT` — **its X**, the weapon attack, the row `ui.c:362` names `X FIGHT WITH WEAPON: %d DAMAGE`. The two handhelds answer nothing on it |
 * | `1 << 4` `1 << 5` | Its L and R: nothing on any cart |
 * | `1 << 6` | START. Game Boy and Game Gear: only at the title; mid-room 0 bytes. SNES: **mid-room it deals a new game too** — the room's four cards change (`ui.c` calls `new_game()` on START outside the title and game-over screens) |
 * | `1 << 7` | Game Boy's SELECT: 230 pixels on the weapon row, where `gb/src/ui/gb/screen.c:596` prints `WEAPON <name>`. Game Gear has no SELECT. SNES: nothing — the console has the button, this cartridge answers no action on it |
 * | `1 << 8` `1 << 10` | Game Boy: the cursor box. Game Gear: only `1 << 10` moves the cursor; `1 << 8` is its weapon switch. SNES: `ui_cursor` 0 → 3, one card left. All three read UP with LEFT, which is why the pair is one action |
 * | `1 << 9` `1 << 11` | The same pair going right. Game Gear answers neither (its `handle_input` reads only LEFT and RIGHT); the SNES moves `ui_cursor` 0 → 1 |
 *
 * So the SNES has the Game Boy's face polarity, not the Game Gear's: `1 << 0` is its B
 * and `1 << 1` is its A, while the Game Gear's `1 << 0` is the engaging B1. And the
 * SNES's X is on the bit the header calls Y, on the cart that answers nothing on the
 * bit the header calls X. No header predicts any of it — `wasmcart.h` names bit 0
 * `WC_BTN_A`, `gb/gb_shim.h` names A `0x01`, `gamegear/src/ui/gg/gg_shim.h` names B1
 * `0x10`, `pvsneslib`'s `KEY_A` is `0x0080` in a 16-bit word — and each core re-maps the
 * 32-bit mask into its own device's order, so the mapping is only knowable by reading
 * the cartridge.
 *
 * This table was wrong once, and the way it went wrong is the reason it is read from
 * RAM now. The first SNES table (2026-12-10, same carts) bound `z` to `1 << 0` as
 * "engages" and `x` to `1 << 1` as "avoids", from the pixel rows each bit moved: 13 479
 * and 11 979, with row lists differing in the top line and the weapon row. Both of those
 * bits print their answer on the same text row, so the rows could not tell an engage
 * from an avoid, and the labels were a guess from the header's names. On the page, `x`
 * engaged the card and `z` avoided it — the opposite of the line the page was showing.
 * A `bytes` count is a pixel count and a `row` is a pixel row; neither is a verb.
 *
 * The words in the promises are the cartridges' own: `handle_input` in each port's
 * `play.c`/`ui.c` names the pads it reads, and the help rows the screens print —
 * `gb/src/ui/gb/screen.c:575` (`A ENGAGE  B AVOID`, `SEL WEAPON`),
 * `gamegear/src/ui/gg/screen.c:631` (`B1 ENGAGE  B2 AVOID`, `UP WEAPON`),
 * `snes/src/ui/snes/ui.c:366,362` (`A ENGAGE   B AVOID   START NEW`, `X FIGHT WITH
 * WEAPON`) — name them for the player, and they are the words in the hint's
 * parentheses. `keysHint` builds the line from the promises below, so the sentence a
 * player reads and the bit a key sends are the same data: a promise nothing is measured
 * against, a key with no promise, or a console name the bit does not answer, fails
 * `scripts/pad_probe.mjs --check` by name.
 */

/** One key: the bit it sends, the one action the page promises it does, and what the
 * cartridge's own help rows call that button.
 *
 * The promise is a third-person verb phrase (`z engages`), said in the cartridge's own
 * words, because `scripts/pad_probe.mjs --check` maps it to what the cartridge has to
 * print for the promise to be true — `engages` means the cart prints a line saying a
 * card hit the player, `avoids` means it says the room was slipped past. The name is the
 * console's word for the bit (`A`, `SELECT`, `D-pad`), which is what a player with a
 * pad on the desk is looking for; the hint puts it in parentheses after the promise. */
type KeyBinding = [key: string, bit: number, promise: string, consoleName?: string];

/** A port's pad: which keys it answers, and what to tell the player about them. */
type PortPad = { keys: KeyBinding[] };

/** Matched against `KeyboardEvent.key` lower-cased, because the same physical key
 * arrives as `Z` or `z` and a phone's on-screen keyboard sends `enter` where a
 * desktop sends `Enter`. A `Map` rather than an object literal so a key named
 * `constructor` is no key at all instead of an inherited one — the same reason the
 * tables below are `Map`s, and `DISPLAY` is one too.
 *
 * A table per port rather than one table with a port argument sprinkled through it:
 * a button that does not exist on one cartridge must not be reachable on it, and
 * `press` reports an unbound key as unbound. */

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
    ['x', 1 << 1, 'engages', 'A'], // the card hits the player: 5 bytes go 20 → 17
    ['z', 1 << 0, 'avoids', 'B'], // 829 pixels and no health paid
    ['shift', 1 << 7, 'toggles the weapon line', 'SELECT'], // 230 pixels on the weapon row
    ['arrowleft', 1 << 10, 'moves the cursor left'], // cursor −1
    ['arrowup', 1 << 8, 'moves the cursor left'], // cursor −1, the same branch as LEFT
    ['arrowright', 1 << 11, 'moves the cursor right'], // cursor +1
    ['arrowdown', 1 << 9, 'moves the cursor right'], // cursor +1, the same branch as RIGHT
    ['enter', 1 << 6, 'starts a new game at the title', 'START'], // 0 moved bytes mid-room
  ],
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
    ['z', 1 << 0, 'engages', 'B1'], // 5 bytes go 20 → 17
    ['x', 1 << 1, 'avoids', 'B2'], // 1 061 pixels and no health paid
    ['arrowup', 1 << 8, 'switches the weapon', 'UP'], // its weapon switch, not a cursor move
    ['arrowleft', 1 << 10, 'moves the cursor left'], // cursor −1
    ['arrowright', 1 << 11, 'moves the cursor right'], // cursor +1
    ['enter', 1 << 6, 'starts a new game at the title', 'START'], // 0 moved bytes mid-room
  ],
};

/** A SNES's pad, in its screen's own words — `A ENGAGE   B AVOID   START NEW` and
 * `X FIGHT WITH WEAPON` (`snes/src/ui/snes/ui.c:366,362`).
 *
 * `z` engages and `x` avoids, and the bits run the other way from the names: `1 << 1`
 * prints the hit and pays the health, `1 << 0` prints `YOU SLIPPED PAST THE ROOM`. See
 * the header of this file for the measurement, and for the first table's swapped pair.
 *
 * Two things this port does that the handhelds do not, and both are why its table is
 * its own:
 *
 * - `c` is the third face button. The bit that fights with the weapon is `1 << 3`, which
 *   `wasmcart/include/wasmcart.h` names `WC_BTN_Y`; the bit it names `WC_BTN_X`
 *   (`1 << 2`) prints nothing at all. Keying `c` to `1 << 2` would be a key that does
 *   nothing, on the row the help text says to press.
 * - `Enter` is START, and mid-room START deals a new game: the room's four cards change.
 *   The handhelds read START on the title only, so their Enter is safe and this one is
 *   not, and the promise says so.
 *
 * The bits that print nothing are not bound: `1 << 2` (its Y), `1 << 4`/`1 << 5` (its L
 * and R) and `1 << 7` (its SELECT — a SNES has one, and this cartridge answers no action
 * on it, so binding a key to it would promise a button that is not there). */
const SNES: PortPad = {
  keys: [
    ['z', 1 << 1, 'engages', 'A'], // `THE 3S HITS YOU FOR 3`, health 20 → 17 at `0x2000`
    ['x', 1 << 0, 'avoids', 'B'], // `YOU SLIPPED PAST THE ROOM`, health untouched
    ['c', 1 << 3, 'fights with the weapon', 'X'], // `THAT WEAPON IS TOO WORN OUT`
    ['arrowleft', 1 << 10, 'moves the cursor left'], // `ui_cursor` 0 → 3
    ['arrowup', 1 << 8, 'moves the cursor left'], // `ui_cursor` 0 → 3, the same branch as LEFT
    ['arrowright', 1 << 11, 'moves the cursor right'], // `ui_cursor` 0 → 1
    ['arrowdown', 1 << 9, 'moves the cursor right'], // `ui_cursor` 0 → 1, the same branch as RIGHT
    ['enter', 1 << 6, 'starts a new game mid-room too', 'START'], // its START calls `new_game()`
  ],
};

/** A port the manifest may add later (the manifest's N64 entry has no measured cart, so
 * it is not served) gets the buttons every cartridge is known to answer, a hint that
 * promises nothing it has not measured, and no invented extras. A first measurement of
 * a new port is a table of its own, with what each bit did recorded beside it. */
const UNSWEPT: PortPad = {
  keys: [
    ['z', 1 << 0, 'is the first face button'],
    ['x', 1 << 1, 'is the second face button'],
    ['arrowup', 1 << 8, 'moves the cursor up'],
    ['arrowdown', 1 << 9, 'moves the cursor down'],
    ['arrowleft', 1 << 10, 'moves the cursor left'],
    ['arrowright', 1 << 11, 'moves the cursor right'],
    ['enter', 1 << 6, 'starts a new game'],
  ],
};

/** The three carts this page serves, by the id `web/emulators/manifest.json` gives them.
 * `served` in `src/ui/web/index.ts` filters the manifest by these ids, so a port in
 * that list without an entry here gets `UNSWEPT` and no measured claims. */
const PORTS = new Map<string, PortPad>([
  ['gb', GB],
  ['gamegear', GAMEGEAR],
  ['snes', SNES],
]);

/** The tables, built once, at module load: opening and putting away a cartridge must
 * not rebuild a table it already has. */
const TABLES = new Map<string, Map<string, number>>(
  [...PORTS.entries()].map(([port, pad]): [string, Map<string, number>] => [
    port,
    new Map(pad.keys.map(([key, bit]) => [key, bit])),
  ]),
);
const UNSWEPT_TABLE = new Map(UNSWEPT.keys.map(([key, bit]) => [key, bit]));
const tableFor = (port: string): Map<string, number> => TABLES.get(port) ?? UNSWEPT_TABLE;
const padFor = (port: string): PortPad => PORTS.get(port) ?? UNSWEPT;

/** The bit one key stands for on one port's pad, or 0 for a key that cart ignores. */
export const bitFor = (port: string, key: string): number =>
  tableFor(port).get(key.toLowerCase()) ?? 0;

/** The keys one port answers, as the list its hint is expected to name. */
export const boundKeys = (port: string): string[] => [...tableFor(port).keys()];

/** What one port's pad promises, key by key: the data the hint is built from and the
 * data `scripts/pad_probe.mjs --check` holds against the cartridge's own RAM. Exported
 * for that script, so a promise is stated once — in this file — and read, not copied,
 * by the gate that proves it. */
export const padPromises = (port: string): KeyBinding[] => padFor(port).keys;

/** The name of a key in the sentence the player reads. `shift` is the right Shift
 * because `padKey` binds only that side, and an arrow key is named by its direction:
 * a hint that says `arrowleft` is a hint the player has to translate. A `Map` for the
 * same reason the tables are. */
const DISPLAY = new Map<string, string>([
  ['enter', 'Enter'],
  ['shift', 'right Shift'],
  ['arrowleft', 'left'],
  ['arrowright', 'right'],
  ['arrowup', 'up'],
  ['arrowdown', 'down'],
]);
const display = (key: string): string => DISPLAY.get(key) ?? key;

/** Keys as the subject of a sentence: `z`, `left and up`, `left, up and right`. */
const subject = (keys: string[]): string =>
  keys.length === 1 ? keys[0] : `${keys.slice(0, -1).join(', ')} and ${keys[keys.length - 1]}`;

/** The same promise said of more than one key: `z engages` and `x engages` become
 * `z and x engage`. Every promise in these tables is a verb phrase in the third person
 * singular, so the plural is the same phrase without the ending — and the ending is
 * `es`, not `s`, after `sh`, `ch`, `x`, `s` and `z`: `switches the weapon` becomes
 * `switch the weapon`, not `swithe the weapon`. */
const plural = (promise: string): string =>
  /(sh|ch|x|s|z)es\b/.test(promise) ? promise.replace(/es\b/, '') : promise.replace(/s\b/, '');

/** What the page tells the player about one port's pad, built from the promises in that
 * port's table: a key with no promise, or a promise no key has, cannot appear.
 *
 * The wording is the cartridge's, and the sentence is a listing of the table in the
 * table's own order, because a hint written by hand next to a table drifts from it —
 * the SNES hint was right about `z` and `x` while the bits were swapped, which is the
 * most a hand-written line can be right by: one half of it true. */
export const keysHint = (port: string): string => {
  const groups: { keys: string[]; promise: string; name?: string }[] = [];
  for (const [key, , promise, name] of padFor(port).keys) {
    const group = groups.find((g) => g.promise === promise);
    if (group === undefined) groups.push({ keys: [display(key)], promise, name });
    else group.keys.push(display(key));
  }
  return `${groups
    .map((g) => {
      const said = `${subject(g.keys)} ${g.keys.length > 1 ? plural(g.promise) : g.promise}`;
      return g.name === undefined ? said : `${said} (${g.name})`;
    })
    .join(', ')}.`;
};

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
