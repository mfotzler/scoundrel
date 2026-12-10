import { describe, expect, it } from 'vitest';
import { bitFor, boundKeys, keysHint, padKey, Pads } from '../src/ui/emulator/pads';

// The two carts the page serves, by the id `web/emulators/manifest.json` gives them.
// What each bit does is measured, not assumed: `scripts/pad_probe.mjs` drives both carts
// through the page's own host and records the rows of the frame each bit moves
// (measured 2026-12-09). The face bits are the opposite way round on the two cores, and
// the Game Gear has no bit at all that SELECT would be; these tests are the encoded form
// of that measurement.
const PORTS = ['gb', 'gamegear'];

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

  it('puts the two face buttons on the left key and the right one, on both carts', () => {
    for (const port of PORTS) {
      expect(bitFor(port, 'z')).toBe(1 << 0);
      expect(bitFor(port, 'x')).toBe(1 << 1);
    }
  });

  it('reaches SELECT only on the cart that has a SELECT', () => {
    // Measured: the Game Boy's weapon line changes (230 bytes at rows 80..86); the
    // Game Gear's run is byte-identical to the control, and its weapon switch is UP
    // (`gamegear/src/ui/gg/play.c` reads `PAD_UP`).
    expect(bitFor('gb', 'shift')).toBe(1 << 7);
    expect(bitFor('gamegear', 'shift')).toBe(0);
    expect(bitFor('gamegear', 'arrowup')).toBe(1 << 8);
  });

  it('reaches DOWN only on the cart whose d-pad reads it', () => {
    // The Game Boy's `handle_input` reads DOWN with RIGHT, so all four arrows move
    // its cursor; the Game Gear's reads only LEFT and RIGHT, and DOWN was measured
    // moving no byte of the frame.
    expect(bitFor('gb', 'arrowdown')).toBe(1 << 9);
    expect(bitFor('gb', 'arrowup')).toBe(1 << 8);
    expect(bitFor('gamegear', 'arrowdown')).toBe(0);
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
      for (const key of ['q', 'c', 'Tab', ' ', 'Escape', 'Backspace', 'constructor', 'shiftleft']) {
        expect(bitFor(port, key), `${port} ${key}`).toBe(0);
      }
    }
  });

  it('falls back to no claims at all for a port this file has not measured', () => {
    // The SNES entry in the manifest has no cart pinned yet; if it ever gains one, its
    // table comes from measuring it, and until then nothing about its face buttons is
    // asserted — and no button it may not have is bound.
    expect(boundKeys('snes')).toEqual(boundKeys('anything-else'));
    expect(bitFor('snes', 'shift')).toBe(0);
    expect(keysHint('snes')).not.toMatch(/select|B1|B2/i);
  });
});

describe('the keys one port answers', () => {
  it('binds the extra keys only where they exist', () => {
    const gameBoy = boundKeys('gb');
    const gameGear = boundKeys('gamegear');
    for (const key of ['z', 'x', 'arrowleft', 'arrowright', 'arrowup', 'enter']) {
      expect(gameBoy).toContain(key);
      expect(gameGear).toContain(key);
    }
    for (const key of ['shift', 'arrowdown']) {
      expect(gameBoy).toContain(key);
      expect(gameGear).not.toContain(key);
    }
  });
});

describe('what the page tells the player about a pad', () => {
  // A key is "named" when the line uses the word the cartridge's own help rows use
  // for that key: `SEL`/`START` on the Game Boy, `UP`/`B1`/`B2` on the Game Gear.
  const SPOKEN: Record<string, string> = {
    arrowleft: 'left',
    arrowright: 'right',
    arrowup: 'up',
    arrowdown: 'down',
    z: 'z',
    x: 'x',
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
    // prints `B1 ENGAGE  B2 AVOID`. A line that gets the polarity wrong sends the
    // player to the other cartridge's face button, which is the mistake this file exists
    // to stop.
    expect(keysHint('gb')).toContain('x is A and engages');
    expect(keysHint('gb')).toContain('z is B and avoids');
    expect(keysHint('gamegear')).toContain('z is B1 and engages');
    expect(keysHint('gamegear')).toContain('x is B2 and avoids');
  });

  it('promises no button the cartridge has not got', () => {
    for (const word of ['shift', 'select', 'down']) {
      expect(keysHint('gamegear').toLowerCase()).not.toContain(word);
    }
    expect(keysHint('gamegear')).toContain('up toggles the weapon');
    expect(keysHint('gb')).toContain('right Shift is SELECT');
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
