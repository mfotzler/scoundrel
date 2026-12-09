/* gg_hardware.h - the addresses the VDP, the PSG and the pads answer at.

   The Z80 brings no memory map of its own: everything the Game Gear has is behind I/O ports, and
   the cartridge enables them. Two ports carry the display - `$BF` the control port, `$BE` the data
   port - and a write to the data port is a byte into VRAM or CRAM at the address the control port
   was last set to, with the address incrementing on every byte. There is no window in which the
   write is honoured and no queue: the VDP is reading its own RAM to draw the screen, and the
   emulator's screenshot is that RAM at the moment the beam passes.

   The port therefore puts its whole update inside the vblank and **measures that it fitted** -
   `gg_layout.h`'s probe carries the scanline the flush starts and ends on, and the emulator gate
   asserts it stayed inside. `gg_hw.h`, from the forked scaffold, declares the same ports as
   `__sfr` variables; this header is the port's own, and the two agree because `gg_runtime.c`
   includes this one and nothing includes both.

   Everything numeric here is a measurement off the built ROM, not a reading of a datasheet: the
   `frame({op:'verify'})` report of the scaffold names the tile and name-table bases the VDP is
   really reading, and `tools/gg_rom.mjs` re-measures them on the port's ROM.
*/

#ifndef GG_UI_GG_HARDWARE_H
#define GG_UI_GG_HARDWARE_H

/* SDCC declares an I/O port as a register variable: reading it compiles to `in a,(port)` and
   writing to `out (port),a`, so port I/O is plain assignment. */
#if defined(__SDCC)
__sfr __at 0xBE PORT_VDP_DATA;
__sfr __at 0xBF PORT_VDP_CTRL;
__sfr __at 0x7E PORT_V_COUNTER;   /* the scanline the beam is on, 0..261 */
__sfr __at 0x7F PORT_H_COUNTER;   /* the cycle within it; a write is the PSG */
__sfr __at 0xDC PORT_JOY_A;       /* P1: UP DOWN LEFT RIGHT B1 B2, active low */
__sfr __at 0xDD PORT_JOY_B;       /* P2, on the SMS's split layout; unused here */
__sfr __at 0x00 PORT_GG_INPUT;    /* Game Gear only: bit 7 = START, active low */
__sfr __at 0x06 PORT_GG_PSG;      /* Game Gear only: PSG L/R routing, write-only */
#else
/* The host suites compile the same sources against mock/gg_runtime.c, where these are plain bytes
   the recorder owns. The shim's declarations are in gg_shim.h; this is the cart side. */
#endif

/* ── the address a data-port write lands on ─────────────────────────────────────────────── */
/* The control port takes two bytes: the low 8 bits of the address, then the high 6 bits with a
   prefix in the top two. Register writes use the 0x80 prefix, and the convention is **value
   first, then `0x80 | reg`** - the order the scaffold's loader uses and the VDP expects. */
#define VDP_VRAM_WRITE 0x40
#define VDP_VRAM_READ 0x00
#define VDP_REG_WRITE 0x80
#define VDP_CRAM_WRITE 0xC0
#define VDP_STATUS_BIT 0x80 /* bit 7 of a read from $BF: the vblank flag, cleared by the read */

/* ── the registers this port writes ─────────────────────────────────────────────────────── */
/* The baseline the scaffold boots with, with two registers changed and the reason written where the
   change can be checked:

     R0 0x36  mode 4 (the only useful one), interrupts off
     R1 0x00  the picture off, nothing vectored - `display_on` rewrites it with bit 6
     R2 0xFF  the name table at $3800 (the core reports $3800, and the map bytes land there)
     R3 0xFF  (the SG-100 colour table; ignored in mode 4)
     R4 0x00  the **background** pattern table at **$0000**. Bit 4 selects $4000, and 0xFF selects
              it: the bank uploaded to $2000 is then not what the plane draws. See the note below the
              registers - this is the one register the scaffold's value gets wrong for this port.
     R5 0xFF  the sprite attribute table: 64 Y bytes at $3F00, 64 (X, tile) pairs at $3F80
     R6 0x00  the **sprite** pattern table at **$0000**, the same bank as the background's, so a
              tile number is a tile number on both planes - 256 of them, shared
     R7 0x00  the border colour: sprite palette entry 0
     R8 0x00  background X scroll, R9 0x00: this port never scrolls, so both stay 0 and the name
              table's cell (0,0) is the framebuffer's top-left pixel
     R10 0xFF no line interrupt

   R4 and R6 are the two to distrust a comment about, in both directions. The scaffold's comment says
   R4 = 0xFF means "$0000" and R6 = 0xFF means "$2000"; `frame({op:'verify'})` on the running
   scaffold answers "$2000" for **both** - a summary of the register bytes, and the same text the
   scaffold's comment is built from. Neither is what the VDP draws. Measured on this port with the
   scaffold's 0xFF values: the tile bank at $2000 read back byte for byte through the data port, the
   name table read back the cells the screens staged, CRAM read back the palette - and the framebuffer
   was **one colour, 100 % of its pixels**: the pattern tables the plane indexes were empty. With
   R4 = R6 = 0x00 and the bank at $0000 the picture is there. The gate is `frame({op:'verify'})` plus
   the decoded screenshot, which is the only question in this file that answers "what is drawn". */
#define VDP_R_MODE 0
#define VDP_R_DISPLAY 1
#define VDP_R_NAME_TABLE 2
#define VDP_R_BG_TILES 4
#define VDP_R_SPRITE_ATTR 5
#define VDP_R_SPRITE_TILES 6
#define VDP_R_BORDER 7
#define VDP_R_SCROLL_X 8
#define VDP_R_SCROLL_Y 9
#define VDP_R_LINE_IRQ 10
/* R1's bits, in the meaning the running core gives them (measured: the scaffold's comment calls
   0x80 "display OFF, vblank IRQ off" and 0xE0 "display on, vblank IRQ on, 192-line", and
   `frame({op:'verify'})` reads the picture off with the scaffold's value):

     bit 7  the interrupt enable. The scaffold's "display OFF" constant has it **set**, so a port
            that boots through it runs every frame in the crt0's IM1 handler at $0038 - measured,
            PC 0x0038 with the display off, which is what the scaffold's value does to a poll.
            This port polls the vblank flag out of $BF, so the bit stays clear and nothing vectors.
     bit 6  the display. 0x40 is a picture, 0 is not.
     bit 5  sprite size: set is 8x16. The scaffold's 0xE0 turns it on while calling it "192-line",
            and `frame({op:'verify'})` reports 8x16 from it. The port draws 8x8 corner brackets, so
            it stays clear, and the core says "Sprite size 8x8".

   bits 0..4 are the colour-table and scroll-mode bits, all 0 in mode 4. */
#define VDP_R1_DISPLAY_ON 0x40u  /* the picture on, 8x8 sprites, no interrupt */
#define VDP_R1_DISPLAY_OFF 0x00u /* the picture off, and nothing vectored: the bank goes in while the VDP is not drawing */

/* ── the VDP's own RAM ──────────────────────────────────────────────────────────────────── */
/* 16 KB of VRAM, addressed through the data port.
 *
 * The addresses are measured off the picture, and the first attempt at them is worth recording,
 * because the emulator answers two different questions and only one of them is "what is on
 * screen": `frame({op:'verify'})` on a build with the tile bank uploaded to **$2000** and R4 = R6 =
 * 0xFF reported "BG tile data base: $2000" and "Sprite tile data base: $2000" - the numbers the
 * scaffold's comment claims - while the framebuffer was **one colour, 100 % of pixels, #ffffff**,
 * and the name table, the tile bytes and CRAM all read back correct through the data port. The VDP
 * was drawing the tile data where its pattern tables really are, and they were empty: R4 bit 4 set
 * moves the **background** pattern table to **$4000** (clear = $0000), and R6 bit 4 moves the
 * **sprite** pattern table to **$2000** (clear = $0000). Nothing in the core's summary text says so;
 * the picture is what answers, and the picture was blank.
 *
 * So the port keeps one 8 KB bank of 256 tiles at **$0000** - where a 4-bit pattern table starts on
 * the SMS, where the Game Gear's sprites read, and where the name table at $3800 leaves it room -
 * and writes R4 = R6 = 0x00. The shared bank is what makes a tile number a tile number on both
 * planes; the GB port's "a sprite tile must be below 128" rule has no twin here because the planes
 * share the whole bank, not half of it. */
#define VRAM_SIZE 0x4000u
#define VDP_TILE_BANK 0x0000u    /* the pattern table R4 = R6 = 0x00 selects for both planes */
#define VDP_TILE_BYTES 0x2000u   /* 8 KB: 256 tiles of 32 bytes */
#define TILES_IN_BANK 256u
#define TILE_BYTES 32u           /* 8 rows of 4 bytes: **byte 4N+p is bitplane p of row N, MSB = the leftmost pixel**; the index is `(p3<<3)|(p2<<2)|(p1<<1)|p0` */
#define VDP_NAME_TABLE 0x3800u   /* the 32x28 tile map, two bytes a cell */
#define NAME_TABLE_BYTES 1792u   /* 32 * 28 * 2 */

/* The sprite attribute table is split in two, and the split is the SMS' - which the Game Gear kept:
   **64 Y bytes, stride 1, at $3F00**, then **64 (X, tile) pairs, stride 2, at $3F80**. R5 = 0xFF
   selects both. The port stages the table at that order and those strides, so the upload is a run of
   64 and a run of 128 with no copy, the staged bytes are the hardware's bytes, and the accessors
   `screen_sat_y` / `_x` / `_tile` read them where the VDP reads them.

   The order is worth its own measurement, because the plausible reading is the wrong one: this port
   first put the (X, tile) pairs at $3F00 and the Y bytes at $3F80 - a Game Gear shape with a byte to
   spare in each half - and read the VRAM back to confirm the bytes were where it wrote them. They
   were, and that proved nothing: the data port answers "what is at this address" and the VDP answers
   "what am I drawing". `sprites({op:'inspect'})` gives the second answer, and the platform's own docs
   say to trust it over any comment. With the pairs first, slot 0 reported **x 64, y 49, tile 0** -
   the x from the Y byte, the y from the tile byte, the tile from the padding - and the cursor box was
   nowhere on the screen. With the Y bytes first, the box is where the screens put it.

   The Y byte is also **one less than the line the sprite draws on**: inspect reported y 49 for a Y
   byte of $30. So a sprite staged at `SPR_Y(row)` paints from the row's second line down, one pixel
   low. The port keeps the plain arithmetic - a 1-pixel offset is a fact about the picture, not a
   layout bug to compensate for - and the screenshot decoder is what sees it: the cell a cursor sprite
   sits on is the sprite's pixels over one line of the tile under it, so it matches no tile, and the
   gate expects that. */
#define VDP_SPRITE_Y 0x3F00u     /* 64 Y bytes, stride 1; the VDP draws at Y + 1 */
#define VDP_SPRITE_XT 0x3F80u    /* 64 (X, tile) pairs, stride 2 */
#define SAT_BYTES 256u
#define SPRITE_SLOTS 64u
#define SPRITES_PER_LINE 8u      /* the hard limit: the VDP drops the ninth sprite on a row */
#define SPRITE_Y_HIDDEN 0xE0u    /* off the 192-line area, and NOT the $D0 terminator */
#define SPRITE_Y_TERMINATOR 0xD0u /* the renderer stops scanning slots at this Y: never written */

/* A name-table cell: the tile index in the low 8 bits (the 9th is the bank's, unused at 256),
   then the attribute byte: bit 1 hflip, bit 2 vflip, bit 3 palette, bit 4 priority. The port
   writes flip 0, the background palette, no priority, so the attribute is 0 everywhere - the
   cursor's flipping is done by placing four corner tiles, not by flipping one. */
#define CELL_ATTR_NONE 0x00

/* ── the palette ────────────────────────────────────────────────────────────────────────── */
/* CRAM: 32 entries, 2 bytes each, 4 bits per channel, little-endian: entry i is bytes 2i =
   (g << 4) | r and 2i+1 = b, the loader in the scaffold's own packing. Entries 0..15 are the
   background's, 16..31 the sprites', and **sprite entry 0 is the transparency**: a pixel drawn
   with colour 0 on a sprite shows what is behind it. */
#define CRAM_BYTES 64u
#define CRAM_ENTRIES 32u
#define PAL_BG_BASE 0u
#define PAL_SPRITE_BASE 16u

/* ── the pads ───────────────────────────────────────────────────────────────────────────── */
/* Port $DC, active low, inverted by the read so a set bit means pressed. START is **not** on
   $DC: the Game Gear puts it on port $00 bit 7, which is why a read that only touches $DC has no
   start button and a title screen nobody can leave. */
#define PAD_UP 0x01u
#define PAD_DOWN 0x02u
#define PAD_LEFT 0x04u
#define PAD_RIGHT 0x08u
#define PAD_B1 0x10u   /* the fire: `west` / `b` in the emulator's mapping */
#define PAD_B2 0x20u   /* button 2: `east` / `a` */
#define PAD_START 0x80u

/* ── the frame ──────────────────────────────────────────────────────────────────────────── */
/* 262 lines of 228 cycles at 3.58 MHz: 59 736 cycles a frame, about 19.95 Hz. Lines 0..191 are
   the picture and the blanking runs to 261: about 70 lines, 15 960 cycles. The counters are
   read-only and free: `$7E` is the line, `$7F` the cycle in it, so the flush's cost is measured,
   not argued - `gg_layout.h`'s probe carries the pair.

   The frame boundary this port uses is the **V-counter**, not the status register's vblank flag,
   and that is a measurement. The scaffold's `wait_vblank` polls bit 7 of a read from `$BF`, and the
   cartridge parks in that poll: the CPU's PC sits in the three-instruction loop at $02C4 (`in
   a,($BF)`, `rlca`, `jr nc,$2C4`) for hundreds of emulated frames with `$3E` and `$1F` in A - bits
   5 and 6, the sprite flags, are set and bit 7 is clear every time - and the probe's `frames`
   counter stops at 166 while the emulator keeps drawing. The reason is the hardware's: the flag is
   the SMS's /INT handshake, and a Game Gear cartridge has nothing to interrupt, so the core raises
   it for a Master System image and not for a Game Gear one. `$7E` does count, on this core and on
   the handheld: the probe's scanline fields come off it, and they read 193 at the blanking's start
   and 96 in the picture, which is a working counter.

   The spin bound is the safety valve a hardware loop needs: the V-counter is polled at about one
   poll per 12 cycles, a frame is 59 736, so a bounded wait of 20 000 polls is about four frames -
   enough for the two-stage wait (leave the blanking, then wait for the next) twice over, and small
   enough that a counter that stops counting is a frame loop that keeps running and a probe that
   says so (`vblank_spin_last` at the bound) instead of a parked CPU. */
#define FRAME_LINES 262u
#define FRAME_CYCLES 59736u
#define VISIBLE_LINES 192u
#define BLANKING_LINES 70u
#define VBLANK_SPIN_MAX 20000u
#define LINES_PER_FRAME_VIS 18u /* the window: 144 px */

/* ── the geometry ───────────────────────────────────────────────────────────────────────── */
/* The framebuffer is 256x192; the Game Gear's LCD shows the centred 160x144, and the emulator's
   screenshot returns only that. The name table covers the framebuffer, so the **visible** grid
   starts at column 6, row 3, and the port lays out 20 columns by 18 rows inside it - the same
   grid the Game Boy port lays out, which is why the wording assertions carry over unchanged.

   Sprite coordinates are hardware coordinates: the visible region is x in [48,207], y in
   [24,167], and `sprites({op:'inspect'})` reports them that way. A sprite at SAT x 48, y 24 is
   at the window's top-left pixel; the port adds the offsets to every sprite position. */
#define FB_W 256
#define FB_H 192
#define VIS_X0 48
#define VIS_Y0 24
#define VIS_X1 207
#define VIS_Y1 167
#define VIS_W 160
#define VIS_H 144
#define VIS_COL0 6  /* VIS_X0 / 8: the first visible name-table column */
#define VIS_ROW0 3  /* VIS_Y0 / 8: the first visible name-table row */
#define VIS_COLS 20 /* 160 / 8: the screen the layout is written for */
#define VIS_ROWS 18 /* 144 / 8, and the whole screen: no camera, no scroll */
#define MAP_COLS 32
#define MAP_ROWS 28

#define VROW(r) ((uint8_t)((r) + VIS_ROW0))
#define VCOL(c) ((uint8_t)((c) + VIS_COL0))
#define SPR_X(col) (uint8_t)(VIS_X0 + (col) * 8)
#define SPR_Y(row) (uint8_t)(VIS_Y0 + (row) * 8)

/* ── the PSG ────────────────────────────────────────────────────────────────────────────── */
/* The SN76489, written through port $7F: a latch byte (0x80 | channel<<5 | tone/noise) then a
   value byte, 7 bits each. The Game Gear adds the stereo register at $06 (bits 0-3 route the
   channels right, 4-7 left); the port writes 0xFF, everything to both speakers, because the
   emulator decodes one mono stream and a route nobody asked for is a sound that is half gone. */
#define PSG_LATCH_TONE(ch) (uint8_t)(0x80u | ((ch) << 5))
#define PSG_LATCH_NOISE 0xE0u
#define PSG_STEREO_BOTH 0xFFu

#endif /* GG_UI_GG_HARDWARE_H */
