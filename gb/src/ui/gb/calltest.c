/* calltest.c - one function, in its own translation unit, that takes a 16-bit, a 32-bit and a
   pointer argument and keeps what it was handed. The cartridge's report of a state it never dealt
   came down to this: the engine's entries take a pointer (and `create_game` a pointer *and* a 32-bit
   seed), they are called across a module boundary, and every number the screens drew was a byte of
   the program's own image - health 201 (0xC9), 44 cards of 0xFF, the ROM's padded tail summing to
   60 890 over the deck's 255 bytes it was told to walk. That is what a pointer argument that did not
   arrive looks like: the callee reads an uninitialized parameter cell, and the writes it makes are
   ignored because the cell names ROM.
   This TU exists to answer the question in one measurement, with arguments the caller spells as
   constants: if `ct_16` comes back 0x1234 and `ct_32_lo` 0x00DE, arguments cross the boundary and
   the state's pointer is the thing to look at; if they come back as the state's numbers did, the
   port's calling convention is the defect, and the port must stop passing pointers across modules
   (the state is pinned, so every module can name it as a constant) until it is fixed.
   Nothing in the game calls this. The suite does not test it. It is a probe in the other sense: the
   emulator reads the three fields, and they answer. */

#include <stdint.h>

#include "src/ui/gb/calltest.h"

/* The report, on its own page (gb_layout.h: `CALLTEST_RAM`). The bytes are written by this module,
   which is the module that defines the symbol, so the address is a compile-time constant here - and
   the emulator reads the page at a constant address, so no link step is asked to resolve anything.
   Measured on this port: a module that only *declares* a data global reads it from address $0000, so
   a report copied out of another module's globals is a report from the cartridge's own program. */
GB_AT(CALLTEST_RAM) layout_calltest_t ct;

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
    ct.p[2] = rp[2];
}
