/* screen.c - the Game Gear screens: draw what the state says, keep no rule of your own.

   The whole screen is 20x18 tiles of 8x8 pixels. A card is 5x5 tiles - rank in two glyph cells,
   a suit silhouette in one, a frame around them - and four of them fill the width exactly, so
   there is no camera, no scroll and no packing to solve. The cursor is four sprites, one at each
   corner of the pointed card: DMG allows 40 sprites and 10 per scanline, and this spends 4.

   Monochrome is the constraint, answered with shape and text rather than shading: the four suits
   are four distinct silhouettes (assets/art.h), and every card also spells its rank, which is
   how the 10 of spades survives 8 pixels wide.

   No rule lives here. Health, the room, the deck, the weapon and the engagement list are read
   out of the state, and the HUD's "NEED <5" is the weapon's wear limit stated as a number the
   engine already implies - the screens never decide what a player may do. Text is built by hand
   (the sb_* builder) instead of sprintf: stdio is about 2 KB of a 32 KB cart for nothing, and a
   bounded builder is what the width measurement below can trust.
*/

#include "src/ui/gg/gg_layout.h"
#include "src/ui/gg/screen.h"

#include "assets/art.h"
#include "src/game/cards.h"
#include "src/game/deck.h"
#include "src/ui/gg/gg_shim.h"

#define MAP_SIZE MAP_RAM_BYTES
#define SAT_SIZE SAT_RAM_BYTES
#define MESSAGE_SIZE 48u
#define LINE_SIZE 24u
/* The probe's fields are fixed sizes (gb_layout.h); the suite and the asserts below keep these from
   outgrowing them. */
#define SNAP_SIZE 21u
#define TILES_PER_TRANSFER 256u

/* The map upload's per-frame budget is `ROWS_PER_FLUSH`, in screen.h, where the measurement that
   set it is written: the window is 10 scanlines, a 20-byte row costs 7 of them in assembly, the
   sprite DMA 1 and arriving 2 - so one row, and two rows put the second one's first store in STAT
   mode 2, where the PPU is reading VRAM and a write to it is dropped. Dropped bytes are the failure
   this bounds against: a screen with a few characters missing, `verified:true`, and nothing in the
   code to say why. */


/* The staged map: the name table as the VDP wants it - 32 columns by 28 rows, two bytes a cell, in
   the table's own order - and the staged sprite attribute table, 256 bytes in the layout the VDP
   reads: the 64 Y bytes at [slot] - the bytes at $3F00 - then the 64 (X, tile) pairs at [0x80 +
   slot*2] - the bytes at $3F80. The screens write these
   and `screen_flush()` sends them; the VDP is never the source of truth, which is what makes a
   frame assertable on a host.

   On the cartridge both are pages of work RAM at the addresses gg_layout.h names, and the names
   **are** those addresses: the header makes `screen_map_cells` a cast of MAP_RAM to a pointer, so
   every indexed write below is a write at $D300 + i, and nothing in the toolchain is asked to
   place, resolve or honour an annotation. That is a measurement, not a preference. This port first
   used SDCC's `__at` on the definitions with matching `extern`s, exactly as the sibling port does,
   and the cartridge reported the objects at $0000: a page of zeros, while a bring-up step writing
   the same bytes through a literal address read back the magic, the linker's extent and a counter
   that ran. gg_layout.h keeps the account, and the emulator gate is what keeps it true.

   On a host build - the suites - they are plain arrays, and the same sources compile against them. */
#ifndef __SDCC
uint8_t screen_map_cells[MAP_SIZE];
uint8_t staged_sat[SAT_SIZE];
#endif
_Static_assert(MAP_SIZE == MAP_RAM_BYTES, "screen.c's map is the size the layout reserves");
_Static_assert(SAT_SIZE == SAT_RAM_BYTES, "and the staged SAT is the size the layout reserves");

static char message[MESSAGE_SIZE];
static char line_buf[LINE_SIZE];

static screen_t g_screen = SCREEN_TITLE;
static uint8_t g_result;
static uint8_t cursor;
static uint8_t weapon_mode;
static uint32_t shown_seed;
static uint8_t map_dirty;

/* what a frame cost, and the widest line the screens ever drew - the suite asserts on these */
static uint16_t map_bytes;
static uint16_t sat_flushes;
/* The staged sprite table has bytes the VDP does not have yet. The boot's whole-table upload
   clears it; a frame's cursor move sets it; the frame's slot upload clears it. An idle frame
   therefore spends **no** port writes on the sprite plane, which matters because the address setup
   and the two runs cost about 14 scanlines - a fifth of the blanking the name-table rows need.

   The static is `sat_pending` and the probe's field is `sat_dirty`: the cartridge build compiles all
   the C sources as one translation unit, where a file-scope name that matches a struct member is a
   name SDCC refuses to resolve (gg_runtime.c keeps the full account of the build failure). */
static uint8_t sat_pending;
static uint16_t sat_bytes;      /* port writes the sprite uploads have cost, 192 each */
static uint16_t tile_bytes;
static uint16_t palette_bytes;  /* CRAM bytes uploaded (boot: the whole 64) */
static uint8_t paint_why;       /* why the last frame repainted; see the probe's `why` */
static uint8_t paint_why_index; /* which byte moved, for reasons 2 and 3 */
static uint8_t paint_first;     /* the `first` argument the last frame passed in */
static uint16_t paints;        /* frames that repainted the screen */
static uint16_t idle_frames;    /* frames the view diff found nothing to paint */
static uint8_t widest_line;     /* the widest line the screens drew, in columns */
static uint8_t line_overflow;   /* lines that asked for more columns than the screen has */

/* a snapshot of every field the screens show: if none of them moved, the frame paints nothing */
static uint8_t row_dirty[VIS_ROWS];       /* which visible rows the last paint touched */
/* The lowest row the flush's scan has to look at. The scan happens inside the blanking window, so
   walking 18 flags to find a row at 16 is cycles taken off the bytes that can be sent; every place
   that marks a row lowers this, and the flush raises it past the rows it has sent. */
static uint8_t first_dirty;
static uint8_t snapshot[SNAP_SIZE];
static char snap_message[MESSAGE_SIZE];
/* `volatile` to keep this observable. The flag is set at the end of the view diff and read at the
   start of the next frame, and on the cartridge it read 0 every time - `paints` climbed with
   `frames` on a title screen nothing had changed, and the probe's `why` said "no snapshot" with the
   caller's `first` argument 0. The cause was the DMA source page, not the compiler (SAT_RAM,
   gb_layout.h): the sprite copy was writing over this byte. It stays `volatile` because the probe
   publishes it every frame, and a copy the compiler kept in a register between frames would hide
   exactly that class of bug - the host suite cannot see it, because a host gives a file-scope object
   a home. */
static volatile uint8_t have_snapshot;

/* ── the view's account, published to the layout probe ─────────────────────────────── */

#ifdef __SDCC
/* The cartridge build only: a host build has no $D100 to write to, and the suites read these
   numbers from the accessors below. The point is that the diff's own inputs are readable from
   outside the ROM - the snapshot, the message and its copy, the dirty rows, and whether the frame
   painted - because the drawing cannot be audited from VRAM (the core's map mirror reads blanks
   between frames) and a repaint loop is invisible in a screenshot. */
static void publish_view(void)
{
    layout_probe_t *p = (layout_probe_t *)(uint16_t)PROBE_RAM;
    uint8_t i;

    p->paints = paints;
    p->idle_frames = idle_frames;
    p->why = paint_why;
    p->why_index = paint_why_index;
    p->first_arg = paint_first;
    p->have_snapshot = have_snapshot;
    for (i = 0; i < SNAP_SIZE; i++) {
        p->snap[i] = snapshot[i];
    }
    for (i = 0; i < MESSAGE_SIZE; i++) {
        p->message[i] = (uint8_t)message[i];
        p->snap_message[i] = (uint8_t)snap_message[i];
    }
    for (i = 0; i < VIS_ROWS; i++) {
        p->row_dirty[i] = row_dirty[i];
    }
}
#else
#define publish_view()
#endif

/* The probe's fields are fixed sizes; these are the arrays that go into them. */
_Static_assert(SNAP_SIZE <= sizeof(((layout_probe_t *)0)->snap), "the snapshot fits the probe");
_Static_assert(MESSAGE_SIZE <= sizeof(((layout_probe_t *)0)->message), "the message fits the probe");
_Static_assert(MESSAGE_SIZE <= sizeof(((layout_probe_t *)0)->snap_message), "the message copy fits");
_Static_assert(VIS_ROWS <= sizeof(((layout_probe_t *)0)->row_dirty), "the dirty row list fits the probe");

/* ── the staged map ────────────────────────────────────────────────────────────────── */

static void mark_dirty_row(uint8_t row)
{
    row_dirty[row] = 1;
    if (row < first_dirty) {
        first_dirty = row;
    }
}

/* A cell of the staged map, in **visible** coordinates: column 0 is name-table column 6, row 0 is
   name-table row 3, because the Game Gear's LCD shows the centred 160x144 of a 256x192 framebuffer
   and the layout is written for the window, not for the framebuffer. A cell is two bytes - the
   tile index and the attribute - and the attribute is always 0: the port does not flip, does not
   use the second palette, and does not use priority, so the cursor is four corner tiles rather
   than one flipped one. A write outside the visible grid is not drawn and is not marked dirty. */
static void put(uint8_t x, uint8_t y, uint8_t tile)
{
    uint16_t at;
    if (x < VIS_COLS && y < VIS_ROWS) {
        at = (uint16_t)VROW(y) * 64u + (uint16_t)VCOL(x) * 2u;
        screen_map_cells[at] = tile;
        screen_map_cells[at + 1u] = CELL_ATTR_NONE;
        mark_dirty_row(y); /* only the visible rows are ever uploaded */
    }
}

static void clear_rows_dirty(void)
{
    uint8_t row;
    for (row = 0; row < VIS_ROWS; row++) {
        row_dirty[row] = 0;
    }
    first_dirty = 0;
}

static void fill_all(uint8_t tile)
{
    uint16_t i;
    for (i = 0; i < MAP_SIZE; i += 2u) {
        screen_map_cells[i] = tile;
        screen_map_cells[i + 1u] = CELL_ATTR_NONE;
    }
    /* Every visible row changed, so every visible row goes up: fill_all writes the map directly,
       bypassing put(), and a row that is painted but not marked dirty is a row the player never
       sees. */
    for (i = 0; i < VIS_ROWS; i++) {
        mark_dirty_row((uint8_t)i);
    }
}

static void fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t tile)
{
    uint8_t row, col;
    for (row = 0; row < h; row++) {
        for (col = 0; col < w; col++) {
            put((uint8_t)(x + col), (uint8_t)(y + row), tile);
        }
    }
}

static uint8_t str_len(const char *s)
{
    uint8_t n = 0;
    while (s[n] != 0 && n < 255u) {
        n++;
    }
    return n;
}

static void copy_text(char *dst, uint8_t cap, const char *src)
{
    uint8_t i = 0;
    while (i + 1u < cap && src[i] != 0) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

/* Text on a row, clipped to the screen's 20 columns, recording the widest line ever asked for:
 * the layout's promise is that no line is wider than the screen, and this measures it, the way
 * the SNES suite measures its 32 column screen. */
static void draw_line(uint8_t y, const char *s, uint8_t x0)
{
    uint8_t n = str_len(s);
    uint8_t i;
    for (i = 0; i < n && (uint8_t)(x0 + i) < VIS_COLS; i++) {
        put((uint8_t)(x0 + i), y, GLYPH(s[i]));
    }
    if (n > widest_line) {
        widest_line = n;
    }
}

static void draw_left(uint8_t y, const char *s) { draw_line(y, s, 0u); }

static void draw_right(uint8_t y, const char *s)
{
    uint8_t n = str_len(s);
    draw_line(y, s, n < VIS_COLS ? (uint8_t)(VIS_COLS - n) : 0u);
}

static void draw_center(uint8_t y, const char *s)
{
    uint8_t n = str_len(s);
    draw_line(y, s, n < VIS_COLS ? (uint8_t)((VIS_COLS - n) / 2u) : 0u);
}

/* ── text building, without stdio ──────────────────────────────────────────────────── */

typedef struct {
    char *buf;
    uint8_t cap;
    uint8_t len;
} sb_t;

static void sb_init(sb_t *sb, char *buf, uint8_t cap)
{
    sb->buf = buf;
    sb->cap = cap;
    sb->len = 0;
    if (cap) {
        buf[0] = 0;
    }
}

static void sb_ch(sb_t *sb, char c)
{
    if (sb->len + 1u < sb->cap) {
        sb->buf[sb->len++] = c;
        sb->buf[sb->len] = 0;
    }
}

static void sb_str(sb_t *sb, const char *s)
{
    uint8_t i = 0;
    while (s[i] != 0) {
        sb_ch(sb, s[i]);
        i++;
    }
}

static void sb_num(sb_t *sb, int16_t value)
{
    char digits[8];
    uint8_t n = 0;
    uint16_t magnitude = (uint16_t)value;
    if (value < 0) {
        sb_ch(sb, '-');
        magnitude = (uint16_t)(-value);
    }
    do {
        digits[n++] = (char)('0' + (magnitude % 10u));
        magnitude = (uint16_t)(magnitude / 10u);
    } while (n < sizeof(digits) && magnitude);
    while (n) {
        sb_ch(sb, digits[--n]);
    }
}

/* An unsigned number, for the one number on the screens that is not a quantity: the **seed**.
   `sb_num` is signed because the score, the health and the damage are signed, and a seed is none of
   those: it is the engine's `uint32_t`, a bit pattern the shuffle is a function of, and the panel's
   job is to let a run be asked for again.

   The first version printed the seed through `sb_num` after truncating it to 16 bits, and the
   cartridge was measured doing it: a run dealt from a seed whose low 16 bits are 0x869D printed
   `SEED -31003`. A seed has no sign, and a player cannot ask for -31003. The suite pins both
   halves: the seed prints unsigned over the full width, and the score keeps its `-`. */
static void sb_uint(sb_t *sb, uint32_t value)
{
    char digits[10];
    uint8_t n = 0;
    do {
        digits[n++] = (char)('0' + (value % 10u));
        value = value / 10u;
    } while (n < sizeof(digits) && value);
    while (n) {
        sb_ch(sb, digits[--n]);
    }
}

/* A card's rank as a face spells it: A, 2..10, J, Q, K. Exported for the same reason as
   `card_face` below: the rule belongs to the screens, and the suite reads the faces back through
   it, so a rank spelled any other way fails the suite rather than reaching a player. */
void card_rank_face(uint8_t card, char *out, uint8_t cap)
{
    sb_t sb;
    sb_init(&sb, out, cap);
    if (card_rank(card) >= FACE_RANK) {
        sb_ch(&sb, "JQKA"[card_rank(card) - FACE_RANK]); /* 11..14, the court cards */
    }
    else {
        sb_num(&sb, (int16_t)card_rank(card)); /* 2..10, spelled as they count */
    }
}

/* A card named the way its face names it: "10S", "AC", "--" for nothing. Every line that points at
   a card - the weapon strip, the engagement list, the card that ended a run - spells it this way,
   in the alphabet the face the player is looking at already uses. The rank's raw number would put
   "14S" on a screen whose card says "AS" and cost a player a card they cannot find: the SNES port's
   HUD prints 11..14 as numbers, and its faces do too, so the number is that port's notation and
   this port has its own. */
void card_face(uint8_t card, char *out, uint8_t cap)
{
    sb_t sb;
    char rank[4];
    sb_init(&sb, out, cap);
    if (card == CARD_NONE) {
        sb_str(&sb, "--");
        return;
    }
    card_rank_face(card, rank, sizeof(rank));
    sb_str(&sb, rank);
    sb_ch(&sb, suit_letter(card));
}

/* ── the message, wrapped to the screen ────────────────────────────────────────────── */

void screen_say(const char *text) { copy_text(message, MESSAGE_SIZE, text); }

const char *screen_message(void) { return message; }

/* Two lines of 20 columns. A word is broken only when it cannot fit on a line by itself, and a
 * tail that does not fit ends in '+' - which the suite catches, because every message the game
 * writes is pinned by wording and fits. */
static void draw_message(void)
{
    static char head[LINE_SIZE];
    static char tail[LINE_SIZE];
    uint8_t i, break_at, last, taken;

    if (message[0] == 0) {
        fill_rect(0u, ROW_MESSAGE, VIS_COLS, 2u, TILE_BLANK);
        return;
    }
    /* the first line: as much as fits, ending at the last space before the edge */
    break_at = 0;
    last = 0;
    for (i = 0; i < VIS_COLS && message[i] != 0; i++) {
        if (message[i] == ' ') {
            break_at = i;
        }
        last = i;
    }
    if (message[i] != 0 && break_at) {
        last = (uint8_t)(break_at - 1u);
    }
    for (i = 0; i <= last; i++) {
        head[i] = message[i];
    }
    head[last + 1u] = 0;
    draw_left(ROW_MESSAGE, head);

    /* the rest, if any */
    i = (uint8_t)(last + 1u);
    while (message[i] == ' ') {
        i++;
    }
    if (message[i] == 0) {
        fill_rect(0u, (uint8_t)(ROW_MESSAGE + 1u), VIS_COLS, 1u, TILE_BLANK);
        return;
    }
    copy_text(tail, LINE_SIZE, &message[i]);
    taken = str_len(&message[i]);
    if (taken > VIS_COLS) {
        tail[VIS_COLS - 1u] = '+';
        tail[VIS_COLS] = 0;
    }
    draw_left((uint8_t)(ROW_MESSAGE + 1u), tail);
}

/* ── the cards ─────────────────────────────────────────────────────────────────────── */

/* The card's centre icon as its base tile: the four tiles at base, base+1, base+2,
   base+3 are the 16x16 top-left, top-right, bottom-left, bottom-right. The centre is where
   a card's kind is read - a suit, a weapon, a potion - and at 8x8 it is one blob in a
   40x40 face: on a DMG screen the silhouette is the only thing that tells a club from a
   spade, so the centre is 16x16 and the small suit stays where a playing card puts it, in
   the corner beside the rank. */
uint8_t centre_tile(uint8_t card)
{
    if (is_weapon(card)) {
        return TILE_BIG_WEAPON;
    }
    if (is_potion(card)) {
        return TILE_BIG_POTION;
    }
    switch (card_suit(card)) {
        case SUIT_SPADES:
            return TILE_BIG_SPADE;
        case SUIT_HEARTS:
            return TILE_BIG_HEART;
        case SUIT_DIAMONDS:
            return TILE_BIG_DIAMOND;
        default:
            return TILE_BIG_CLUB;
    }
}

/* A card's suit as the letter the rest of the game already spells it with: HEARTS HEAL,
   DIAMONDS ARM YOU, SPADES CLUBS HURT, "ENGAGED: 5H 7S 9D". A silhouette has to be learned and,
   at 8x8 in a 40x40 face, a club is not tellable from a spade; a letter is the same fact stated
   in the only alphabet the player is already reading. The 16x16 centre icon stays as the shape. */
char suit_letter(uint8_t card)
{
    return "HDSC"[card_suit(card)];
}

/* The letter, as a tile, in the **kind's colour**. The background has one palette, shared by every
   tile it draws, so a coloured letter is not a pen stroke: it is a tile. These four are the glyph
   set's own H, D, S, C - the shapes `check_art.py` compares with the Game Boy's glyphs - drawn red
   for a potion, gold for a weapon, ink for a spade and green for a club, which is what the rules
   say a suit is (`is_potion`, `is_weapon`, `is_monster`). The rank stays ink and the frame stays
   grey, so the colour on a face always means the kind and never decorates. */
uint8_t suit_letter_tile(uint8_t card)
{
    switch (card_suit(card)) {
        case SUIT_HEARTS:
            return TILE_LETTER_H;
        case SUIT_DIAMONDS:
            return TILE_LETTER_D;
        case SUIT_SPADES:
            return TILE_LETTER_S;
        default:
            return TILE_LETTER_C;
    }
}

uint8_t suit_tile(uint8_t card)
{
    switch (card_suit(card)) {
        case SUIT_HEARTS:
            return TILE_HEART;
        case SUIT_DIAMONDS:
            return TILE_DIAMOND;
        case SUIT_SPADES:
            return TILE_SPADE;
        default:
            return TILE_CLUB;
    }
}

/* Is this card of the room already engaged? The engagement list is the engine's, and a card
 * engaged stays in the room's slots, so the band has to mark it: the ring tile means hit. */
static uint8_t card_engaged(const game_state_t *g, uint8_t slot)
{
    uint8_t i;
    if (slot >= g->room_length) {
        return 0;
    }
    for (i = 0; i < g->engaged_count; i++) {
        if (is_same_card(g->engaged[i], g->room[slot])) {
            return 1;
        }
    }
    return 0;
}

/* A card, 5x5 tiles: a frame, its rank in the top left, its suit below it, the engaged mark in
   the middle, and what it is - a weapon, a potion, or the suit again for a monster, whose value is
   its rank and so needs no icon of its own.

   The rank and the suit are the whole of a card's rules: the engine reads a monster's value, a
   weapon's rank and a potion's suit from the same byte. So a card the player cannot read here is
   not a rules failure, it is this function's, and the suite reads the tiles back to catch it. */
static void draw_card(uint8_t slot, uint8_t card, uint8_t engaged)
{
    uint8_t x = (uint8_t)(slot * CARD_TILE_W);
    uint8_t y = CARD_BAND_ROW;
    uint8_t row;
    uint8_t base;
    char rank[4];
    sb_t sb;

    if (card == CARD_NONE) {
        /* the room has fewer cards than slots: empty dungeon, not a card face */
        fill_rect(x, y, CARD_TILE_W, CARD_TILE_H, TILE_SLOT);
        return;
    }
    fill_rect(x, y, CARD_TILE_W, CARD_TILE_H, TILE_BLANK);
    /* The frame: corners, the two sides, and the top and bottom middle. Corners and sides
       alone leave the rank row and the bottom row open in the middle, and a face with a
       hole in it reads as four brackets with a rank floating in the dungeon. */
    put(x, y, TILE_FRAME_TL);
    put((uint8_t)(x + 4u), y, TILE_FRAME_TR);
    put(x, (uint8_t)(y + 4u), TILE_FRAME_BL);
    put((uint8_t)(x + 4u), (uint8_t)(y + 4u), TILE_FRAME_BR);
    for (row = 1u; row < 4u; row++) {
        put((uint8_t)(x + row), y, TILE_FRAME_MT);
        put((uint8_t)(x + row), (uint8_t)(y + 4u), TILE_FRAME_MB);
        put(x, (uint8_t)(y + row), TILE_FRAME_ML);
        put((uint8_t)(x + 4u), (uint8_t)(y + row), TILE_FRAME_MR);
    }

    /* rank, left to right: "3", "10", "A" - a two digit rank takes the second tile too */
    sb_init(&sb, rank, sizeof(rank));
    card_rank_face(card, rank, sizeof(rank));
    for (row = 0u; rank[row] != 0 && row < 2u; row++) {
        put((uint8_t)(x + 1u + row), (uint8_t)(y + 1u), GLYPH(rank[row]));
    }
    /* The suit letter right behind the rank, so the row spells the card the way the legend does:
       "2H", "10S", "KC". A two digit rank takes the third cell, and the letter the fourth: the
       widest face on screen is "10S", three cells of the five. */
    put((uint8_t)(x + 1u + row), (uint8_t)(y + 1u), suit_letter_tile(card));
    /* The centre: 16x16, the kind of the card, in the two rows under the rank. */
    base = centre_tile(card);
    put((uint8_t)(x + 1u), (uint8_t)(y + 2u), base);
    put((uint8_t)(x + 2u), (uint8_t)(y + 2u), (uint8_t)(base + 1u));
    put((uint8_t)(x + 1u), (uint8_t)(y + 3u), (uint8_t)(base + 2u));
    put((uint8_t)(x + 2u), (uint8_t)(y + 3u), (uint8_t)(base + 3u));
    /* The engaged mark moves to the face's bottom right: the centre is the icon's cell,
       and a ring over the icon hides the shape that says what the card is. */
    if (engaged) {
        put((uint8_t)(x + 3u), (uint8_t)(y + 3u), TILE_MARK);
    }
}

/* The cursor: four sprites at the corners of the pointed card, positioned from the same
 * arithmetic that draws it, so pointing and drawing cannot disagree.
 *
 * Two hardware facts shape this. **The SAT's coordinates are hardware coordinates**: the visible
 * window starts at pixel (48,24) of the 256x192 framebuffer, so a sprite at X 48, Y 24 is at the
 * window's top-left, and every position here goes through SPR_X and SPR_Y. `sprites({op:'inspect'})`
 * reports the same numbers. And a slot is hidden by **Y = $E0**, below the 192 visible lines, not
 * by $D0: the renderer stops scanning slots the moment a Y byte is $D0, so a hidden slot in front
 * of a live one would hide the live one too. Four slots of 64, on two rows of 8-per-line - the
 * port spends 4 and 2. */
static void cursor_hide(void)
{
    staged_sat[0] = SPRITE_Y_HIDDEN;
    staged_sat[1] = SPRITE_Y_HIDDEN;
    staged_sat[2] = SPRITE_Y_HIDDEN;
    staged_sat[3] = SPRITE_Y_HIDDEN;
    sat_pending = 1;
}

/* The staged table is the VDP's table, byte for byte: the Y byte at [slot], the (X, tile) pair at
   [0x80 + slot*2] - the order and the strides of $3F00 and $3F80. Hiding is by Y; the X and tile of a
   hidden slot stay where they were, which is what makes "the box is hidden, its tiles are not" a state
   the gate can check. */
static void cursor_slot(uint8_t slot, uint8_t col, uint8_t row, uint8_t tile)
{
    staged_sat[slot] = SPR_Y(row);
    staged_sat[0x80u + (uint16_t)slot * 2u] = SPR_X(col);
    staged_sat[0x80u + (uint16_t)slot * 2u + 1u] = tile;
    sat_pending = 1;
}

static void draw_cursor(const game_state_t *g)
{
    uint8_t col;
    uint8_t row;
    if (g_screen != SCREEN_ROOM || cursor >= g->room_length) {
        cursor_hide();
        return;
    }
    col = (uint8_t)(cursor * CARD_TILE_W);
    row = CARD_BAND_ROW;
    cursor_slot(0u, col, row, TILE_CURSOR_TL);
    cursor_slot(1u, (uint8_t)(col + CARD_TILE_W - 1u), row, TILE_CURSOR_TR);
    cursor_slot(2u, col, (uint8_t)(row + CARD_TILE_H - 1u), TILE_CURSOR_BL);
    cursor_slot(3u, (uint8_t)(col + CARD_TILE_W - 1u), (uint8_t)(row + CARD_TILE_H - 1u),
                TILE_CURSOR_BR);
}

/* ── the screens ───────────────────────────────────────────────────────────────────── */

static void draw_help(void)
{
    draw_left(ROW_HELP, "B1 ENGAGE  B2 AVOID");
    draw_left((uint8_t)(ROW_HELP + 1u), "UP WEAPON START NEW");
}

static void draw_hud(const game_state_t *g)
{
    static char line[LINE_SIZE];
    static char name[6];
    sb_t sb;

    /* "HEALTH 20/20 DECK 40" is 20 columns: the widest line in the game, and exactly the screen. */
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "HEALTH ");
    sb_num(&sb, (int16_t)g->player.health);
    sb_ch(&sb, '/');
    sb_num(&sb, MAX_HEALTH);
    sb_str(&sb, " DECK ");
    sb_num(&sb, (int16_t)g->deck_length);
    draw_left(ROW_HEALTH, line);

    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "WEAPON ");
    card_face(g->player.weapon_card, name, sizeof(name));
    sb_str(&sb, name);
    sb_str(&sb, " TAKEN ");
    sb_num(&sb, (int16_t)g->player.attached_count);
    draw_left(ROW_WEAPON, line);

    draw_left(ROW_POTION, g->potion_used_this_room ? "POTION USED" : "POTION READY");
    /* the weapon's wear limit, as the number the player has to beat: a weapon fights only a
       monster weaker than the last monster attached to it */
    if (g->player.weapon_card != CARD_NONE && g->player.attached_count) {
        sb_init(&sb, line, sizeof(line));
        sb_str(&sb, "NEED <");
        sb_num(&sb, (int16_t)card_rank(g->player.attached[g->player.attached_count - 1u]));
        draw_right(ROW_POTION, line);
    }
    else {
        /* "ENGAGED 3/3" is the room's count: the same column also tells a player how close the
           room is to closing, which is the number that decides whether avoiding is possible. */
        draw_right(ROW_POTION, g->must_complete_room ? "MUST FIGHT" : "");
    }
}

/* The room's engagement list: the cards the player has already committed to. The rules keep them
 * because completing the room is what removes them, and 3 of them is the win. */
static void draw_engaged(const game_state_t *g)
{
    static char line[LINE_SIZE];
    static char name[6];
    sb_t sb;
    uint8_t i;

    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "ENGAGED:");
    for (i = 0; i < g->engaged_count; i++) {
        sb_ch(&sb, ' ');
        card_face(g->engaged[i], name, sizeof(name));
        sb_str(&sb, name);
    }
    if (!g->engaged_count) {
        sb_str(&sb, " NONE");
    }
    draw_left(ROW_ROOM, line);
}

static void paint_title(void)
{
    static char line[LINE_SIZE];
    sb_t sb;

    fill_all(TILE_WALL);
    fill_rect(0u, 4u, VIS_COLS, 10u, TILE_BLANK);
    draw_center(5u, "SCOUNDREL");
    draw_center(7u, "A CARD CRAWL");
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "SEED ");
    sb_uint(&sb, shown_seed);
    draw_center(9u, line);
    draw_center(12u, "HEARTS HEAL");
    draw_center(13u, "DIAMONDS ARM YOU");
    draw_center(14u, "SPADES CLUBS HURT");
    draw_center(16u, "PRESS START");
}

static void paint_room(const game_state_t *g)
{
    fill_all(TILE_WALL);
    fill_rect(0u, ROW_HEALTH, VIS_COLS, 3u, TILE_BLANK);
    fill_rect(0u, CARD_BAND_ROW, VIS_COLS, CARD_TILE_H, TILE_BLANK);
    /* the weapon-mode strip: the one line the UI owns, and the reason a player knows whether A
       means a fight with the weapon or bare-handed */
    fill_rect(0u, ROW_MODE, VIS_COLS, 1u, TILE_BLANK);
    if (weapon_mode) {
        draw_center(ROW_MODE, "FIGHT WITH WEAPON");
    }
    fill_rect(0u, ROW_ROOM, VIS_COLS, 1u, TILE_BLANK);
    fill_rect(0u, ROW_MESSAGE, VIS_COLS, 2u, TILE_BLANK);
    fill_rect(0u, ROW_HELP, VIS_COLS, 2u, TILE_BLANK);
    draw_hud(g);
    {
        uint8_t slot;
        for (slot = 0; slot < ROOM_SIZE; slot++) {
            draw_card(slot, slot < g->room_length ? g->room[slot] : CARD_NONE,
                      card_engaged(g, slot));
        }
    }
    draw_cursor(g);
    draw_engaged(g);
    draw_message();
    draw_help();
}

static void paint_over(const game_state_t *g)
{
    static char line[LINE_SIZE];
    sb_t sb;
    uint16_t left = 0;
    uint8_t i;

    fill_all(TILE_WALL);
    /* Rows 3 to 16: the panel's own ground, and the two help rows the room drew. A screen that
       blanks less than it owns keeps the room's rows - the engagement list, the help, the last
       message - under the panel that says the run is over, on a screen that will never repaint,
       because the run is over. */
    fill_rect(0u, 3u, VIS_COLS, 14u, TILE_BLANK);
    draw_center(4u, g_result == GAME_WON ? "YOU ESCAPED" : "YOU WERE SLAIN");
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "SCORE ");
    sb_num(&sb, g->score);
    draw_center(7u, line);
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "HEALTH LEFT ");
    sb_num(&sb, (int16_t)g->player.health);
    draw_center(8u, line);
    for (i = 0; i < g->deck_length; i++) {
        if (is_monster(g->deck[i])) {
            left += card_value(g->deck[i]);
        }
    }
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "MONSTERS LEFT ");
    sb_num(&sb, (int16_t)left);
    draw_center(9u, line);
    sb_init(&sb, line, sizeof(line));
    sb_str(&sb, "SEED ");
    sb_uint(&sb, shown_seed);
    draw_center(11u, line);
    draw_center(16u, "PRESS START");
    /* The last message, on the two rows the room uses for it: the card that ended the run is the
       thing a player looks for on this screen, and it is the one line the panel does not say in its
       own words. The message rows sit inside the blanked block above, so what is painted here is
       the whole of what the row holds. */
    draw_message();
}

/* ── the diff that decides whether a frame paints ──────────────────────────────────── */

/* The frame's view, compared with the last one painted: 1 when something the screens show is
 * different, 0 when the state and the message are as they were. Every field the screens read is
 * in the snapshot, and the message is text the HUD does not otherwise carry, so it is compared
 * too - a new message has to repaint the message rows. */
/* The frame's view, compared with the last one painted.

   `now` is a file-scope static, not a local array. On this target that is not a style choice:
   SDCC's sm83 gives a local array an overlay/stack frame, and the frame the diff wrote is the
   frame the screens keep - `have_snapshot` came back 0 on every frame, `paints` advanced with
   `frames` on an idle title screen, and a full repaint cost the loop about five emulated frames.
   The host suite cannot see the difference, because a host's stack frame is not anybody else's
   memory. The layout probe is what measured it: `why` said "no snapshot" with `first_arg` 0, which
   is the shape of a flag that is set and then overwritten in the same call. */
static uint8_t view_changed(const game_state_t *g)
{
    static uint8_t now[SNAP_SIZE];
    uint8_t moved = 0;
    uint8_t i;

    /* Reported to the probe, and the answer to "why is this screen repainting itself". */
    paint_why = 0;
    paint_why_index = 0;

    now[0] = (uint8_t)g_screen;
    now[1] = g->player.health;
    now[2] = g->player.weapon_card;
    now[3] = g->player.attached_count;
    now[4] = g->room_length;
    now[5] = g->deck_length;
    now[6] = (uint8_t)g->status;
    now[7] = g->must_complete_room;
    now[8] = g->potion_used_this_room;
    now[9] = g->engaged_count;
    now[10] = cursor;
    now[11] = (uint8_t)g->score;
    now[12] = (uint8_t)(g->score >> 8);
    for (i = 0; i < ROOM_SIZE; i++) {
        now[13u + i] = g->room[i];
    }
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        now[17u + i] = g->engaged[i];
    }
    now[20] = weapon_mode;
    if (!have_snapshot) {
        moved = 1;
        paint_why = 1;
    }
    else {
        for (i = 0; i < SNAP_SIZE; i++) {
            if (snapshot[i] != now[i]) {
                moved = 1;
                if (!paint_why) {
                    paint_why = 2;
                    paint_why_index = i;
                }
            }
        }
        for (i = 0; i < MESSAGE_SIZE; i++) {
            if (snap_message[i] != message[i]) {
                moved = 1;
                if (!paint_why) {
                    paint_why = 3;
                    paint_why_index = i;
                }
            }
        }
    }
    for (i = 0; i < SNAP_SIZE; i++) {
        snapshot[i] = now[i];
    }
    for (i = 0; i < MESSAGE_SIZE; i++) {
        snap_message[i] = message[i];
    }
    have_snapshot = 1;
    return moved;
}

/* ── the public surface ────────────────────────────────────────────────────────────── */

/* Once at boot: blank the map, park every sprite slot, put the tile bank in the VDP and the
   palette in CRAM - with the display off, which is the caller's job to leave it. The bank is 8 KB
   (256 tiles of 32 bytes), the palette 64, and together they are the only transfers of their size
   the port makes, and none of them is inside a frame. */
void screen_init(const uint8_t *tile_data, uint16_t tile_count, const uint8_t *palette)
{
    uint8_t i;
    uint16_t j; /* 256 bytes: a uint8_t bound would wrap and never leave the loop */
    fill_all(TILE_BLANK);
    /* Every byte zeroed, then every slot parked below the visible lines. Not with $D0, which the
       renderer reads as "stop scanning slots here": a parked slot in front of a live one would hide
       the live one. The Y bytes are the staged table's first 64 (gg_hardware.h); zeroing the (X, tile)
       pairs is what makes "every slot parked, no tile at the origin" one measurable state. */
    for (j = 0u; j < SAT_SIZE; j++) {
        staged_sat[j] = 0u;
    }
    for (i = 0; i < SPRITE_SLOTS; i++) {
        staged_sat[i] = SPRITE_Y_HIDDEN;
    }
    /* The whole table goes out once, here, with the display off: it is the transfer that parks all 64
       slots, and after it a frame has only to refresh the four the port draws. Doing it at boot is
       what buys the frame's blanking - 180 writes a frame, which is most of a name-table row. */
    vdp_upload_sat(staged_sat);
    clear_rows_dirty();
    map_bytes = 0;
    /* The counters start at the boot, so the whole table's 192 writes are not booked as a frame's:
       the boot's cost is measured in the frames it takes, which is what the gate quotes. */
    sat_flushes = 0;
    sat_bytes = 0;
    sat_pending = 0;
    widest_line = 0;
    line_overflow = 0;
    map_dirty = 0;
    have_snapshot = 0;
    cursor = 0;
    weapon_mode = 0;
    message[0] = 0;
    snap_message[0] = 0;
    tile_bytes = 0;
    palette_bytes = 0;
    if (tile_data && tile_count) {
        /* One page of 256 bytes - 8 tiles - per transfer. A single 8 KB copy through a generic
           pointer is the shape the SDCC byte-copy traps live in, and 256 bytes is the granularity
           a VDP transfer is naturally written in: 32 calls, each setting the address once and
           writing a page. */
        uint16_t at;
        for (at = 0u; at + TILES_PER_TRANSFER <= tile_count; at += TILES_PER_TRANSFER) {
            vdp_write_tiles((uint16_t)(at / TILE_BYTES), &tile_data[at], TILES_PER_TRANSFER);
        }
        if (at < tile_count) {
            vdp_write_tiles((uint16_t)(at / TILE_BYTES), &tile_data[at],
                            (uint16_t)(tile_count - at));
        }
        tile_bytes = tile_count;
    }
    if (palette) {
        vdp_load_palette(palette);
        palette_bytes = CRAM_BYTES;
    }
}

screen_t screen_current(void) { return g_screen; }
uint8_t screen_result(void) { return g_result; }
uint8_t screen_room_cursor(void) { return cursor; }
void screen_room_cursor_set(uint8_t slot) { cursor = slot; }
void screen_weapon_mode(uint8_t on) { weapon_mode = on; }
uint8_t screen_weapon_mode_on(void) { return weapon_mode; }
/* The rows the staged map still owes VRAM: a screen paints 18 rows and the flush pays one a frame,
   so this is the number that says whether a painted screen has reached the display. It is the one
   count that answers the question the end screen asks. That screen never repaints - the run is over,
   the view stops changing - so the frames that finish its 18 rows are the idle ones, and "idle
   frames paint nothing" and "the last screen is whole" are the same rule read from two sides.
   Measured on the cartridge after a scripted run: 18 frames of debt, then 0 rows owed, the map in
   VRAM equal to the staged map, `paints` unmoved over the 400 frames after it. */
uint8_t screen_rows_dirty(void)
{
    uint8_t row;
    uint8_t owed = 0u;
    for (row = 0u; row < VIS_ROWS; row++) {
        if (row_dirty[row]) {
            owed++;
        }
    }
    return owed;
}

uint16_t screen_map_bytes(void) { return map_bytes; }
uint16_t screen_sat_flushes(void) { return sat_flushes; }
uint8_t screen_sat_dirty(void) { return sat_pending; }
uint16_t screen_sat_bytes(void) { return sat_bytes; }
uint16_t screen_tile_bytes(void) { return tile_bytes; }
uint16_t screen_palette_bytes(void) { return palette_bytes; }
uint8_t screen_widest(void) { return widest_line; }
uint8_t screen_line_overflow(void) { return line_overflow; }
const uint8_t *screen_map(void) { return screen_map_cells; }
const uint8_t *screen_sat(void) { return staged_sat; }

void screen_show(screen_t which, const game_state_t *state, uint32_t seed)
{
    shown_seed = seed;
    g_screen = which;
    if (which == SCREEN_GAME_OVER) {
        g_result = game_status(state) == GAME_WON ? GAME_WON : GAME_LOST;
    }
    /* The cursor is the room's, and `draw_cursor` is the only code that writes the four corner
       sprites. A screen that never calls it leaves the room's box in the staged table, and the frame
       DMAs that table every frame, so the box keeps drawing - over the new screen, forever, because
       nothing else writes those bytes. Measured on the cartridge, the four brackets sat on top of
       the game-over panel, at the card band, on the one screen that never repaints. The guard inside
       `draw_cursor` hides them on any screen that is not the room, so the box is drawn here, at the
       screen change: every screen says where its cursor is, including the ones with none. */
    draw_cursor(state);
    /* The map is dirty from here, not from inside the paint functions: a screen that painted and
       forgot to say so is a blank display with nothing to read. */
    clear_rows_dirty();
    map_dirty = 1;
    if (which == SCREEN_ROOM) {
        cursor = 0;
        paint_room(state);
    }
    else if (which == SCREEN_GAME_OVER) {
        paint_over(state);
    }
    else {
        paint_title();
    }
}

uint8_t screen_redraw(const game_state_t *state, uint8_t first)
{
    paint_first = first;
    if (first) {
        have_snapshot = 0;
    }
    /* first: force the paint, and take the snapshot the next frame diffs against. */
    if (!view_changed(state)) {
        idle_frames++;
        publish_view();
        return 0;
    }
    paints++;
    clear_rows_dirty();
    map_dirty = 1;
    if (g_screen == SCREEN_ROOM) {
        paint_room(state);
    }
    else if (g_screen == SCREEN_GAME_OVER) {
        paint_over(state);
    }
    else {
        paint_title();
    }
    publish_view();
    return 1;
}

/* Publish the staged frame. The frame boundary is here - `wait_vblank()` - and everything after it
   is the update, which is the part the probe measures.
 *
   The Game Gear has no window in which a VRAM write is honoured, in the way the Game Boy has one:
   a data-port write lands at the address the control port was set to, and the VDP services the bus
   while it draws. So there is nothing to re-queue, and no "dropped byte" mechanism here - what an
   update that runs past the blanking costs is **tearing**, the beam overtaking the writes and
   drawing a screen that is new at the top and old at the bottom, for one frame. That is measurable,
   and it is measured: the scanline the flush entered on and the scanline the last byte left on, and
   a counter of the frames whose last byte left the blanking (`flush_outside`, the beam back in the
   picture at line < 192). A counter that grows is a screen that shimmers, and the gate is what says
   whether the budget fits the blanking - not this comment. The first budget, the whole 18-row
   screen, did not: the probe read the flush entering at line 224 and the last byte leaving at line
   **96**, in the picture, so every screen change tore. The budget lives in screen.h and is measured.
 *
   The sprite table goes first, and only when the staged table has bytes the VDP does not: the four
   live slots, 12 writes, where the whole table is 192 and an idle frame's nothing at all. The cursor
   is the thing that has to be in the right place when the frame is shown, and the other 60 slots
   have been parked since `screen_init` uploaded the whole table with the display off. The measured
   cost of the upload - the two address sets and the runs, 18 writes - is 14 scanlines, 193 to 207,
   so the frame pays it when there is a cursor to move and not when there is not. The name-table rows
   go second because they are the ones the port can defer, and a row left unsent stays on the dirty
   list. */
void screen_flush(void)
{
    uint8_t row;
    uint8_t sent = 0;
#ifdef __SDCC
    uint8_t entry;
    uint8_t sat_line;
    uint8_t l0;
    uint8_t l1;
#endif

#ifdef __SDCC
    entry = wait_vblank();
    sat_line = gg_scanline();
#else
    (void)wait_vblank();
#endif
    if (sat_pending) {
        vdp_upload_sat_slots(staged_sat, 0u, CURSOR_SPRITES);
        sat_flushes++;
        sat_bytes += SAT_WRITES_LIVE;
        sat_pending = 0;
    }
#ifdef __SDCC
    l0 = gg_scanline();
#endif
    for (row = first_dirty; row < VIS_ROWS && sent < ROWS_PER_FLUSH; row++) {
        if (row_dirty[row]) {
            /* A row of the name table is 64 contiguous bytes at VROW(row) * 64: the stride is the
               name table's 32 columns, two bytes a cell, and the visible rows are name-table rows
               3..20. One address set and 64 writes. */
            vdp_write_map_row(VROW(row), &screen_map_cells[(uint16_t)VROW(row) * 64u]);
            row_dirty[row] = 0;
            sent++;
        }
    }
    map_bytes = (uint16_t)(sent * 64u);
    if (sent) {
        first_dirty = (uint8_t)(row > first_dirty ? row : VIS_ROWS);
    }
#ifdef __SDCC
    l1 = gg_scanline();
#endif
    map_dirty = 0;
    for (row = 0; row < VIS_ROWS; row++) {
        if (row_dirty[row]) {
            map_dirty = 1;
            break;
        }
    }
#ifdef __SDCC
    /* The drawing's counters, published to the layout probe (gg_layout.h) every frame. The cartridge
       build only: a host build has no $D100 to write to, and the suite reads the counters from the
       accessors above. The SAT count is the frame-rate proof - one per frame is a loop that keeps
       time - the flush's byte count over an idle stretch says whether the screens are repainting a
       screen that has not changed, and the scanline pair says whether the update finished before
       the beam came back. */
    {
        layout_probe_t *p = (layout_probe_t *)(uint16_t)PROBE_RAM;
        p->sat_flushes = sat_flushes;
        p->sat_dirty = sat_pending; /* the page's name is the gate's; the static's is unique */
        p->sat_bytes = sat_bytes;
        p->map_flush_bytes = map_bytes;
        p->widest = widest_line;
        p->first_arg = paint_first;
        p->vblank_line = entry;
        p->sat_entry_line = sat_line;
        p->flush_entry_line = l0;
        p->rows_sent = sent;
        p->rows_dirty = screen_rows_dirty();
        if (sent) {
            p->map_start_line = l0;
            p->map_end_line = l1;
            /* Lines 192..261 are the blanking. A last byte written on a line below 192 is the beam
               back in the picture, overtaking the writes: the frame is torn, and this is the only
               count that says so. */
            if (l1 < VISIBLE_LINES) {
                p->flush_outside = (uint16_t)(p->flush_outside + 1u);
            }
        }
        /* Rows the budget left on the list: a deferral, not a loss - the next frame sends them.
           A number that keeps growing is a flush that does not fit, which is the failure mode the
           row budget exists to bound. */
        if (map_dirty) {
            p->map_dropped = (uint16_t)(p->map_dropped + 1u);
        }
    }
#endif
}

const char *screen_line_text(uint8_t row)
{
    uint8_t col;
    for (col = 0; col < VIS_COLS; col++) {
        uint8_t tile = screen_map_cells[(uint16_t)VROW(row) * 64u + (uint16_t)VCOL(col) * 2u];
        line_buf[col] = (tile >= GLYPH_BASE && tile < (uint8_t)(GLYPH_BASE + 96u))
                            ? (char)(tile - GLYPH_BASE + 32u)
                            : '.';
    }
    line_buf[VIS_COLS] = 0;
    return line_buf;
}

/* The staged cell's tile, in **visible** coordinates, for the suite and the probe. The staged map
   is two bytes a cell in the name table's layout, which is not the shape a test wants: this is the
   one place that translates, so a test that asserts a face asserts a tile number, not a byte
   offset. */
uint8_t screen_map_tile(uint8_t row, uint8_t col)
{
    if (row >= VIS_ROWS || col >= VIS_COLS) {
        return 0u;
    }
    return screen_map_cells[(uint16_t)VROW(row) * 64u + (uint16_t)VCOL(col) * 2u];
}

uint8_t screen_sat_y(uint8_t slot)
{
    if (slot >= SPRITE_SLOTS) {
        return 0u;
    }
    return staged_sat[slot];
}

uint8_t screen_sat_x(uint8_t slot)
{
    if (slot >= SPRITE_SLOTS) {
        return 0u;
    }
    return staged_sat[0x80u + (uint16_t)slot * 2u];
}

uint8_t screen_sat_tile(uint8_t slot)
{
    if (slot >= SPRITE_SLOTS) {
        return 0u;
    }
    return staged_sat[0x80u + (uint16_t)slot * 2u + 1u];
}
