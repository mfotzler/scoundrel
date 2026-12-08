/* play.c - what a button does, and what the screen says about it. No hardware, no rules.
 *
 * Every action is an engine call and every permission an engine predicate; the only decisions
 * here are which refusal to announce, and the message each action leaves. The wording is the
 * SNES port's, so a card named on one port is the same card on the other, and the suite pins
 * every string.
 */

#include "src/ui/gb/play.h"

#include "assets/art.h"
#include "src/game/cards.h"
#include "src/ui/gb/gb_layout.h"
#include "src/ui/gb/gb_shim.h"
#include "src/ui/gb/screen.h"

static game_state_t *g;
static uint16_t frame;
static uint16_t seed_shown;
static uint8_t weapon_mode;
static uint8_t prev_pad;

/* ── messages, built by hand (stdio is ~2 KB of a 32 KB cart) ─────────────────────── */

typedef struct {
    char *buf;
    uint8_t cap;
    uint8_t len;
} msg_t;

static void msg_init(msg_t *m, char *buf, uint8_t cap)
{
    m->buf = buf;
    m->cap = cap;
    m->len = 0;
    if (cap) {
        buf[0] = 0;
    }
}

static void msg_ch(msg_t *m, char c)
{
    if (m->len + 1u < m->cap) {
        m->buf[m->len++] = c;
        m->buf[m->len] = 0;
    }
}

static void msg_str(msg_t *m, const char *s)
{
    uint8_t i = 0;
    while (s[i] != 0 && m->len + 1u < m->cap) {
        m->buf[m->len++] = s[i++];
    }
    m->buf[m->len] = 0;
}

static void msg_num(msg_t *m, int16_t value)
{
    char digits[8];
    uint8_t n = 0;
    uint16_t magnitude = (uint16_t)value;
    if (value < 0) {
        if (m->len + 1u < m->cap) {
            m->buf[m->len++] = '-';
        }
        magnitude = (uint16_t)(-value);
    }
    do {
        digits[n++] = (char)('0' + (magnitude % 10u));
        magnitude = (uint16_t)(magnitude / 10u);
    } while (n < sizeof(digits) && magnitude);
    while (n && m->len + 1u < m->cap) {
        m->buf[m->len++] = digits[--n];
    }
    m->buf[m->len] = 0;
}

/* "THE 11C HITS YOU FOR 11". The damage is what health lost: the engine floors damage at 0, and
 * an earlier card of the same room may already have taken the rest, so the card's rank is not
 * always the number a player saw move. */
static void say_hit(uint8_t card, uint8_t damage)
{
    char line[48];
    msg_t m;
    msg_init(&m, line, sizeof(line));
    msg_str(&m, "THE ");
    msg_num(&m, (int16_t)card_rank(card));
    msg_ch(&m, "HDSC"[card_suit(card)]);
    msg_str(&m, " HITS YOU FOR ");
    msg_num(&m, (int16_t)damage);
    screen_say(line);
}

/* ── the game, as a player reaches it ─────────────────────────────────────────────── */

/* The seed: the frame counter, as the SNES port does it. A Game Boy has no clock and no battery,
 * so a game started at the same moment of boot deals the same room on the same cart - which is
 * what makes a scripted playthrough and a ROM test reproducible. The title shows the seed's low
 * 16 bits, and gb/tools/seed_probe.c names the room a seed deals. */
static uint32_t seed_of(uint16_t at_frame)
{
    return (uint32_t)at_frame * 2654435761u + 12345u;
}

static void new_game(void)
{
    uint32_t seed = seed_of(frame);
    seed_shown = (uint16_t)seed;
    create_game(g, seed);
    weapon_mode = 0;
    screen_weapon_mode(0);
    screen_room_cursor_set(0);
    screen_say("");
    screen_show(SCREEN_ROOM, g, seed_shown);
}

static void move_cursor(int8_t step)
{
    int16_t next = (int16_t)screen_room_cursor() + step;
    if (next < 0) {
        next = (int16_t)g->room_length - 1;
    }
    if (next >= (int16_t)g->room_length) {
        next = 0;
    }
    if ((uint8_t)next != screen_room_cursor()) {
        screen_room_cursor_set((uint8_t)next);
        sfx_play(SFX_MOVE);
    }
}

static void engage(uint8_t use_weapon)
{
    uint8_t card = g->room[screen_room_cursor()];
    uint8_t health_before = g->player.health;

    /* The wear limit is about fighting monsters, and the engine says so: a worn out weapon may
       still be picked up, and a potion is still a potion. Refusing those here would make the UI
       stricter than the rules are. The UI does keep a player from asking for a fight the weapon
       cannot win, which is why the engine's answer to that - take the full damage - never shows. */
    if (use_weapon && is_monster(card) && !is_weapon_usable(g, card)) {
        screen_say("THAT WEAPON IS TOO WORN OUT");
        sfx_play(SFX_MOVE);
        return;
    }
    if (engage_card(g, screen_room_cursor(), use_weapon) != 0) {
        screen_say("YOU CANNOT DO THAT");
        sfx_play(SFX_MOVE);
        return;
    }
    if (is_potion(card)) {
        screen_say("YOU DRANK THE POTION");
    }
    else if (is_weapon(card)) {
        screen_say("YOU EQUIPPED A NEW WEAPON");
    }
    else {
        say_hit(card, (uint8_t)(health_before - g->player.health));
    }
    sfx_play(SFX_ENGAGE);
    if (screen_room_cursor() >= g->room_length) {
        screen_room_cursor_set(g->room_length ? (uint8_t)(g->room_length - 1u) : 0u);
    }
    /* The third card of a room closes it, and the player never presses for it: completing a room
       is its own action in the rules, and the UI takes it in the same input that engaged the
       card, so the room on screen is already the next one and the message is still this card's. */
    if (can_complete_room(g)) {
        complete_room(g);
        sfx_play(SFX_COMPLETE);
    }
    if (game_status(g) != GAME_IN_PROGRESS) {
        sfx_play(game_status(g) == GAME_WON ? SFX_WIN : SFX_LOSE);
        screen_show(SCREEN_GAME_OVER, g, seed_shown);
    }
}

static void avoid(void)
{
    if (g->engaged_count > 0) {
        /* All or nothing: a card of the room is engaged, so the room has to be completed. The
           engine refuses this too, for a different reason, and the reason on screen matters. */
        screen_say("TOO LATE TO AVOID NOW");
        sfx_play(SFX_MOVE);
        return;
    }
    if (avoid_room(g) != 0) {
        screen_say("YOU CANNOT AVOID TWICE IN A ROW");
        sfx_play(SFX_MOVE);
        return;
    }
    screen_say("YOU SLIPPED PAST THE ROOM");
    screen_room_cursor_set(0);
    sfx_play(SFX_AVOID);
}

static void handle_input(uint8_t pressed)
{
    if (screen_current() == SCREEN_TITLE) {
        if (pressed & GB_PAD_START) {
            new_game();
        }
        return;
    }
    if (screen_current() == SCREEN_GAME_OVER) {
        if (pressed & GB_PAD_START) {
            screen_show(SCREEN_TITLE, g, seed_shown);
        }
        return;
    }
    if (pressed & GB_PAD_START) {
        new_game();
        return;
    }
    if (pressed & (GB_PAD_LEFT | GB_PAD_UP)) {
        move_cursor(-1);
    }
    if (pressed & (GB_PAD_RIGHT | GB_PAD_DOWN)) {
        move_cursor(1);
    }
    if (pressed & GB_PAD_SELECT) {
        weapon_mode = (uint8_t)!weapon_mode;
        screen_weapon_mode(weapon_mode);
        sfx_play(SFX_MOVE);
    }
    if (pressed & GB_PAD_A) {
        engage(weapon_mode);
    }
    else if (pressed & GB_PAD_B) {
        avoid();
    }
}

/* ── the surface the cartridge loop and the suite drive ────────────────────────────── */

void play_boot(game_state_t *state)
{
    g = state;
    frame = 0;
    prev_pad = 0;
    weapon_mode = 0;
    /* The order the platform asks for: the LCD off, the pool in (4 KB, with VRAM free), then the
       LCD on. Turning the LCD on first makes the transfer land in memory the PPU is guarding, and
       the screen comes up blank with no error anywhere. */
    display_init(PAL_GREYS, PAL_CURSOR);
    screen_init(art_tiles, (uint16_t)sizeof(art_tiles));
    display_on();
    seed_shown = (uint16_t)seed_of(0);
    screen_show(SCREEN_TITLE, g, seed_shown);
}

void play_pad(uint8_t pad)
{
    uint8_t pressed = (uint8_t)(pad & (uint8_t)~prev_pad);
    prev_pad = pad;
    handle_input(pressed);
}

/* The state's numbers, published for the emulator (gb_layout.h: `state_health` and its three
   neighbours). The core will not read back the state's page, so a scripted playthrough has nowhere
   else to ask what the engine built - and the drawing path reads the state through the same pointer
   this reads, so the pair "what the screen says" and "what the probe says" is what shows a drawing
   path reading somewhere else. Measured on this port: the HUD decoded as HEALTH 201 / TAKEN 255,
   which is the reason these four exist. */
static void publish_state(void)
{
#ifdef __SDCC
    layout_probe_t *pp = (layout_probe_t *)(uint16_t)PROBE_RAM;
    uint16_t sum = 0u;
    uint8_t i;
    for (i = 0; i < g->deck_length; i++) {
        sum = (uint16_t)(sum + g->deck[i]);
    }
    pp->state_health = g->player.health;
    pp->state_deck_length = g->deck_length;
    pp->state_room_length = g->room_length;
    pp->state_seed = seed_shown;
    pp->state_deck_sum = sum;
    pp->state_status = g->status;
    pp->state_attached = g->player.attached_count;
    pp->state_engaged = g->engaged_count;
#endif
}

void play_frame(void)
{
    screen_redraw(g, 0);
    screen_flush();
    publish_state();
    frame++;
}

game_state_t *play_state(void) { return g; }
uint16_t play_seed(void) { return seed_shown; }
uint16_t play_frames(void) { return frame; }
uint8_t play_weapon_mode(void) { return weapon_mode; }
