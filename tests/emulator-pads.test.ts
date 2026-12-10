import { describe, expect, it } from 'vitest';
import { bitFor, KEYS_HINT, Pads } from '../src/ui/emulator/pads';

describe('the bits a key stands for', () => {
  it('uses the bits the cart defines rather than the ones the port defines', () => {
    // The core inside a cart maps these onto the cartridge's pad. `gb_shim.h` spells
    // START `0x08`, which is the port's own protocol for a different wire: sending it
    // leaves the cart hearing nothing at all.
    expect(bitFor('Enter')).toBe(1 << 6);
    expect(bitFor('ArrowUp')).toBe(1 << 8);
    expect(bitFor('ArrowDown')).toBe(1 << 9);
    expect(bitFor('ArrowLeft')).toBe(1 << 10);
    expect(bitFor('ArrowRight')).toBe(1 << 11);
  });

  it('puts B on the left key and A on the right, as they sit on the cartridge', () => {
    expect(bitFor('z')).toBe(1 << 1);
    expect(bitFor('x')).toBe(1 << 0);
  });

  it('reaches no button a Game Boy or a Game Gear does not have', () => {
    for (const key of ['q', 'c', 'Shift', 'Tab', ' ', 'Escape', 'Backspace', 'constructor']) {
      expect(bitFor(key)).toBe(0);
    }
  });

  it('still answers a phone keyboard, which sends its keys lower-cased', () => {
    expect(bitFor('enter')).toBe(bitFor('Enter'));
    expect(bitFor('ARROWLEFT')).toBe(bitFor('ArrowLeft'));
  });

  it('names every key it answers in the line it shows the player', () => {
    for (const key of ['Arrows', 'z', 'x', 'Enter']) {
      expect(KEYS_HINT).toContain(key);
    }
  });
});

describe('a pad held down by a player', () => {
  it('is zero until something is held', () => {
    expect(new Pads().bits()).toBe(0);
  });

  it('reports a key it has no button for instead of swallowing it', () => {
    const pads = new Pads();
    expect(pads.press('q')).toBe(false);
    expect(pads.bits()).toBe(0);
  });

  it('holds several buttons at once, as a d-pad plus a face button', () => {
    const pads = new Pads();
    pads.press('ArrowRight');
    pads.press('x');
    expect(pads.bits()).toBe((1 << 11) | (1 << 0));
  });

  it('survives a key held down repeating, which every browser sends', () => {
    const pads = new Pads();
    for (let i = 0; i < 10; i += 1) {
      pads.press('Enter');
    }
    expect(pads.bits()).toBe(1 << 6);
  });

  it('lifts one button without lifting the others', () => {
    const pads = new Pads();
    pads.press('ArrowUp');
    pads.press('z');
    pads.release('ArrowUp');
    expect(pads.bits()).toBe(1 << 1);
    pads.release('z');
    expect(pads.bits()).toBe(0);
  });

  it('never sets a bit outside the pad the ABI describes', () => {
    const pads = new Pads();
    for (const key of ['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'z', 'x', 'Enter']) {
      pads.press(key);
    }
    expect(pads.bits()).toBeLessThan(1 << 12);
    expect(pads.bits()).toBeGreaterThan(0);
  });
});
