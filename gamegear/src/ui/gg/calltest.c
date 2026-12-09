/* calltest.c - one function, in its own translation unit, that takes a 16-bit, a 32-bit and a
   pointer argument and keeps what it was handed.

   Why this exists at all is the sibling port's history: the engine's entries take a pointer, and
   `create_game` takes a pointer *and* a 32-bit seed, all called across a module boundary. On that
   link a data global crossed it as address $0000, so every number the screens drew was a byte of
   the program's own image - health 201 (`0xC9`, a `ret`), 44 cards of `0xFF`, the padded ROM tail
   summing to 60 890 over the deck's 255 bytes the callee was told to walk. That is what a pointer
   argument that did not arrive looks like from the outside: the callee reads a parameter cell that
   points at ROM, where a write is ignored and every read is the same byte forever.

   So the cartridge is asked, once, in one measurement, with arguments the caller spells as
   constants: `0x1234`, `0x000000DE`, and the state's own address. If the report says 34 12 / DE 00
   00 00 / 00 DB - the z80's little-endian order - arguments cross the boundary and the state's
   pointer is the thing to look at. If they come back as zeroes, the port's calling convention is
   the defect, and the fix is to stop passing pointers across modules (the state is pinned, so every
   module can name it as a constant) until it is fixed.

   Nothing in the game calls this. The host suite does not test it. It is a probe in the other
   sense: the emulator reads the page, and the page answers. */

#include <stdint.h>

#include "src/ui/gg/calltest.h"

/* The report, on its own page (gg_layout.h: `CALLTEST_RAM`). The bytes are written by this module,
   which is the module that defines the symbol, so the address is a compile-time constant here, and
   the emulator reads the page at a constant address: no link step is asked to resolve anything,
   which is exactly what the sibling link refused to do. */
#ifndef __SDCC
layout_calltest_t ct; /* the host build's report; on the cartridge `ct` is the page at CALLTEST_RAM */
#endif

void calltest(uint16_t a, uint32_t b, game_state_t *p)
{
    const uint8_t *ra;
    const uint8_t *rb;
    const uint8_t *rp;

    ct.done = 1u;
    ra = (const uint8_t *)&a;
    rb = (const uint8_t *)&b;
    rp = (const uint8_t *)&p;
    ct.a[0] = ra[0];
    ct.a[1] = ra[1];
    ct.b[0] = rb[0];
    ct.b[1] = rb[1];
    ct.b[2] = rb[2];
    ct.b[3] = rb[3];
    ct.p[0] = rp[0];
    ct.p[1] = rp[1];
}
