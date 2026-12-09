/* screen.c - the Game Boy screens: draw what the state says, keep no rule of your own.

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

#include "src/ui/gb/gb_layout.h"
#include "src/ui/gb/screen.h"

#include "assets/art.h"
#include "src/game/cards.h"
#include "src/game/deck.h"
#include "src/ui/gb/gb_shim.h"

#define MAP_SIZE (GB_MAP_COLS * GB_MAP_ROWS)
#define OAM_SIZE 160u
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


/* The BG's tile map: 32x32 entries, of which the visible corner is 20x18. Only rows 0..17 of
 * columns 0..19 are ever uploaded, so the unused entries cost RAM and no bandwidth. */
/* The staged map, pinned: gb_layout.h owns the WRAM contract, and an array this big left to
   the linker is what lands on the state.

   It has **external linkage on purpose**. SDCC honours its placement annotation on an object with
   external linkage and silently ignores it on a `static` one: the array goes into the module's
   .bss, the annotation does nothing, and the address the layout names is handed to whatever else
   the linker likes - which for this array was the page the game state is pinned on, so the map
   wrote its tile numbers over the player's health. The build is clean, the screens render, and the
   state is garbage. `screen_map_tiles` is therefore a global, named for its owner, exactly as
   `game` (ui.c) and `shadow_oam` (gb_runtime.c) are; the emulator check reads the tile numbers at
   MAP_RAM to prove the pin took. */
/* Annotated here and on screen.h's `extern`, with the same address and the same size on both - the
   `shadow_oam` pattern, and the pair SDCC checks. Two of the shapes that build cleanly are not this
   one: an annotation on a `static` does nothing, and an annotation on the definition with an
   unsized `extern` is a mismatch the compiler does catch. gb_layout.h records what the first cost. */
GB_AT(MAP_RAM) uint8_t screen_map_tiles[MAP_SIZE];
_Static_assert(MAP_SIZE == MAP_RAM_BYTES, "screen.c's map is the size the layout reserves");
/* The frame's sprite bytes, and the OAM DMA's source page in the same object.
   The DMA latches only the **page** of its source, so this array is pinned page-aligned at
   OAM_SRC_RAM, and `ui_oam_dma_flush()` DMAs straight out of it. That is not a micro-optimisation:
   a separate staging buffer costs a 160-byte copy through a generic pointer, and that copy costs
   more than the whole blanking window, which is the only window in which a write to VRAM, or an
   OAM DMA, is honoured. A `static` array cannot carry the placement (the annotation is ignored on
   a static), so it has external linkage, the `extern` in screen.h repeats the address and the size,
   and the probe reports the address the code uses. */
GB_AT(OAM_SRC_RAM) uint8_t staged_oam[OAM_SIZE];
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
static uint16_t oam_flushes;
static uint16_t tile_bytes;
static uint8_t paint_why;       /* why the last frame repainted; see the probe's `why` */
static uint8_t paint_why_index; /* which byte moved, for reasons 2 and 3 */
static uint8_t paint_first;     /* the `first` argument the last frame passed in */
static uint16_t paints;        /* frames that repainted the screen */
static uint16_t idle_frames;    /* frames the view diff found nothing to paint */
static uint8_t widest_line;     /* the widest line the screens drew, in columns */
static uint8_t line_overflow;   /* lines that asked for more columns than the screen has */

/* a snapshot of every field the screens show: if none of them moved, the frame paints nothing */
static uint8_t row_dirty[GB_ROWS];       /* which visible rows the last paint touched */
/* The lowest row the flush's scan has to look at. The scan happens inside the blanking window, so
   walking 18 flags to find a row at 16 is cycles taken off the bytes that can be sent; every place
   that marks a row lowers this, and the flush raises it past the rows it has sent. */
static uint8_t first_dirty;
static uint8_t snapshot[SNAP_SIZE];
static char snap_message[MESSAGE_SIZE];
/* `volatile` to keep this observable. The flag is set at the end of the view diff and read at the
   start of the next frame, and on the cartridge it read 0 every time - `paints` climbed with
   `frames` on a title screen nothing had changed, and the probe's `why` said "no snapshot" with the
   caller's `first` argument 0. The cause was the DMA source page, not the compiler (OAM_SRC_RAM,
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
    for (i = 0; i < GB_ROWS; i++) {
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
_Static_assert(GB_ROWS <= sizeof(((layout_probe_t *)0)->row_dirty), "the dirty row list fits the probe");

/* ── the staged map ────────────────────────────────────────────────────────────────── */

static void mark_dirty_row(uint8_t row)
{
    row_dirty[row] = 1;
    if (row < first_dirty) {
        first_dirty = row;
    }
}

static void put(uint8_t x, uint8_t y, uint8_t tile)
{
    if (x < GB_MAP_COLS && y < GB_MAP_ROWS) {
        screen_map_tiles[(uint16_t)y * GB_MAP_COLS + x] = tile;
        if (y < GB_ROWS) {
            mark_dirty_row(y); /* only the visible corner is ever uploaded */
        }
    }
}

static void clear_rows_dirty(void)
{
    uint8_t row;
    for (row = 0; row < GB_ROWS; row++) {
        row_dirty[row] = 0;
    }
    first_dirty = 0;
}

static void fill_all(uint8_t tile)
{
    uint16_t i;
    for (i = 0; i < MAP_SIZE; i++) {
        screen_map_tiles[i] = tile;
    }
    /* Every visible row changed, so every visible row goes up: fill_all writes the map directly,
       bypassing put(), and a row that is painted but not marked dirty is a row the player never
       sees. */
    for (i = 0; i < GB_ROWS; i++) {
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
    for (i = 0; i < n && (uint8_t)(x0 + i) < GB_COLS; i++) {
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
    draw_line(y, s, n < GB_COLS ? (uint8_t)(GB_COLS - n) : 0u);
}

static void draw_center(uint8_t y, const char *s)
{
    uint8_t n = str_len(s);
    draw_line(y, s, n < GB_COLS ? (uint8_t)((GB_COLS - n) / 2u) : 0u);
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
   halves: the seed prints unsigned over the full width, and the score keeps its `-`.

   The Game Gear's screens had the same defect and were fixed first; this is that fix, the same
   spelling, so the two handhelds say the same number for the same run. */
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

/* A card as the player reads it: "10S", "2H", "--" for nothing. The suit letter is the SNES
 * port's, and the rank is a number up to 14 there too: both ports name a card the same way, so
 * a message read on one machine means the same card on the other. */
/* A card's rank as a face spells it: A, 2..10, J, Q, K. The text lines use the numeric label
   below, which is the wording the SNES HUD uses; a card face is read at a glance, so it spells
   the court cards. */
static void rank_label(uint8_t card, char *out, uint8_t cap)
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

static void card_label(uint8_t card, char *out, uint8_t cap)
{
    sb_t sb;
    sb_init(&sb, out, cap);
    if (card == CARD_NONE) {
        sb_str(&sb, "--");
        return;
    }
    sb_num(&sb, (int16_t)card_rank(card));
    sb_ch(&sb, "HDSC"[card_suit(card)]);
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
        fill_rect(0u, ROW_MESSAGE, GB_COLS, 2u, TILE_BLANK);
        return;
    }
    /* the first line: as much as fits, ending at the last space before the edge */
    break_at = 0;
    last = 0;
    for (i = 0; i < GB_COLS && message[i] != 0; i++) {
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
        fill_rect(0u, (uint8_t)(ROW_MESSAGE + 1u), GB_COLS, 1u, TILE_BLANK);
        return;
    }
    copy_text(tail, LINE_SIZE, &message[i]);
    taken = str_len(&message[i]);
    if (taken > GB_COLS) {
        tail[GB_COLS - 1u] = '+';
        tail[GB_COLS] = 0;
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
    rank_label(card, rank, sizeof(rank));
    for (row = 0u; rank[row] != 0 && row < 2u; row++) {
        put((uint8_t)(x + 1u + row), (uint8_t)(y + 1u), GLYPH(rank[row]));
    }
    /* The suit letter right behind the rank, so the row spells the card the way the legend does:
       "2H", "10S", "KC". A two digit rank takes the third cell, and the letter the fourth: the
       widest face on screen is "10S", three cells of the five. */
    put((uint8_t)(x + 1u + row), (uint8_t)(y + 1u), GLYPH(suit_letter(card)));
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
 * arithmetic that draws it, so pointing and drawing cannot disagree. X = 0 hides a sprite (X = 8
 * is the left edge), Y = 0 hides (Y = 16 is the top edge). */
static void draw_cursor(const game_state_t *g)
{
    uint8_t px, py;
    if (g_screen != SCREEN_ROOM || cursor >= g->room_length) {
        staged_oam[0] = 0;
        staged_oam[4] = 0;
        staged_oam[8] = 0;
        staged_oam[12] = 0;
        return;
    }
    px = (uint8_t)(cursor * CARD_TILE_W * 8u);
    py = (uint8_t)(CARD_BAND_ROW * 8u);
    staged_oam[0] = (uint8_t)(py + 16u);
    staged_oam[1] = (uint8_t)(px + 8u);
    staged_oam[2] = TILE_CURSOR_TL;
    staged_oam[4] = (uint8_t)(py + 16u);
    staged_oam[5] = (uint8_t)(px + 8u + (CARD_TILE_W - 1u) * 8u);
    staged_oam[6] = TILE_CURSOR_TR;
    staged_oam[8] = (uint8_t)(py + 16u + (CARD_TILE_H - 1u) * 8u);
    staged_oam[9] = (uint8_t)(px + 8u);
    staged_oam[10] = TILE_CURSOR_BL;
    staged_oam[12] = (uint8_t)(py + 16u + (CARD_TILE_H - 1u) * 8u);
    staged_oam[13] = (uint8_t)(px + 8u + (CARD_TILE_W - 1u) * 8u);
    staged_oam[14] = TILE_CURSOR_BR;
}

/* ── the screens ───────────────────────────────────────────────────────────────────── */

static void draw_help(void)
{
    draw_left(ROW_HELP, "A ENGAGE  B AVOID");
    draw_left((uint8_t)(ROW_HELP + 1u), "SEL WEAPON START NEW");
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
    card_label(g->player.weapon_card, name, sizeof(name));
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
        card_label(g->engaged[i], name, sizeof(name));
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
    fill_rect(0u, 4u, GB_COLS, 10u, TILE_BLANK);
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
    fill_rect(0u, ROW_HEALTH, GB_COLS, 3u, TILE_BLANK);
    fill_rect(0u, CARD_BAND_ROW, GB_COLS, CARD_TILE_H, TILE_BLANK);
    /* the weapon-mode strip: the one line the UI owns, and the reason a player knows whether A
       means a fight with the weapon or bare-handed */
    fill_rect(0u, ROW_MODE, GB_COLS, 1u, TILE_BLANK);
    if (weapon_mode) {
        draw_center(ROW_MODE, "FIGHT WITH WEAPON");
    }
    fill_rect(0u, ROW_ROOM, GB_COLS, 1u, TILE_BLANK);
    fill_rect(0u, ROW_MESSAGE, GB_COLS, 2u, TILE_BLANK);
    fill_rect(0u, ROW_HELP, GB_COLS, 2u, TILE_BLANK);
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
    fill_rect(0u, 3u, GB_COLS, 14u, TILE_BLANK);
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

void screen_init(const uint8_t *tile_data, uint16_t tile_count)
{
    uint8_t i;
    fill_all(TILE_BLANK);
    for (i = 0; i < OAM_SIZE; i++) {
        staged_oam[i] = 0;
    }
    clear_rows_dirty();
    map_bytes = 0;
    oam_flushes = 0;
    widest_line = 0;
    line_overflow = 0;
    map_dirty = 0;
    have_snapshot = 0;
    cursor = 0;
    weapon_mode = 0;
    message[0] = 0;
    snap_message[0] = 0;
    /* The pool is 4 KB, uploaded once with the LCD off. It is the only transfer of its size the
       port makes, and it is not inside a frame. */
    tile_bytes = 0;
    if (tile_data && tile_count) {
        /* One page (256 bytes, 16 tiles) per transfer. A single 4 KB copy through a generic
           pointer is what the platform's byte-copy traps live in - SDCC sm83 miscompiles a
           long write through a pointer into VRAM, and 256 bytes is the granularity the
           hardware itself uses (OAM DMA is one page). The page loop is also what a vblank
           mid-frame tile update would use, so the boot path exercises the shape the frame
           path needs. */
        uint16_t at;
        for (at = 0u; at + TILES_PER_TRANSFER <= tile_count; at += TILES_PER_TRANSFER) {
            vram_write_tiles((uint16_t)(at / 16u), &tile_data[at], TILES_PER_TRANSFER);
        }
        if (at < tile_count) {
            vram_write_tiles((uint16_t)(at / 16u), &tile_data[at], (uint16_t)(tile_count - at));
        }
        tile_bytes = tile_count;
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
    for (row = 0u; row < GB_ROWS; row++) {
        if (row_dirty[row]) {
            owed++;
        }
    }
    return owed;
}

uint16_t screen_map_bytes(void) { return map_bytes; }
uint16_t screen_oam_flushes(void) { return oam_flushes; }
uint16_t screen_tile_bytes(void) { return tile_bytes; }
uint8_t screen_widest(void) { return widest_line; }
uint8_t screen_line_overflow(void) { return line_overflow; }
const uint8_t *screen_map(void) { return screen_map_tiles; }
const uint8_t *screen_oam(void) { return staged_oam; }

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

void screen_flush(void)
{
    uint8_t row;
    uint8_t sent = 0;
#ifdef __SDCC
    uint8_t ly0;
    uint8_t ly1;
    uint8_t mode1;
    uint8_t rows_seen;
    uint8_t row_ly[8];
    uint8_t first_row;
    uint8_t last_row;
    static uint8_t strikes;
#endif

#ifdef __SDCC
    rows_seen = 0;
#endif
    wait_vblank();
    /* The sprite DMA goes first inside the window, ahead of the map: it is 646 cycles, it needs OAM
       to be free (vblank and hblank only), and a DMA that lands in mode 2 or 3 is discarded -
       measured at LY 0, mode 3, on every frame, when it ran after a map upload that had used up the
       window. It needs no re-queue: the frame DMAs the staged sprite table every frame, so the same
       bytes are offered again on the next one, and the sprite table lags a frame rather than
       drifting. `dma_illegal` counts the frames where it lands in mode 2 or 3. */
    ui_oam_dma_flush();
    oam_flushes++;
    /* The visible corner of the map, one row per transfer, inside vblank, and at most
       ROWS_PER_FLUSH of them: the rest go in the next frames. A row of the map is a 20 byte copy
       from row * 32, because the map's stride is 32 columns. */
    /* "Inside vblank" is the part that has to be measured, not assumed: `wait_vblank()` arrives at
       LY 144, the OAM DMA above spends 646 cycles of the window and halts the CPU for about 570 of
       them, and every map byte written after LY wraps to 0 is dropped by the PPU. So ROWS_PER_FLUSH
       is a timing budget, and the LY pair below is its proof: an overrun is missing letters, in a
       build that is clean, `verified:true`, and whose WRAM map mirror reads back perfectly. */
#ifdef __SDCC
    {
        layout_probe_t *pp = (layout_probe_t *)(uint16_t)PROBE_RAM;
        ly0 = gb_scanline();
        pp->flush_entry_ly = ly0;
        first_row = 0u;
        last_row = 0u;
    }
#endif
    for (row = first_dirty; row < GB_ROWS && sent < ROWS_PER_FLUSH; row++) {
        if (row_dirty[row]) {
#ifdef __SDCC
            if (rows_seen < 8u) {
                row_ly[rows_seen] = gb_scanline();
            }
            if (!rows_seen) {
                first_row = row;
            }
            last_row = row;
            rows_seen++;
#endif
            vram_write_map_row(row, &screen_map_tiles[(uint16_t)row * GB_MAP_COLS]);
            row_dirty[row] = 0;
            sent++;
        }
    }
    map_bytes = (uint16_t)(sent * GB_COLS);
    if (sent) {
        first_dirty = (uint8_t)(row > first_dirty ? row : GB_ROWS);
    }
#ifdef __SDCC
    ly1 = gb_scanline();
    mode1 = gb_ppu_mode();
#endif
    map_dirty = 0;
    for (row = first_dirty; row < GB_ROWS; row++) {
        if (row_dirty[row]) {
            map_dirty = 1;
            break;
        }
    }
#ifdef __SDCC
    /* The drawing counters, published to the layout probe (gb_layout.h) every frame. The cartridge
       build only: a host build has no $D100 to write to, and the host suite reads the counters from
       the accessors above. The DMA count is the frame-rate proof - one per frame is a frame loop
       that keeps time, thousands is one that does not - and the flush byte count over an idle
       stretch says whether the screens are repainting a screen that has not changed. */
    {
        layout_probe_t *p = (layout_probe_t *)(uint16_t)PROBE_RAM;
        p->oam_flushes = oam_flushes;
        p->map_flush_bytes = map_bytes;
        p->widest = widest_line;
        p->first_arg = paint_first;
        if (sent) {
            p->map_start_ly = ly0;
            p->map_end_ly = ly1;
            p->map_end_mode = mode1;
            /* Mode 2 (finding pixels) and 3 (transferring them) are the PPU's own VRAM reads. A
               write it reaches there is ignored, so a frame that ends here drew the screen with
               holes in it - and no other check in the build can tell. */
            for (row = 0; row < 8u; row++) {
                p->row_ly[row] = row_ly[row];
            }
            if (mode1 < 2u) {
                /* The window caught the whole upload: stop counting against the retry limit. */
                strikes = 0;
            }
            if (mode1 >= 2u) {
                p->map_dropped = (uint16_t)(p->map_dropped + 1u);
                /* The bytes this frame's rows carried are gone: the PPU was reading VRAM, and a
                   write that lands in mode 2 (finding pixels) or 3 (transferring them) is
                   discarded. Re-queue the rows. Without this the screens believe they painted - a
                   row's dirty flag is cleared when it is sent - and the discarded cells sit on the
                   screen for the rest of the game: measured, 15 cells of the title screen, letters
                   out of "SCOUNDREL", stable forever, because nothing marks them as needing to be
                   sent again. A row sent twice costs 20 bytes; a letter lost costs the game. */
                /* The retry is bounded, and that matters: a budget that does not fit would
                   otherwise re-queue forever - measured at 400 dropped and 800 re-queued frames in
                   a 400 frame idle stretch, the frame painting, losing the bytes and painting
                   again, for as long as the game ran. Four attempts, then the rows are left as
                   sent: the screen keeps a hole, `map_dropped` says so, and the frame loop goes
                   back to drawing the state instead of chasing a window it cannot fit. */
                if (strikes < 4u) {
                    for (row = first_row; row <= last_row; row++) {
                        mark_dirty_row(row);
                    }
                    strikes++;
                    p->map_requeued = (uint16_t)(p->map_requeued + (uint16_t)(last_row - first_row + 1u));
                    map_dirty = 1;
                }
            }
        }
    }
#endif
}

const char *screen_line_text(uint8_t row)
{
    uint8_t col;
    for (col = 0; col < GB_COLS; col++) {
        uint8_t tile = screen_map_tiles[(uint16_t)row * GB_MAP_COLS + col];
        line_buf[col] = (tile >= GLYPH_BASE && tile < (uint8_t)(GLYPH_BASE + 96u))
                            ? (char)(tile - GLYPH_BASE + 32u)
                            : '.';
    }
    line_buf[GB_COLS] = 0;
    return line_buf;
}
