/* diag.c - the cartridge that answers "which hardware am I running on?" from inside the cartridge.

   The report that started this: "I can see the idea of the graphics, but they're all garbled up and
   the text is garbled too", from a Game Gear core that runs the same code base as the one every gate
   in this port runs - and the gates are green, so the picture the cartridge *causes* is correct. The
   gap is which hardware the host is emulating. Genesis Plus GX's `load_rom()` chooses it from the
   **file extension** (`.gg` → Game Gear, `.sms` → Master System, anything else → Mega Drive), and the
   header's country nibble is read afterwards, for the region, choosing nothing.

   A cartridge cannot read its host's options. It can ask the hardware questions whose answers differ
   between those machines, and print them in 8x8 glyphs, so the screen says what the silicon says:

     VRAM  write a byte through the data port, read it back   - is the Z80's VDP data path honoured?
     BF    the status byte, bit 7 in particular                - a Game Gear image never raises it
     7E    the V-counter                                       - is the frame loop running at all?
     pens  16 solid tiles, one per palette index               - the tile format and the CRAM format
     pat   tiles that are unambiguous in 4bpp planar and not   - planar vs chunky, in one strip

   Two of those are measurements this port already owns and this cart re-asks: the V-counter at `$7E`
   is the frame boundary (bit 7 of `$BF` is never raised on a Game Gear image in genesis_plus_gx, which
   is why `wait_vblank` does not poll it), and the CRAM order is 0x0RGB, low byte first - the art's
   heart entry is `0x022E` for `#ee2222` and its cursor `0x02FF` for `#ffff22`, which is what the
   gate's 64/64 CRAM check reads back.

   The hardware setup is the game's, line for line: the same `display_init()` register set, the same
   pattern table at `$0000`, the same name table at `$3800`, the same 4bpp planar tiles, the same
   window at name-table column 6 row 3. That is the point. A cart with a different setup would answer
   a question nobody asked.

   If this cart is readable on your machine and `scoundrel.gg` is not, the difference is not in the
   cartridge: it is a 32 KB art bank, a game loop and a rules engine between the same two bytes of VDP
   setup. Send both screenshots.
*/

#include <stdint.h>

#include "assets/art.h"
#include "gg_hardware.h"
#include "gg_runtime.h"

/* Generated tiles live in the free top of the bank: the art's glyphs are ASCII 32..127 at tiles
   96..191, so 192..255 are nobody's. 16 solid pens, then the pattern strip. */
#define DG_SOLID 192u
#define DG_PAT (DG_SOLID + 16u)
#define DG_PAT_N 8u
#define DG_GEN_BYTES ((16u + DG_PAT_N) * TILE_BYTES)

/* VRAM between the 8 KB pattern table and the name table: `$2000..$37FF` is drawn by nothing, so it
   is free to poke. The SAT is `$3F00..$3FFF` and must not be touched: a byte there is a sprite. */
#define DG_PROBE_VRAM 0x2FFFu

#define DG_ROWS VIS_ROWS /* the 18 rows the window sits on */

/* The palette the bar reads. Index 0 is the glyphs' paper (white) and 3 their ink (black), because
   the art draws text with pen 3 on pen 0; every other index is a 4-level ramp so 16 blocks are 16
   colours. CRAM's word is 0x0RGB - R in bits 0-3, G in 4-7, B in 8-11 - and the port takes the LOW
   byte first, which is the order `assets/art.c` is written in and the order the emulator's CRAM
   read-back matches byte for byte. */

static uint8_t dg_gen[DG_GEN_BYTES];
static uint8_t dg_pal[CRAM_BYTES];
static uint8_t dg_map[DG_ROWS * 64]; /* the staged window: rows 3..20 of the 32x28 name table */
static uint8_t dg_dirty[DG_ROWS];
static uint8_t dg_stream;            /* the row the next flush starts at */
static uint16_t dg_frames;
static uint16_t dg_starts;
static uint8_t dg_pad;
static uint8_t dg_pad_was;
static uint8_t dg_bit7;
static uint8_t dg_status;
static uint8_t dg_written;
static uint8_t dg_read;

/* ── the tile set the strip is drawn from ─────────────────────────────────────────────────── */

/* A tile from four plane bytes **per row**: 4bpp, and the pattern fetch reads row N as bytes
   4N..4N+3, bitplane 0..3, MSB = the leftmost pixel - `tools/gg_tile_format.mjs` measures that off a
   screenshot, and the first draft of this file wrote four planes of 8 bytes each, which the VDP drew
   as four white rows over four blank ones. Every tile the strip uses is full-plane (0x00 / 0xFF)
   except the checker, the halves and the ramp, and those three are the ones that answer "which
   layout is the hardware reading". */
static void dg_tile(uint8_t tile, uint8_t p0, uint8_t p1, uint8_t p2, uint8_t p3) {
    uint16_t at = (uint16_t)(tile - DG_SOLID) * TILE_BYTES;
    uint8_t i;
    for (i = 0; i < 8u; i++) {
        dg_gen[at + i * 4u] = p0;
        dg_gen[at + i * 4u + 1u] = p1;
        dg_gen[at + i * 4u + 2u] = p2;
        dg_gen[at + i * 4u + 3u] = p3;
    }
}

static void dg_build_tiles(void) {
    uint8_t p;
    for (p = 0; p < 16u; p++) {
        /* the solid tile of pen p: each bit of p is one plane, all on or all off */
        dg_tile(
            (uint8_t)(DG_SOLID + p), (uint8_t)((p & 0x01u) ? 0xFFu : 0x00u),
            (uint8_t)((p & 0x02u) ? 0xFFu : 0x00u), (uint8_t)((p & 0x04u) ? 0xFFu : 0x00u),
            (uint8_t)((p & 0x08u) ? 0xFFu : 0x00u)
        );
    }
    dg_tile(DG_PAT + 0u, 0xFFu, 0x00u, 0x00u, 0x00u); /* solid pen 1 */
    dg_tile(DG_PAT + 1u, 0x00u, 0xFFu, 0x00u, 0x00u); /* solid pen 2 */
    dg_tile(DG_PAT + 2u, 0xFFu, 0xFFu, 0x00u, 0x00u); /* solid pen 3 */
    dg_tile(DG_PAT + 3u, 0xAAu, 0x00u, 0x00u, 0x00u); /* checker, pens 1 and 0 */
    dg_tile(DG_PAT + 4u, 0x0Fu, 0xF0u, 0x00u, 0x00u); /* halves: pen 2 left, pen 1 right */
    dg_tile(DG_PAT + 5u, 0xFFu, 0x00u, 0x00u, 0x00u); /* stripes: plane on every other row */
    dg_tile(DG_PAT + 6u, 0x33u, 0x0Fu, 0x00u, 0x00u); /* ramp: pens 0,1,2,3 in pairs of columns */
    dg_tile(DG_PAT + 7u, 0xFFu, 0xFFu, 0xFFu, 0xFFu); /* solid pen 15 */
    /* the stripes tile is the one tile written row by row: 0xFF on the even rows, 0 on the odd */
    {
        uint16_t at = (uint16_t)(DG_PAT + 5u - DG_SOLID) * TILE_BYTES;
        uint8_t r;
        for (r = 0; r < 8u; r++) {
            dg_gen[at + (uint16_t)r * 4u] = (uint8_t)((r & 1u) ? 0x00u : 0xFFu);
        }
    }
}

static void dg_build_palette(void) {
    uint8_t i;
    for (i = 0; i < 32u; i++) {
        uint16_t word;
        if (i == 0u) {
            word = 0x0FFFu; /* paper */
        } else if (i == 3u) {
            word = 0x0000u; /* ink: the art draws its glyphs with pen 3 */
        } else {
            word = (uint16_t)((((i >> 1) & 3u) * 5u) << 8) |
                   (uint16_t)((((i >> 2) & 3u) * 5u) << 4) | (uint16_t)((i & 3u) * 5u);
        }
        dg_pal[(uint16_t)i * 2u] = (uint8_t)(word & 0xFFu); /* low byte first, as CRAM takes them */
        dg_pal[(uint16_t)i * 2u + 1u] = (uint8_t)(word >> 8);
    }
    for (i = 32; i < 64u; i++) {
        dg_pal[i] = 0u;
    }
}

/* ── the window, staged, and its row stream ───────────────────────────────────────────────── */

/* A cell of the 20x18 window. The staged page is the name table's full 32-column rows, and the
   window sits at name-table column VIS_COL0 - which is what `screen_map` does in the game and what
   the decoder assumes when it prints 20 characters from column 6. The first draft of this file wrote
   cells at column `col`, so the cart drew its own text 6 columns into the left border: the decoder
   printed `DIAGNOSTIC` where the cart says `HW DIAGNOSTIC` and cut two of the 16 palette pens off
   the screen. The fix is the offset, and the decoder is the proof. */
static void dg_cell(uint8_t row, uint8_t col, uint8_t tile, uint8_t attr) {
    uint16_t at = (uint16_t)row * 64u + (uint16_t)(col + VIS_COL0) * 2u;
    dg_map[at] = tile;
    dg_map[at + 1u] = attr;
}

static void dg_put(uint8_t row, uint8_t col, const char *s) {
    while (*s != '\0') {
        if (col >= VIS_COLS) {
            return; /* the window is 20 columns; a line that asks for more is a bug, not a layout */
        }
        dg_cell(row, col, GLYPH(*s), 0u);
        col++;
        s++;
    }
}

static void dg_dec(uint8_t row, uint8_t col, uint16_t n) {
    char d[5];
    uint8_t i = 5u;
    do {
        d[--i] = (char)('0' + (n % 10u));
        n = (uint16_t)(n / 10u);
    } while (i > 0u && n > 0u);
    while (i > 0u) {
        d[--i] = ' ';
    }
    dg_put(row, col, d);
}

static void dg_hex(uint8_t row, uint8_t col, uint8_t b) {
    static const char h[] = "0123456789ABCDEF";
    char d[3];
    d[0] = h[(b >> 4) & 0x0Fu];
    d[1] = h[b & 0x0Fu];
    d[2] = '\0';
    dg_put(row, col, d);
}

static void dg_mark(uint8_t from, uint8_t count) {
    uint8_t i;
    for (i = 0; i < count && (uint8_t)(from + i) < DG_ROWS; i++) {
        dg_dirty[from + i] = 1u;
    }
}

/* Two rows a flush, the game's measured budget: the blanking is lines 192..261, a row is 64 port
   writes, and the cartridge measured about 0.30 scanlines a write, so two rows is 134 writes over
   39 lines. Four rows put the last byte back in the picture, and the port's tear meter grew by four
   on every screen change - the budget is a measurement, and this cart inherits it. */
static void dg_stream_rows(void) {
    uint8_t sent = 0u;
    uint8_t i;
    for (i = 0; i < DG_ROWS && sent < 2u; i++) {
        uint8_t row = (uint8_t)((dg_stream + i) % DG_ROWS);
        if (dg_dirty[row]) {
            dg_dirty[row] = 0u;
            vdp_write_map_row((uint8_t)(VIS_ROW0 + row), &dg_map[(uint16_t)row * 64u]);
            sent++;
        }
    }
    dg_stream = (uint8_t)((dg_stream + sent) % DG_ROWS);
}

/* ── the questions the silicon answers ─────────────────────────────────────────────────────── */

static void dg_probe_hw(void) {
    dg_status = PORT_VDP_CTRL; /* the byte the flag path would have polled */
    if ((dg_status & 0x80u) != 0u) {
        dg_bit7 = 1u;
    }
    gg_vdp_set_addr(DG_PROBE_VRAM, VDP_VRAM_WRITE);
    dg_written = (uint8_t)(dg_frames & 0xFFu);
    PORT_VDP_DATA = dg_written;
    /* The read is printed, not judged. The VDP's data port has a two-byte read pipeline - the first
       byte after an address set is the pipeline's, not the address's - and a Game Gear core is free
       not to implement the read at all: genesis_plus_gx answers 0x00 here, measured, in the mode
       where this cart's picture is perfect. A "VRAM LOST" that means "this host has no VDP read" is
       a lie about the cartridge, so the cart prints what it got and says where the number comes
       from. The write side is not in question: the picture is the write, and the picture is here. */
    gg_vdp_set_addr(DG_PROBE_VRAM, VDP_VRAM_READ);
    dg_read = PORT_VDP_DATA;
    dg_read = PORT_VDP_DATA;
}

static void dg_paint_static(void) {
    uint16_t i;
    for (i = 0; i < (uint16_t)DG_ROWS * 64u; i++) {
        dg_map[i] = 0u; /* tile 0: the blank tile, the paper */
    }
    dg_put(0, 3, "HW DIAGNOSTIC");
    dg_put(8, 0, "                "); /* the bar's cells are the 16 solid pens, below */
    dg_put(11, 0, "1 2 3 C H S R A");
    dg_put(12, 0, "SOLID PENS 0-15");
    dg_put(14, 0, "IF THE BAR IS 16");
    dg_put(15, 0, "COLOURS AND THIS");
    dg_put(16, 0, "TEXT IS READABLE");
    dg_put(17, 0, "SEND A SCREENSHOT");
    for (i = 0; i < 16u; i++) {
        dg_cell(8, i, (uint8_t)(DG_SOLID + i), 0u);
    }
    dg_put(9, 0, "0123456789ABCDEF");
    for (i = 0; i < DG_PAT_N; i++) {
        dg_cell(10, i, (uint8_t)(DG_PAT + i), 0u);
    }
    dg_mark(0, DG_ROWS);
}

/* The live rows. Each static is the window's full 20 columns, so a row rewrites every cell it owns
   and a shorter line can never leave the previous frame's digits behind. */
static void dg_paint_live(void) {
    dg_put(1, 0, "BF       BIT7     ");
    dg_hex(1, 3, dg_status);
    dg_put(1, 13, dg_bit7 ? "SEEN " : "NEVER");
    dg_put(2, 0, "VRAM W    R       ");
    dg_hex(2, 7, dg_written);
    dg_hex(2, 12, dg_read);
    dg_put(3, 0, "V-COUNTER 7E      ");
    dg_dec(3, 14, PORT_V_COUNTER);
    dg_put(4, 0, "FRAMES            ");
    dg_dec(4, 14, dg_frames);
    dg_put(5, 0, "START 0    PAD 00 ");
    dg_dec(5, 6, dg_starts);
    dg_hex(5, 17, dg_pad);
    dg_put(6, 0, "$7E IS THE FRAME. ");
    dg_mark(1, 6);
}

static void dg_poll_pad(void) {
    uint8_t now = joypad_read();
    dg_pad = now;
    if ((now & PAD_START) != 0u && (dg_pad_was & PAD_START) == 0u) {
        dg_starts++;
    }
    dg_pad_was = now;
}

int main(void) {
    /* The game's boot, the game's order: registers with the picture off, the 8 KB bank, the
       palette, the generated strip, then the picture on. */
    display_init();
    dg_build_tiles();
    dg_build_palette();
    vdp_write_tiles(0u, art_tiles, TILES_BYTES);
    vdp_write_tiles(DG_SOLID, dg_gen, DG_GEN_BYTES);
    vdp_load_palette(dg_pal);
    dg_paint_static();
    display_on();

    for (;;) {
        wait_vblank(); /* the V-counter, not the flag: see gg_hardware.h for the measurement */
        dg_frames++;
        dg_probe_hw();
        dg_poll_pad();
        dg_paint_live();
        dg_stream_rows();
    }
}
