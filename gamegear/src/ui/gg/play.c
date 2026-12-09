/* play.c - what a button does, and what the screen says about it. No hardware, no rules.
 *
 * Every action is an engine call and every permission an engine predicate; the only decisions
 * here are which refusal to announce, and the message each action leaves. The wording is the
 * SNES port's, so a card named on one port is the same card on the other, and the suite pins
 * every string.
 */

#include "src/ui/gg/play.h"

#include "assets/art.h"
#include "src/game/cards.h"
#include "src/ui/gg/gg_layout.h"
#include "src/ui/gg/gg_shim.h"
#include "src/ui/gg/screen.h"
#include "src/ui/gg/ui.h"

#ifndef __SDCC
/* The host suite drives the port with a state of its own making, so on the host the state is a
   pointer the suite hands in and `GS` is this variable. In the cartridge `GS` is the pinned page
   (ui.h), and there is no variable: a variable is what the compiler folded to a literal zero at the
   next call. */
static game_state_t *gs_host;
#endif
static uint16_t frame;
static uint32_t seed_shown;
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

/* "THE QC HITS YOU FOR 12", in the notation the face the player just looked at uses. The damage is
 * what health lost: the engine floors damage at 0, and an earlier card of the same room may already
 * have taken the rest, so the card's rank is not always the number a player saw move. */
static void say_hit(uint8_t card, uint8_t damage)
{
    char line[48];
    char name[6];
    msg_t m;
    msg_init(&m, line, sizeof(line));
    msg_str(&m, "THE ");
    card_face(card, name, sizeof(name));
    msg_str(&m, name);
    msg_str(&m, " HITS YOU FOR ");
    msg_num(&m, (int16_t)damage);
    screen_say(line);
}

/* ── the game, as a player reaches it ─────────────────────────────────────────────── */

/* The seed: the frame counter, as the SNES port does it. A Game Gear has no clock and no battery,
 * so a game started at the same moment of boot deals the same room on the same cart - which is
 * what makes a scripted playthrough and a ROM test reproducible. The title shows the whole 32-bit
 * seed - the number a run is asked for again by - and gb/tools/seed_probe.c names the room a seed
 * deals. */
static uint32_t seed_of(uint16_t at_frame)
{
    return (uint32_t)at_frame * 2654435761u + 12345u;
}

static void new_game(void)
{
    uint32_t seed = seed_of(frame);
    seed_shown = seed;
    create_game(GS, seed);
    weapon_mode = 0;
    screen_weapon_mode(0);
    screen_room_cursor_set(0);
    screen_say("");
    screen_show(SCREEN_ROOM, GS, seed_shown);
}

static void move_cursor(int8_t step)
{
    int16_t next = (int16_t)screen_room_cursor() + step;
    if (next < 0) {
        next = (int16_t)GS->room_length - 1;
    }
    if (next >= (int16_t)GS->room_length) {
        next = 0;
    }
    if ((uint8_t)next != screen_room_cursor()) {
        screen_room_cursor_set((uint8_t)next);
        sfx_play(SFX_MOVE);
    }
}

static void engage(uint8_t use_weapon)
{
    uint8_t card = GS->room[screen_room_cursor()];
    uint8_t health_before = GS->player.health;

    /* The wear limit is about fighting monsters, and the engine says so: a worn out weapon may
       still be picked up, and a potion is still a potion. Refusing those here would make the UI
       stricter than the rules are. The UI does keep a player from asking for a fight the weapon
       cannot win, which is why the engine's answer to that - take the full damage - never shows. */
    if (use_weapon && is_monster(card) && !is_weapon_usable(GS, card)) {
        screen_say("THAT WEAPON IS TOO WORN OUT");
        sfx_play(SFX_MOVE);
        return;
    }
    if (engage_card(GS, screen_room_cursor(), use_weapon) != 0) {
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
        say_hit(card, (uint8_t)(health_before - GS->player.health));
    }
    sfx_play(SFX_ENGAGE);
    if (screen_room_cursor() >= GS->room_length) {
        screen_room_cursor_set(GS->room_length ? (uint8_t)(GS->room_length - 1u) : 0u);
    }
    /* The third card of a room closes it, and the player never presses for it: completing a room
       is its own action in the rules, and the UI takes it in the same input that engaged the
       card, so the room on screen is already the next one and the message is still this card's. */
    if (can_complete_room(GS)) {
        complete_room(GS);
        sfx_play(SFX_COMPLETE);
    }
    if (game_status(GS) != GAME_IN_PROGRESS) {
        sfx_play(game_status(GS) == GAME_WON ? SFX_WIN : SFX_LOSE);
        screen_show(SCREEN_GAME_OVER, GS, seed_shown);
    }
}

static void avoid(void)
{
    if (GS->engaged_count > 0) {
        /* All or nothing: a card of the room is engaged, so the room has to be completed. The
           engine refuses this too, for a different reason, and the reason on screen matters. */
        screen_say("TOO LATE TO AVOID NOW");
        sfx_play(SFX_MOVE);
        return;
    }
    if (avoid_room(GS) != 0) {
        screen_say("YOU CANNOT AVOID TWICE IN A ROW");
        sfx_play(SFX_MOVE);
        return;
    }
    screen_say("YOU SLIPPED PAST THE ROOM");
    screen_room_cursor_set(0);
    sfx_play(SFX_AVOID);
}

/* The Game Gear has three buttons and a four-way stick, and the game has five actions, so the
 * mapping is a decision, stated here and on the screen's help rows, and every action the Game Boy
 * port has survives on it:
 *
 *   B1     engage the pointed card   (the fire button, the port's `west`: the thing a player does
 *                                     most, on the button the hardware puts under the thumb)
 *   B2     avoid the room
 *   UP     the weapon-mode toggle - the Game Boy's SELECT, the one switch the UI owns outright
 *   LEFT RIGHT  the cursor
 *   START  the title, the end panel, and a restart in the room (the port's one destructive press)
 *
 * UP is the toggle and not a cursor key, which is why the cursor walks on LEFT/RIGHT alone: one key
 * cannot both move along the cards and arm the weapon, and a player who does not know which is
 * happening presses it and fights. The help rows say the same thing in the same words.
 *
 * START arrives from port $00, not $DC (gg_hardware.h): a read that takes only $DC has a title screen
 * nobody can leave, and `probe.pad_last` is where the emulator sees the byte the frame acted on. */
static void handle_input(uint8_t pressed)
{
    if (screen_current() == SCREEN_TITLE) {
        if (pressed & PAD_START) {
            new_game();
        }
        return;
    }
    if (screen_current() == SCREEN_GAME_OVER) {
        if (pressed & PAD_START) {
            screen_show(SCREEN_TITLE, GS, seed_shown);
        }
        return;
    }
    if (pressed & PAD_START) {
        new_game();
        return;
    }
    if (pressed & PAD_LEFT) {
        move_cursor(-1);
    }
    if (pressed & PAD_RIGHT) {
        move_cursor(1);
    }
    if (pressed & PAD_UP) {
        weapon_mode = (uint8_t)!weapon_mode;
        screen_weapon_mode(weapon_mode);
        sfx_play(SFX_MOVE);
    }
    if (pressed & PAD_B1) {
        engage(weapon_mode);
    }
    else if (pressed & PAD_B2) {
        avoid();
    }
}

/* ── the surface the cartridge loop and the suite drive ────────────────────────────── */

void play_boot(game_state_t *state)
{
#ifndef __SDCC
    GS = state;
#else
    /* The one measurement that says the pin and the argument are the same object: the caller (ui.c)
       spells `&game`, and the port's every use site is the pinned constant. Published because the
       emulator has no way to ask a cartridge what a pointer holds. */
    ((layout_probe_t *)(uint16_t)PROBE_RAM)->state_boot_match = (uint8_t)(state == GS);
#endif
    frame = 0;
    prev_pad = 0;
    weapon_mode = 0;
    /* The order the platform asks for: the bases set with the display off, the bank in (8 KB, and
       CRAM's 64 bytes), then the display on. Turning it on first puts the transfer in the middle of
       the VDP fetching its own RAM to draw, and the screen comes up with pieces of a bank in it and
       no error anywhere. */
    display_init();
    screen_init(art_tiles, (uint16_t)sizeof(art_tiles), art_palette);
    display_on();
    seed_shown = seed_of(0);
    screen_show(SCREEN_TITLE, GS, seed_shown);
}

void play_pad(uint8_t pad)
{
    uint8_t pressed = (uint8_t)(pad & (uint8_t)~prev_pad);
    prev_pad = pad;
    handle_input(pressed);
}

/* The state's numbers, published for the emulator (gg_layout.h: `state_health` and its neighbours).
   The core will not read back the state's page, so a scripted playthrough has nowhere else to ask
   what the engine built - and the drawing path reads the state through the same expression this
   reads, so the pair "what the screen says" and "what the probe says" is what shows a drawing path
   reading somewhere else. Measured on this port, through a variable: the HUD decoded as
   HEALTH 201 / TAKEN 255 while the pinned page sat untouched at $D800, which is the reason these
   fields exist and the reason the expression they read is the pinned constant, not a variable. */
static void publish_state(void)
{
#ifdef __SDCC
    layout_probe_t *pp = (layout_probe_t *)(uint16_t)PROBE_RAM;
    const uint8_t *raw = (const uint8_t *)GS;
    uint16_t deck_sum = 0u;
    uint16_t room_sum = 0u;
    uint8_t deck_len;
    uint8_t room_len;
    uint8_t i;
    /* Every number is read at the offset the probe publishes for it - `off[]`, which ui.c computes
       off the state at boot - because that is the address the emulator reads the page at, and the
       gate is the pair agreeing. Measured on this port, one member spelling does not agree: the
       compiler reads `GS->player.attached_count` a byte above the offset it itself publishes for the
       same member, which is why `state_attached` keeps the member spelling beside
       `state_attached_byte`, and why the numbers the gate trusts are the offset ones. The screens
       read the members and the decoded screenshot is their gate; `TAKEN` reads 0 on the cartridge,
       as the page does.
       A dealt game's deck and room together are the 44 cards exactly once, so the two sums add to
       the deck's own total - 4 964, the packed card bytes - and that is the cartridge's proof that a
       page was dealt: the run where the state's address folded to zero added up to 60 890, which is
       44 bytes of `0xFF` off a page of program. */
    deck_len = raw[pp->off[7]];
    room_len = raw[pp->off[5]];
    for (i = 0u; i < deck_len; i++) {
        deck_sum = (uint16_t)(deck_sum + raw[pp->off[6] + i]);
    }
    for (i = 0u; i < room_len; i++) {
        room_sum = (uint16_t)(room_sum + raw[pp->off[4] + i]);
    }
    pp->state_health = raw[pp->off[0]];
    pp->state_deck_length = deck_len;
    pp->state_room_length = room_len;
    pp->state_seed = seed_shown;
    pp->state_deck_sum = deck_sum;
    pp->state_status = raw[pp->off[8]];
    pp->state_attached = GS->player.attached_count;
    pp->state_attached_byte = raw[pp->off[3]];
    pp->state_engaged = raw[pp->off[13]];
    pp->state_room_sum = room_sum;
    pp->state_score = (uint16_t)(raw[pp->off[9]] | (uint16_t)((uint16_t)raw[pp->off[9] + 1u] << 8));
    pp->state_ptr = (uint16_t)(uintptr_t)GS;
    pp->state_ptr_size = (uint8_t)sizeof(void *);
#endif
}

void play_frame(void)
{
    screen_redraw(GS, 0);
    screen_flush();
    publish_state();
    frame++;
}

game_state_t *play_state(void) { return GS; }
uint32_t play_seed(void) { return seed_shown; }
uint16_t play_frames(void) { return frame; }
uint8_t play_weapon_mode(void) { return weapon_mode; }
