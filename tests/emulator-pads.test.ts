import { describe, expect, it } from 'vitest';
import { bitFor, boundKeys, keysHint, padKey, padPromises, Pads } from '../src/ui/emulator/pads';

// The three carts the page serves, by the id `web/emulators/manifest.json` gives them.
// What each bit does is measured, not assumed: `scripts/pad_probe.mjs` drives each cart
// through the page's own host, records the rows of the frame each bit moves and the
// bytes that pay health, and on the SNES reads the cartridge's own RAM for the line it
// printed (measured 2026-12-09 for the handhelds, 2026-12-10 for the SNES). The face
// bits are the opposite way round on the Game Gear and the other two — the SNES's
// engaging A is `1 << 1`, the bit `wasmcart/include/wasmcart.h` calls B, and its
// weapon is the bit the header calls Y — and these tests are the encoded form of those
// measurements.
//
// The first SNES table had that pair the other way round, which is why the polarity is
// asserted by name here: on the page `x` engaged the card while the line beside it said
// `x is B and avoids`. The rows of the frame could not tell the two bits apart, because
// both print their answer on the same text row.
const PORTS = ['gb', 'gamegear', 'snes'];

/** A key as the hint spells it, restated here from `DISPLAY` in the module: a test that
 * spells a key the way the code does proves nothing about the sentence a player reads. */
const SPOKEN_KEYS: Record<string, string> = {
  arrowleft: 'left',
  arrowright: 'right',
  arrowup: 'up',
  arrowdown: 'down',
  enter: 'Enter',
  shift: 'right Shift',
};

/** A promise's verb, said of one key or of several: `engages`, or `engage` (with the
 * rest of the phrase kept: `moves the cursor left` → `move the cursor left`). */
const verbOf = (promise: string, pluralForm: boolean): string => {
  if (!pluralForm) return promise;
  const [verb, ...rest] = promise.split(' ');
  const stem = /(sh|ch|x|s|z)es$/.test(verb) ? verb.slice(0, -2) : verb.slice(0, -1);
  return [stem, ...rest].join(' ');
};

/** The table's keys grouped by promise, in the order the table lists them, with the
 * console's word for that button. */
const promised = (port: string): Map<string, { keys: string[]; name?: string }> => {
  const groups = new Map<string, { keys: string[]; name?: string }>();
  for (const [key, , promise, name] of padPromises(port)) {
    const group = groups.get(promise);
    if (group === undefined) groups.set(promise, { keys: [key], name });
    else group.keys.push(key);
  }
  return groups;
};

describe('the bits a key stands for', () => {
  it('uses the bits the cart defines rather than the ones the port defines', () => {
    // `gb/gb_shim.h` spells START `0x08` and `gamegear/src/ui/gg/gg_shim.h` spells B1
    // `0x10`: those are the port-side protocol for a different wire, and a bit like that
    // reaches the cart as nothing at all. Every bit below is a `WC_BTN_*` instead — the
    // spellings `scripts/pad_probe.mjs` measured the cores answering.
    for (const port of PORTS) {
      expect(bitFor(port, 'Enter')).toBe(1 << 6);
      expect(bitFor(port, 'ArrowLeft')).toBe(1 << 10);
      expect(bitFor(port, 'ArrowRight')).toBe(1 << 11);
    }
  });

  it("puts each cart's engaging key on the bit its cartridge answers engagement on", () => {
    // The two handhelds share this spelling and the SNES does not, which is the whole
    // reason there are three tables. Measured on the pinned carts: the Game Boy's
    // `1 << 1` pays 5 bytes of health and the Game Gear's `1 << 0` pays 5 bytes, and
    // the SNES's `1 << 1` prints `THE 3S HITS YOU FOR 3` with health 20 → 17.
    expect(bitFor('gb', 'x')).toBe(1 << 1);
    expect(bitFor('gb', 'z')).toBe(1 << 0);
    expect(bitFor('gamegear', 'z')).toBe(1 << 0);
    expect(bitFor('gamegear', 'x')).toBe(1 << 1);
    expect(bitFor('snes', 'z')).toBe(1 << 1);
    expect(bitFor('snes', 'x')).toBe(1 << 0);
  });

  it('reaches SELECT only on the cart that has a SELECT', () => {
    // Measured: the Game Boy's weapon line changes (230 bytes at rows 80..86); the Game
    // Gear's run is byte-identical to the control, and its weapon switch is UP
    // (`gamegear/src/ui/gg/play.c` reads `PAD_UP`); the SNES's SELECT also moves no byte
    // of the frame, and its arrows are all live.
    expect(bitFor('gb', 'shift')).toBe(1 << 7);
    expect(bitFor('gamegear', 'shift')).toBe(0);
    expect(bitFor('gamegear', 'arrowup')).toBe(1 << 8);
    expect(bitFor('snes', 'shift')).toBe(0);
    expect(bitFor('snes', 'arrowup')).toBe(1 << 8);
  });

  it('reaches DOWN only on the cart whose d-pad reads it', () => {
    // The Game Boy's `handle_input` reads DOWN with RIGHT, so all four arrows move
    // its cursor; the Game Gear's reads only LEFT and RIGHT, and DOWN was measured
    // moving no byte of the frame. The SNES reads DOWN with RIGHT too, so its four
    // arrows are live like the Game Boy's — and its weapon switch is a face button
    // (X), so no arrow is needed for that.
    expect(bitFor('gb', 'arrowdown')).toBe(1 << 9);
    expect(bitFor('gb', 'arrowup')).toBe(1 << 8);
    expect(bitFor('gamegear', 'arrowdown')).toBe(0);
    expect(bitFor('snes', 'arrowdown')).toBe(1 << 9);
  });

  it('answers the third face button only on the SNES, and on the bit it measured', () => {
    // `snes/src/ui/snes/ui.c:373` prints `X FIGHT WITH WEAPON: %d DAMAGE`, and
    // `handle_input` reads `KEY_X`. The bit the served cart answers on is `1 << 3`,
    // which `wasmcart/include/wasmcart.h` names `WC_BTN_Y`; the bit it names
    // `WC_BTN_X`, `1 << 2`, moved 0 bytes of the frame (measured 2026-12-10). The
    // handhelds have no third face button, so they answer nothing.
    expect(bitFor('snes', 'c')).toBe(1 << 3);
    expect(bitFor('gb', 'c')).toBe(0);
    expect(bitFor('gamegear', 'c')).toBe(0);
  });

  it('still answers a phone keyboard, which sends its keys lower-cased', () => {
    for (const port of PORTS) {
      expect(bitFor(port, 'enter')).toBe(bitFor(port, 'Enter'));
      expect(bitFor(port, 'ARROWLEFT')).toBe(bitFor(port, 'ArrowLeft'));
      expect(bitFor(port, 'Z')).toBe(bitFor(port, 'z'));
    }
  });

  it('answers no key a cartridge has no button for', () => {
    for (const port of [...PORTS, 'anything-else']) {
      for (const key of ['q', 'Tab', ' ', 'Escape', 'Backspace', 'constructor', 'shiftleft']) {
        expect(bitFor(port, key), `${port} ${key}`).toBe(0);
      }
    }
  });

  it('falls back to no claims at all for a port this file has not measured', () => {
    // The manifest's N64 entry has no cart pinned, so it is not served; if it ever
    // gains one, its table comes from measuring it, and until then nothing about its
    // face buttons is asserted — and no button it may not have is bound.
    expect(boundKeys('n64')).toEqual(boundKeys('anything-else'));
    expect(bitFor('n64', 'shift')).toBe(0);
    expect(bitFor('n64', 'c')).toBe(0);
    expect(keysHint('n64')).not.toMatch(/select|B1|B2/i);
  });
});

describe('what each key promises the cartridge will do', () => {
  // The face bits by what the cart was measured doing with them, from
  // `scripts/pad_probe.mjs`: on the SNES the cartridge's own RAM, read out of the
  // served cart at `ui_message` = linear `0x2054`; on the handhelds the bytes below
  // the framebuffer that go 20 → 17, which is health being paid to the room.
  const FACE = {
    gb: { engages: 1 << 1, avoids: 1 << 0 },
    gamegear: { engages: 1 << 0, avoids: 1 << 1 },
    snes: { engages: 1 << 1, avoids: 1 << 0 },
  } as const;

  /** What the table promises for a bit, and the console's word for it. */
  const rowFor = (port: string, bit: number) => padPromises(port).find(([, b]) => b === bit);
  const promiseOf = (port: string, bit: number): string | undefined => rowFor(port, bit)?.[2];
  const nameOf = (port: string, bit: number): string | undefined => rowFor(port, bit)?.[3];

  it('binds the face bits the way each cart answers them', () => {
    for (const port of PORTS) {
      const face = FACE[port as keyof typeof FACE];
      expect(padPromises(port).find(([, b]) => b === face.engages)?.[2], `${port} engages`).toBe(
        'engages',
      );
      expect(padPromises(port).find(([, b]) => b === face.avoids)?.[2], `${port} avoids`).toBe(
        'avoids',
      );
    }
  });

  it('promises the SNES player the pair the cartridge printed', () => {
    // Measured 2026-12-10 on the pinned SNES cart, one bit held for three frames at
    // frame 120 against a control holding nothing, read out of the cart's linear memory:
    // `1 << 1` prints `THE 3S HITS YOU FOR 3` and pays health 20 → 17 at linear `0x2000`
    // (`ui_game` + 0, the engine's `player.health`), and `1 << 0` prints
    // `YOU SLIPPED PAST THE ROOM` with the health byte untouched.
    //
    // The first SNES table had this pair the other way round, and the way it went wrong
    // is the reason the pair is asserted by name here: it was read off the pixel rows
    // each bit moved — 13 479 and 11 979 bytes — and both bits print their answer on
    // the same text row, so the rows cannot tell an engage from an avoid. On the page,
    // `x` engaged the card while the line beside it said `x is B and avoids`.
    const byBit = new Map(padPromises('snes').map(([key, bit, promise]) => [bit, [key, promise]]));
    expect(byBit.get(1 << 1)).toEqual(['z', 'engages']);
    expect(byBit.get(1 << 0)).toEqual(['x', 'avoids']);
    // And the weapon, on the bit the header calls Y: `1 << 3` prints
    // `THAT WEAPON IS TOO WORN OUT`, and `1 << 2` prints nothing at all.
    expect(byBit.get(1 << 3)).toEqual(['c', 'fights with the weapon']);
    expect(byBit.get(1 << 2)).toBeUndefined();
  });

  it('says the console word for every button the hint names', () => {
    // The words in the hint's parentheses are the cartridges' own help rows:
    // `A ENGAGE  B AVOID` / `SEL WEAPON START NEW` (`gb/src/ui/gb/screen.c:575-576`),
    // `B1 ENGAGE  B2 AVOID` / `UP WEAPON START NEW`
    // (`gamegear/src/ui/gg/screen.c:631-632`), `A ENGAGE   B AVOID   START NEW` and
    // `X FIGHT WITH WEAPON` (`snes/src/ui/snes/ui.c:366,362`).
    expect(nameOf('gb', 1 << 1)).toBe('A');
    expect(nameOf('gb', 1 << 0)).toBe('B');
    expect(nameOf('gb', 1 << 7)).toBe('SELECT');
    expect(nameOf('gamegear', 1 << 0)).toBe('B1');
    expect(nameOf('gamegear', 1 << 1)).toBe('B2');
    expect(nameOf('gamegear', 1 << 8)).toBe('UP');
    expect(nameOf('snes', 1 << 1)).toBe('A');
    expect(nameOf('snes', 1 << 0)).toBe('B');
    expect(nameOf('snes', 1 << 3)).toBe('X');
  });

  it('promises every bound key exactly one action, and nothing twice', () => {
    for (const port of [...PORTS, 'anything-else']) {
      const rows = padPromises(port);
      expect(new Set(rows.map(([key]) => key)).size, `${port}: a key bound twice`).toBe(
        rows.length,
      );
      expect(rows.map(([key]) => key)).toEqual(boundKeys(port));
      for (const [key, bit, promise] of rows) {
        expect(promise, `${port} ${key}: a key with no promise`).toMatch(/\S/);
        expect(bitFor(port, key), `${port} ${key}: the hint and the keymap disagree`).toBe(bit);
      }
    }
  });

  it('equals the table said back, computed from the promises and not from a string', () => {
    // The line is built by the module, so restating it here from the table is a
    // comparison of two independent spellings of the same sentence: a promise that
    // reaches the player twice, a verb left in the third-person-singular under a plural
    // subject, a console name on one key of a pair and not the other, all fail here.
    for (const port of PORTS) {
      const expected =
        [...promised(port).entries()]
          .map(([promise, group]) => {
            const spoken = group.keys.map((key) => SPOKEN_KEYS[key] ?? key);
            const subject =
              spoken.length === 1
                ? spoken[0]
                : `${spoken.slice(0, -1).join(', ')} and ${spoken[spoken.length - 1]}`;
            const said = `${subject} ${verbOf(promise, spoken.length > 1)}`;
            return group.name === undefined ? said : `${said} (${group.name})`;
          })
          .join(', ') + '.';
      expect(keysHint(port)).toBe(expected);
    }
  });

  it('is the table said back, so the line cannot drift from the bits', () => {
    // The hint is generated from the promises above, which is the whole point of
    // stating them: the SNES hint was once right about `z` and `x` while the bits under
    // it were swapped, and a hand-written line cannot be more than half right like that.
    expect(keysHint('gb')).toBe(
      'x engages (A), z avoids (B), right Shift toggles the weapon line (SELECT), left ' +
        'and up move the cursor left, right and down move the cursor right, Enter starts ' +
        'a new game at the title (START).',
    );
    expect(keysHint('gamegear')).toBe(
      'z engages (B1), x avoids (B2), up switches the weapon (UP), left moves the cursor ' +
        'left, right moves the cursor right, Enter starts a new game at the title (START).',
    );
    expect(keysHint('snes')).toBe(
      'z engages (A), x avoids (B), c fights with the weapon (X), left and up move the ' +
        'cursor left, right and down move the cursor right, Enter starts a new game ' +
        'mid-room too (START).',
    );
    // The SNES hint says what its Enter does mid-room, because it does: the room's four
    // cards change (measured: `ui_game`'s room went 81430483 → 88418240), where the
    // handhelds answer START only at the title (0 moved bytes).
    expect(keysHint('snes')).toContain('mid-room');
    expect(keysHint('gb')).not.toContain('mid-room');
    expect(keysHint('gamegear')).not.toContain('mid-room');
  });

  it('keeps the face-button polarity readable in the line the player reads', () => {
    // Two assertions with the verb next to the key, because the bug this file exists to
    // stop is a line that says one thing and sends the other: the sentence and the bit
    // have to agree, and the cartridge has to agree with both.
    expect(keysHint('gb')).toContain('x engages (A)');
    expect(keysHint('gb')).toContain('z avoids (B)');
    expect(keysHint('gamegear')).toContain('z engages (B1)');
    expect(keysHint('gamegear')).toContain('x avoids (B2)');
    expect(keysHint('snes')).toContain('z engages (A)');
    expect(keysHint('snes')).toContain('x avoids (B)');
    expect(keysHint('snes')).toContain('c fights with the weapon (X)');
    expect(promiseOf('snes', 1 << 1)).toBe('engages');
  });
});

describe('the keys one port answers', () => {
  it('binds the extra keys only where they exist', () => {
    const gameBoy = boundKeys('gb');
    const gameGear = boundKeys('gamegear');
    const snes = boundKeys('snes');
    // Every cart answers these, so every port binds them.
    for (const key of ['z', 'x', 'arrowleft', 'arrowright', 'arrowup', 'enter']) {
      expect(gameBoy).toContain(key);
      expect(gameGear).toContain(key);
      expect(snes).toContain(key);
    }
    // SELECT is the Game Boy's only weapon switch, and its d-pad reads DOWN; the Game
    // Gear has no SELECT and no DOWN; the SNES has a SELECT that answers nothing and a
    // DOWN that moves the cursor.
    for (const key of ['shift', 'arrowdown']) {
      expect(gameBoy).toContain(key);
      expect(gameGear).not.toContain(key);
    }
    expect(snes).toContain('arrowdown');
    expect(snes).not.toContain('shift');
    // Only the SNES has a third face button to bind.
    expect(snes).toContain('c');
    expect(gameBoy).not.toContain('c');
    expect(gameGear).not.toContain('c');
  });
});

describe('what the page tells the player about a pad', () => {
  // A key is "named" when the line uses the word the cartridge's own help rows use
  // for that key: `SEL`/`START` on the Game Boy, `UP`/`B1`/`B2` on the Game Gear,
  // `A`/`B`/`X`/`START` on the SNES.
  const SPOKEN: Record<string, string> = {
    arrowleft: 'left',
    arrowright: 'right',
    arrowup: 'up',
    arrowdown: 'down',
    z: 'z',
    x: 'x',
    c: 'c',
    shift: 'shift',
    enter: 'enter',
  };

  it('names a word for every key it binds', () => {
    for (const port of [...PORTS, 'anything-else']) {
      const hint = keysHint(port).toLowerCase();
      for (const key of boundKeys(port)) {
        expect(hint, `${port}: the line shown for ${key} does not name it`).toContain(SPOKEN[key]);
      }
    }
  });

  it('names no word for a key it does not bind', () => {
    // The other half of the same claim: a line that tells the player to press a key
    // the port has no bit for is the bug this change exists to fix. A word match, not
    // a substring, so "up" cannot be satisfied by a word that merely contains it.
    for (const port of [...PORTS, 'anything-else']) {
      const hint = keysHint(port);
      const bound = new Set(boundKeys(port));
      for (const [key, word] of Object.entries(SPOKEN)) {
        const spoken = new RegExp(`\\b${word}\\b`, 'i').test(hint);
        expect(spoken === bound.has(key), `${port}: ${word} and key ${key} disagree`).toBe(true);
      }
    }
  });

  it('says what the face buttons do, in the words that screen prints', () => {
    // `gb/src/ui/gb/screen.c:575` prints `A ENGAGE  B AVOID`; `gamegear/src/ui/gg/screen.c:631`
    // prints `B1 ENGAGE  B2 AVOID`; `snes/src/ui/snes/ui.c:366` prints `A ENGAGE   B
    // AVOID   START NEW` and `:373` prints `X FIGHT WITH WEAPON`. A line that gets the
    // polarity wrong sends the player to the other cartridge's face button, which is the
    // mistake this file exists to stop — and the SNES is the case a header file gets
    // wrong: `wasmcart/include/wasmcart.h` names the SNES's engaging bit `WC_BTN_B` and
    // its avoiding bit `WC_BTN_A`, names its weapon bit Y (`1 << 3`) and gives the bit
    // it calls X (`1 << 2`) to a button the cartridge does not answer at all.
    expect(keysHint('gb')).toContain('x engages (A)');
    expect(keysHint('gb')).toContain('z avoids (B)');
    expect(keysHint('gamegear')).toContain('z engages (B1)');
    expect(keysHint('gamegear')).toContain('x avoids (B2)');
    expect(keysHint('snes')).toContain('z engages (A)');
    expect(keysHint('snes')).toContain('x avoids (B)');
    expect(keysHint('snes')).toContain('c fights with the weapon (X)');
  });

  it('promises no button the cartridge has not got', () => {
    for (const word of ['shift', 'select', 'down']) {
      expect(keysHint('gamegear').toLowerCase()).not.toContain(word);
    }
    expect(keysHint('gamegear')).toContain('up switches the weapon (UP)');
    expect(keysHint('gb')).toContain('right Shift toggles the weapon line (SELECT)');
    // The SNES has a SELECT on the pad and answers no action on it, so the page says
    // nothing about it, and its weapon switch is a face button rather than an arrow.
    for (const word of ['shift', 'select', 'b1', 'b2', 'up toggles']) {
      expect(keysHint('snes').toLowerCase()).not.toContain(word);
    }
  });

  it('tells the Game Boy player which Shift, because a left Shift is bound to nothing', () => {
    expect(keysHint('gb')).toContain('right Shift');
    expect(new Pads('gb').press(padKey({ key: 'Shift', code: 'ShiftLeft', location: 1 }))).toBe(
      false,
    );
    expect(new Pads('gb').bits()).toBe(0);
  });
});

describe('which key event a Shift is', () => {
  it('takes the side from the event, since `key` spells both of them Shift', () => {
    expect(padKey({ key: 'Shift', code: 'ShiftRight', location: 2 })).toBe('shift');
    expect(padKey({ key: 'Shift', code: '', location: 2 })).toBe('shift');
  });

  it('accepts a Shift the browser will not say the side of', () => {
    // A phone's on-screen keyboard has one Shift and reports it unlocated; on the Game
    // Boy it is the only way to reach the weapon toggle.
    expect(padKey({ key: 'Shift', code: 'Shift', location: 0 })).toBe('shift');
  });

  it('refuses the left Shift, which is the side the line does not name', () => {
    expect(padKey({ key: 'Shift', code: 'ShiftLeft', location: 1 })).toBe('shiftLeft');
    expect(padKey({ key: 'Shift', code: 'ShiftLeft', location: 0 })).toBe('shiftLeft');
    expect(bitFor('gb', 'shiftLeft')).toBe(0);
  });

  it('leaves every other key as it came', () => {
    expect(padKey({ key: 'z', code: 'KeyZ', location: 0 })).toBe('z');
    expect(padKey({ key: 'Enter', code: 'Enter', location: 0 })).toBe('Enter');
  });
});

describe('a pad held down by a player', () => {
  it('is zero until something is held', () => {
    expect(new Pads('gb').bits()).toBe(0);
    expect(new Pads('gamegear').bits()).toBe(0);
  });

  it('reports a key it has no button for instead of swallowing it', () => {
    for (const port of PORTS) {
      const pads = new Pads(port);
      expect(pads.press('q')).toBe(false);
      expect(pads.bits()).toBe(0);
    }
  });

  it('holds several buttons at once, as a d-pad plus a face button', () => {
    const pads = new Pads('gamegear');
    pads.press('ArrowRight');
    pads.press('z');
    expect(pads.bits()).toBe((1 << 11) | (1 << 0));
  });

  it('survives a key held down repeating, which every browser sends', () => {
    const pads = new Pads('gb');
    for (let i = 0; i < 10; i += 1) {
      pads.press('Enter');
    }
    expect(pads.bits()).toBe(1 << 6);
  });

  it('lifts one button without lifting the others', () => {
    const pads = new Pads('gb');
    pads.press('ArrowUp');
    pads.press('z');
    pads.release('ArrowUp');
    expect(pads.bits()).toBe(1 << 0);
    pads.release('z');
    expect(pads.bits()).toBe(0);
  });

  it('never sets a bit outside the pad the ABI describes', () => {
    for (const port of [...PORTS, 'anything-else']) {
      const pads = new Pads(port);
      for (const key of boundKeys(port)) {
        pads.press(key);
      }
      expect(pads.bits()).toBeLessThan(1 << 12);
      expect(pads.bits()).toBeGreaterThan(0);
    }
  });
});
