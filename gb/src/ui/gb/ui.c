/* ui.c - the cartridge: the state's fixed address, the shim the screens call, the frame loop.

   Everything that can be tested on a host is in play.c (what a button does) and screen.c (what
   the state looks like); this file is the rest, and it is all silicon: the LCD, the joypad
   register, the OAM DMA, the APU, and where the state lives in WRAM.

   Three facts shape it:

   - **The state, the staged map and the layout probe are at fixed addresses** (GAME_RAM, MAP_RAM,
     PROBE_RAM: gb_layout.h is the contract, and the pages are above the linker's data, which the
     crt0 clears). On this platform a pinned array whose placement the compiler ignored, or a page
     that lands inside the .bss, is silent corruption and not a link error - both happened here, and
     gb_layout.h records what each looked like. Fixed addresses are also what a scripted
     playthrough reads the rules out of: the Game Boy answer to the SNES port's fixed RAM.
   - **VRAM is writable in vblank, or with the LCD off.** Every write goes through the shim, from
     screen_flush(). The 4 KB tile pool is uploaded once at boot with the LCD off, which is the
     only transfer of its size and is not inside a frame.
   - **The pad is multiplexed and active low.** joypad_read() does the two-row read; the edge
     detection that makes a held button fire once is in play.c, where the suite can reach it.
*/

#include "src/ui/gb/ui.h"
#include "src/ui/gb/calltest.h"

#include "assets/art.h"
#include "gb_hardware.h"
#include "gb_runtime.h"
#include "src/ui/gb/gb_shim.h"
#include "src/ui/gb/play.h"
#include "src/ui/gb/screen.h"

/* Annotated on the definition **and** on ui.h's `extern`, with the same address on both - the
 * pattern gb_runtime.c uses for `shadow_oam` (`__at (0xC100) uint8_t shadow_oam[160];` against
 * `extern __at (0xC100) uint8_t shadow_oam[160];`). SDCC's own words when the two halves disagree
 * are an error, "extern definition for `X` mismatches with declaration", which is the good outcome:
 * the shape is checked by the compiler, and the probe's `game_addr` is the second pair of eyes. */
/* Not pinned, unlike the pages above, and it cannot be: `__at` is only sound for a variable one
   translation unit touches. With the annotation on the definition **and** the header's `extern` -
   which SDCC requires, the mismatched pair fails to compile - the defining module gets the absolute
   address and every other module gets a linker-assigned one. Measured on this port: the screens
   drew "HEALTH 20" truthfully from the linker's copy at $C470 while the pinned page $CA00 stayed
   all fill, and no write to $CA00 happened in 30 frames from boot. Two objects, one of them real.
   So the state lives where the linker puts it, and `probe.game_addr` is where a manifest reads it:
   the address is published, not asserted. */
GB_AT(STATE_RAM) game_state_t game;

/* The layout report, pinned where the emulator checks read it. The offsets come off the state the
   game is played through - the subtraction `offsetof` is defined with - and the sizes are the
   compiler's, so the page states what this build's layout **is**, and a check that reads a field at
   an offset the probe disagrees with fails out loud. That is the only way to know on this target:
   SDCC rejects `offsetof` and an address-of expression in a `_Static_assert`, so the layout cannot
   be asserted at compile time, and a check reading the wrong byte reads a plausible number.

   Annotated here, and on ui.h's `extern`, with the same address: the `shadow_oam` pattern. */
GB_AT(PROBE_RAM) layout_probe_t probe;

static uint16_t field_offset(const uint8_t *field)
{
    return (uint16_t)(field - (const uint8_t *)&game);
}

/* The same trick on the probe's own page: the byte distance from the page's first byte to a field is
   that field's offset, and the compiler computes it, so the emulator reads the fields where this
   build put them rather than where a table in a comment says they are. It matters: SDCC's sm83 port
   packs a struct and the host compiler pads it, and the two layouts part company at the first
   `uint16_t` that follows an odd number of bytes - `map_requeued`, at 221 on the cartridge and 222
   on the host - so a host-computed offset table reads the whole tail a byte low. Measured: a state
   at health 20 read back as 201, which is the byte `0xC9` next door. */
static uint16_t probe_offset(const uint8_t *field)
{
    return (uint16_t)(field - (const uint8_t *)&probe);
}

void ui_probe_report(void)
{
    if (probe.magic != PROBE_MAGIC) {
        probe.magic = PROBE_MAGIC;
        probe.state_size = (uint16_t)sizeof(game_state_t);
        probe.status_size = (uint16_t)sizeof(game_status_t);
        probe.probe_size = (uint16_t)sizeof(layout_probe_t);
        /* The offsets, taken off the real state: the same subtraction `offsetof` is defined with,
           spelled on the object, because SDCC's front end will not fold the null-pointer form into a
           `_Static_assert`. The `player.` on the first four is the reason to do it this way at all:
           the player is a nested struct, so a hand-written offset list is exactly the kind of thing
           that is easy to get wrong and impossible to notice. The player is the state's first
           member, so its 16 bytes are the state's first 16 and the offsets come out as 0, 1, 2 and
           15 - which the emulator checks read off the cartridge, where a wrong one fails. The
           arrays pass as themselves (an array's address is its first element, and taking the address
           of the array is a pointer to the array, which is not the type asked for), and the two
           fields that are not bytes - the `enum` status and the 16-bit score - are cast to a byte
           address, which is what an offset is. */
        probe.off[0] = field_offset(&game.player.health);
        probe.off[1] = field_offset(&game.player.weapon_card);
        probe.off[2] = field_offset(game.player.attached);
        probe.off[3] = field_offset(&game.player.attached_count);
        probe.off[4] = field_offset(game.room);
        probe.off[5] = field_offset(&game.room_length);
        probe.off[6] = field_offset(game.deck);
        probe.off[7] = field_offset(&game.deck_length);
        probe.off[8] = field_offset((const uint8_t *)&game.status);
        probe.off[9] = field_offset((const uint8_t *)&game.score);
        probe.off[10] = field_offset(&game.must_complete_room);
        probe.off[11] = field_offset(&game.potion_used_this_room);
        probe.off[12] = field_offset(game.engaged);
        probe.off[13] = field_offset(&game.engaged_count);
        probe.map_ram = MAP_RAM;
        probe.map_bytes = MAP_RAM_BYTES;
        probe.oam_shadow = OAM_SHADOW_RAM;
        probe.oam_src_addr = (uint16_t)staged_oam;
        /* The page's own offsets, so the emulator reads this build's layout and not a table that
           goes stale the day a field is added: sm83 packs where the host compiler pads, and the two
           part company at the first uint16_t on an odd byte. */
        probe.off_probe[0] = probe_offset((const uint8_t *)&probe.frames);
        probe.off_probe[1] = probe_offset((const uint8_t *)&probe.paints);
        probe.off_probe[2] = probe_offset((const uint8_t *)&probe.widest);
        probe.off_probe[3] = probe_offset((const uint8_t *)&probe.idle_frames);
        probe.off_probe[4] = probe_offset((const uint8_t *)&probe.map_start_ly);
        probe.off_probe[5] = probe_offset((const uint8_t *)&probe.map_end_mode);
        probe.off_probe[6] = probe_offset((const uint8_t *)&probe.map_dropped);
        probe.off_probe[7] = probe_offset((const uint8_t *)&probe.map_requeued);
        probe.off_probe[8] = probe_offset((const uint8_t *)&probe.state_health);
        probe.off_probe[9] = probe_offset((const uint8_t *)&probe.state_deck_length);
        probe.off_probe[10] = probe_offset((const uint8_t *)&probe.state_deck_sum);
        probe.off_probe[11] = probe_offset((const uint8_t *)&probe.probe_size);
        probe.off_probe[12] = probe_offset((const uint8_t *)&probe.game_addr);
        probe.off_probe[13] = probe_offset((const uint8_t *)&probe.map_addr);
        probe.off_probe[14] = probe_offset((const uint8_t *)&probe.state_ptr);
        probe.off_probe[15] = probe_offset((const uint8_t *)&probe.off);
        probe.off_probe[16] = probe_offset((const uint8_t *)&probe.row_dirty);
        probe.off_probe[17] = probe_offset((const uint8_t *)&probe.map_flush_bytes);
        probe.off_probe[18] = probe_offset((const uint8_t *)&probe.map_ram);
        probe.off_probe[19] = probe_offset((const uint8_t *)&probe.oam_src_addr);
        probe.off_probe[20] = probe_offset((const uint8_t *)&probe.probe_addr);
        probe.off_probe[21] = probe_offset((const uint8_t *)&probe.state_attached_byte);
        probe.off_probe[22] = probe_offset((const uint8_t *)&probe.state_room_length);
        probe.off_probe[23] = probe_offset((const uint8_t *)&probe.state_seed);
        probe.off_probe[24] = probe_offset((const uint8_t *)&probe.state_status);
        probe.off_probe[25] = probe_offset((const uint8_t *)&probe.state_attached);
        probe.off_probe[26] = probe_offset((const uint8_t *)&probe.state_engaged);
        probe.off_probe[27] = probe_offset((const uint8_t *)&probe.state_room_sum);
        probe.off_probe[28] = probe_offset((const uint8_t *)&probe.state_score);
        probe.off_probe[29] = probe_offset((const uint8_t *)&probe.state_size);
        probe.off_probe[30] = probe_offset((const uint8_t *)&probe.status_size);
        /* The compiler's own answer for where the pinned objects ended up. A placement annotation
           it ignored leaves the object in .bss and nothing in the object file says so; this does. */
        probe.game_addr = (uint16_t)&game;
        probe.probe_addr = (uint16_t)&probe;
        probe.map_addr = (uint16_t)screen_map_tiles;
    }
    probe.frames = play_frames();
}

/* ── the shim, over the runtime ────────────────────────────────────────────────────── */

void ui_oam_dma_flush(void)
{
    /* One instruction: start the DMA from the page the screens wrote their sprites into.

       There is no staging copy, and that is the point. The DMA latches only the **page** of its
       source, so `staged_oam` (screen.c) is pinned page-aligned at OAM_SRC_RAM and the screens
       draw the frame's four cursor sprites and card sprites straight into it. A separate buffer
       would cost a 160-byte copy through a generic pointer - about 5 000 cycles, the same order as
       the whole 7 296-cycle blanking window - and the window is the only time an OAM DMA and a VRAM
       write are honoured. Spending it on a copy is how the map upload ended up in the frame's
       rendering period, where the PPU dropped its bytes.

       The source is the port's page, not the runtime's `shadow_oam`: that one is an absolute object
       at $C100 with SDCC's `.bss` allocated across the page, so 160 sprite bytes written into it
       overwrite the linker's variables - which is how the screens' "a snapshot exists" flag came
       back 0 sixty times a second and every frame repainted. */
    oam_dma_copy(staged_oam);
#ifdef __SDCC
    /* Mode 0 (hblank) and 1 (vblank) are the modes in which OAM is accessible; 2 and 3 are the
       PPU reading it, and a DMA started there is the sprite table being written under the PPU.
       Recorded on the frame, because the fix is a timing budget and a budget needs a meter. */
    probe.dma_mode = gb_ppu_mode();
    if (probe.dma_mode >= 2u) {
        probe.dma_illegal = (uint16_t)(probe.dma_illegal + 1u);
    }
#endif
}

uint8_t gb_scanline(void)
{
    return LY;
}

uint8_t gb_ppu_mode(void)
{
    return (uint8_t)(STAT & 3u);
}

#define VRAM_TILE_BLOCK 0x8000u /* LCDC bit 4 set: tiles 0..255, the block the sprites share */
#define VRAM_MAP_BASE 0x9C00u   /* LCDC bit 3 set: the 32x32 map the BG scans */

/* The row copy, in assembly, because the blanking window is a cycle budget and SDCC's codegen for
   a C byte copy does not fit it.

   What SDCC builds for `*d++ = *s++` (`ldhl sp,8 / ld a,(hl+) / ld e,a / ld d,(hl) / ld a,(bc)
   / inc bc / ld (de),a / inc de`, the disassembly at $669) keeps the source and destination in
   **stack slots**, and measures **228 cycles a byte** on the running ROM: one 20-byte map row is
   4 560 cycles, which is the entire 10-line window, so a row can never be written and nothing
   else can be. The loop below is `ld a,(de) / inc de / ld (hl),a / inc hl / dec b / jr nz`,
   42 cycles a byte: a row is 840 cycles, 1.8 scanlines, and two of them fit the window with room
   for the sprite DMA.

   The source and destination cross the seam as plain 16-bit globals because the routine owns
   DE and HL: `__asm` blocks are opaque to the compiler, so anything it clobbers has to be
   saved by hand (push/pop), and the arguments have to be reachable by a name the assembler
   knows - a `static` C variable gets a mangled one, so they are file-scope globals, one byte
   each, because sdasgb will not do arithmetic on a symbol inside an addressing mode, and its
   immediates are written `#20`. */
uint8_t vram_copy_src_lo;
uint8_t vram_copy_src_hi;
uint8_t vram_copy_dst_lo;
uint8_t vram_copy_dst_hi;

#ifdef __SDCC
void vram_copy_row_asm(void) __naked
{
    __asm
    ; de = source, hl = destination, b = the byte count. The three registers the C caller may be
    ; using are restored on the way out; a naked function has no prologue to do it.
        push   de
        push   hl
        push   bc
        ; The pair goes in a byte at a time: `ld de,(addr)` is not an instruction on the LR35902,
        ; and `ld a,(sym + 1)` is not addressing sdasgb accepts - hence the four byte-sized globals.
        ld     a, (_vram_copy_src_lo)
        ld     e, a
        ld     a, (_vram_copy_src_hi)
        ld     d, a
        ld     a, (_vram_copy_dst_lo)
        ld     l, a
        ld     a, (_vram_copy_dst_hi)
        ld     h, a
        ld     b, #20
    _vram_copy_row_loop:
        ld     a, (de)
        inc    de
        ld     (hl), a
        inc    hl
        dec    b
        jr     nz, _vram_copy_row_loop
        pop    bc
        pop    hl
        pop    de
        ret
    __endasm;
}
#endif

void vram_write_map_row(uint8_t row, const uint8_t *tiles)
{
#ifdef __SDCC
    uint16_t src;
    uint16_t dst;
# ifdef GB_PROBE_COPY_LY /* off: measured to cost more than the window it measures (see screen.c) */
    ((layout_probe_t *)(uint16_t)PROBE_RAM)->copy_entry_ly = gb_scanline();
# endif
    /* The address goes into a local **once**. Writing the same expression into two byte-sized
       globals - `(BASE + row * COLS) & 0xFF` and `(BASE + row * COLS) >> 8` - is what SDCC sm83
       broke: it emits `ld hl,$C173` for the first store's address, then reuses that hl as the
       value for the second, and computes the high byte of `0x73 << 5` - $0E - so row 0's
       destination came out $AA00, a write into the tile block's mirror. The screen came out
       blank, the frame reported a clean 20-byte upload inside vblank, and no write ever reached
       $9C00. A local, spelled once, gives the register allocator nothing to fold. */
    src = (uint16_t)tiles;
    dst = (uint16_t)(VRAM_MAP_BASE + (uint16_t)row * GB_MAP_COLS);
    vram_copy_src_lo = (uint8_t)src;
    vram_copy_src_hi = (uint8_t)(src >> 8);
    vram_copy_dst_lo = (uint8_t)dst;
    vram_copy_dst_hi = (uint8_t)(dst >> 8);
    vram_copy_row_asm();
# ifdef GB_PROBE_COPY_LY
    ((layout_probe_t *)(uint16_t)PROBE_RAM)->copy_exit_ly = gb_scanline();
# endif
#else
    memcpy_vram((void *)(uint16_t)(VRAM_MAP_BASE + (uint16_t)row * GB_MAP_COLS), tiles, GB_COLS);
#endif
}


void vram_write_tiles(uint16_t first_tile, const uint8_t *data, uint16_t n)
{
    memcpy_vram((void *)(uint16_t)(VRAM_TILE_BLOCK + first_tile * 16u), data, n);
}

/* The LCDC byte the shim's writes have to agree with, bit by bit:
     bit 0  BG on            bit 1  sprites on     bit 2  8x8 sprites (0)
     bit 3  BG map at $9C00  bit 4  tile data at $8000, indexed 0..255 unsigned
     bit 7  LCD on
   The tile-data bit is what lets one 256 tile pool serve the map and the cursor: sprites reach
   0..127 of the same array, so assets/art.h keeps every sprite tile below 128. Both addresses
   are the ones vram_write_* writes to, and the pair is stated once, here: a mismatch is the
   platform's silent failure, a screen drawn into memory the PPU never reads. */
#define LCDC_ON 0x9bu
#define LCDC_OFF 0x00u

void display_init(uint8_t bgp, uint8_t obp0)
{
    LCDC = LCDC_OFF; /* the tile pool goes in with the LCD off: VRAM is free then */
    BGP = bgp;
    OBP0 = obp0;
    OBP1 = obp0;
    SCX = 0;
    SCY = 0;
    oam_clear();
    oam_dma_init_hram();
    enable_vblank_irq();
    sound_init();
}

void display_on(void)
{
    LCDC = LCDC_ON;
}

void sfx_play(uint8_t effect)
{
    /* The 4-channel APU, fire and forget: one note per event, on channel 2, the plain square, so
       nothing sweeps the pitch out from under the effect. No music - a deliberate omission,
       recorded in the README. */
    switch (effect) {
        case SFX_ENGAGE:
            sound_play_tone(2, 1923, 6);
            break;
        case SFX_AVOID:
            sound_play_tone(2, 1750, 4);
            break;
        case SFX_COMPLETE:
            sound_play_tone(2, 1798, 10);
            break;
        case SFX_WIN:
            sound_play_tone(2, 1546, 24);
            break;
        case SFX_LOSE:
            sound_play_noise(24);
            break;
        case SFX_MOVE:
            sound_play_tone(2, 2041, 2);
            break;
        default:
            break;
    }
}

/* ── the loop ──────────────────────────────────────────────────────────────────────── */

/* The probe's page is pinned, so the crt0's .bss clear does not reach it: on power-up every byte of
   it is WRAM's fill (measured: 0xFF), and the counters the frame loop *increments* - `map_dropped`,
   `dma_illegal`, `map_requeued` - accumulated from the fill and reported 32 767 and 65 535 for a run
   with nothing dropped. Fields the program assigns are truthful, which is what made the page look
   sound. So the page is cleared here, once, at boot: the program owns every byte it reads back. */
static void probe_clear(void)
{
#ifdef __SDCC
    uint8_t *bytes = (uint8_t *)(uint16_t)PROBE_RAM;
    uint16_t i;
    for (i = 0u; i < (uint16_t)sizeof(layout_probe_t); i++) {
        bytes[i] = 0u;
    }
#endif
}

void ui_run(void)
{
    probe_clear();
    /* One probe of the link, before the game starts: a function in its own translation unit,
       handed three arguments spelled as constants, keeping what it was handed. The probe publishes
       the answers, and the emulator reads them. See calltest.c. */
    calltest((uint16_t)0x1234u, (uint32_t)0x00DEu, &game);
    /* The layout first, then the game: the report fills the offset tables the frame loop publishes
       the state through, and a first frame that published from a zeroed table would read the state's
       first byte for every field. */
    ui_probe_report();
    play_boot(&game);
    for (;;) {
        /* The loop is frame-synchronized by screen_flush(), which waits for a vblank before it
           touches VRAM or starts an OAM DMA: one pass of this loop is one frame. Adding a second
           wait here is a bug, not a fix - it halves the frame rate and puts the pad read a frame
           behind the drawing. */
        play_pad(joypad_read());
        play_frame();
        ui_probe_report();
    }
}
