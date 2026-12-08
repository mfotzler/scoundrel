#include "game.h"
#include "cards.h"
#include "rng.h"

static void start_room(game_state_t *g, const uint8_t *deck, uint8_t length);
static void deal_next_room(game_state_t *g);
static void finish(game_state_t *g, game_status_t status);

void create_game(game_state_t *g, uint32_t seed) {
    uint32_t rng = seed;
    /* xorshift32 holds 0 as an absorbing state: rng_next(0) is 0 forever, and
       a shuffle driven by it leaves the deck in build order. */
    if (rng == 0) {
        rng = 1;
    }
    build_deck(g->deck);
    shuffle_deck(g->deck, DECK_SIZE, &rng);
    start_room(g, g->deck, DECK_SIZE);
}

void create_game_with_deck(game_state_t *g, const uint8_t *deck, uint8_t length) {
    uint8_t i;
    for (i = 0; i < length; i++) {
        g->deck[i] = deck[i];
    }
    start_room(g, g->deck, length);
}

static void start_room(game_state_t *g, const uint8_t *deck, uint8_t length) {
    /* A room is dealt out of the deck, so a deck shorter than a room is not a
       legal deck. Deal it short: the slots nobody dealt are cleared rather than
       filled with the cards after `length` (the deck array holds stale cards
       there), and the remaining-deck length is clamped rather than wrapping a
       uint8_t when `length` is below ROOM_SIZE. */
    uint8_t dealt = length < ROOM_SIZE ? length : ROOM_SIZE;
    uint8_t i;
    g->player.health = MAX_HEALTH;
    g->player.weapon_card = CARD_NONE;
    g->player.attached_count = 0;
    draw_cards(deck, dealt, g->room);
    for (i = dealt; i < ROOM_SIZE; i++) {
        g->room[i] = 0; /* card 0 is a real card: the 2 of hearts */
    }
    g->room_length = dealt;
    for (i = dealt; i < length; i++) {
        g->deck[i - dealt] = deck[i];
    }
    g->deck_length = length > dealt ? (uint8_t)(length - dealt) : 0;
    g->status = GAME_IN_PROGRESS;
    g->score = 0;
    g->must_complete_room = 0;
    g->potion_used_this_room = 0;
}

/* The player may avoid only while the room is untouched: no card of it engaged
   yet, and not twice in a row. An untouched room is a full one (a room that has
   lost cards to engagement, or was completed and refilled, is full again), so
   `room_length == ROOM_SIZE` says the room has not been engaged. */
int can_avoid(const game_state_t *g) {
    return g->status == GAME_IN_PROGRESS && !g->must_complete_room &&
           g->room_length == ROOM_SIZE;
}

int avoid_room(game_state_t *g) {
    uint8_t avoided[ROOM_SIZE];
    uint8_t dealt;
    uint8_t i;
    if (!can_avoid(g)) {
        return -1;
    }
    for (i = 0; i < g->room_length; i++) {
        avoided[i] = g->room[i];
    }
    /* Room cards go to the bottom; the next room is dealt from the top.
       can_avoid guarantees a full room here, so the cards it contributes alone
       fill the deck to a room's worth and the room dealt is full. The short
       deal below only covers a caller whose deck cannot supply a room. */
    to_bottom(g->deck, &g->deck_length, avoided, g->room_length);
    dealt = g->deck_length < ROOM_SIZE ? g->deck_length : ROOM_SIZE;
    draw_cards(g->deck, dealt, g->room);
    for (i = dealt; i < ROOM_SIZE; i++) {
        g->room[i] = 0; /* card 0 is a real card: the 2 of hearts */
    }
    g->room_length = dealt;
    for (i = dealt; i < g->deck_length; i++) {
        g->deck[i - dealt] = g->deck[i];
    }
    g->deck_length = (uint8_t)(g->deck_length - dealt);
    g->must_complete_room = 1;
    g->potion_used_this_room = 0;
    return 0;
}

int is_weapon_usable(const game_state_t *g, uint8_t monster) {
    const player_t *p = &g->player;
    if (p->weapon_card == CARD_NONE) {
        return 0;
    }
    if (p->attached_count == 0) {
        return 1; /* a fresh weapon works on any monster */
    }
    return card_rank(monster) < card_rank(p->attached[p->attached_count - 1]);
}

int engage_card(game_state_t *g, uint8_t index, int use_weapon) {
    uint8_t card;
    uint8_t i;
    player_t *p = &g->player;

    if (g->status != GAME_IN_PROGRESS) {
        return -1;
    }
    if (index >= g->room_length) {
        return -1;
    }
    card = g->room[index];

    if (is_potion(card)) {
        if (!g->potion_used_this_room) {
            uint16_t healed = p->health + card_rank(card);
            p->health = healed > MAX_HEALTH ? MAX_HEALTH : (uint8_t)healed;
        }
        g->potion_used_this_room = 1;
    } else if (is_weapon(card)) {
        p->weapon_card = card; /* old weapon and its attached monsters are discarded */
        p->attached_count = 0;
    } else if (is_monster(card)) {
        if (use_weapon && !is_weapon_usable(g, card)) {
            return -1;
        }
        {
            uint8_t mitigation = (use_weapon && p->weapon_card != CARD_NONE) ? card_rank(p->weapon_card) : 0u;
            int16_t damage = (int16_t)card_rank(card) - (int16_t)mitigation;
            if (damage < 0) {
                damage = 0;
            }
            p->health = (uint8_t)((int16_t)p->health - damage < 0 ? 0 : (int16_t)p->health - damage);
            if (use_weapon && p->weapon_card != CARD_NONE && p->attached_count < MAX_ATTACHED) {
                p->attached[p->attached_count++] = card;
            }
        }
    }

    /* Discard the engaged card from the room. */
    for (i = index; i + 1 < g->room_length; i++) {
        g->room[i] = g->room[i + 1];
    }
    g->room_length--;

    if (p->health == 0) {
        finish(g, GAME_LOST);
        return 0;
    }
    if (g->room_length == ROOM_SIZE - CARDS_TO_COMPLETE_ROOM) {
        deal_next_room(g);
    }
    return 0;
}

/* The completed room keeps its last card; 3 new cards are dealt on top of it.
 * If the deck cannot supply 3 new cards, the game is won. */
static void deal_next_room(game_state_t *g) {
    uint8_t kept = g->room[0];
    uint8_t drawn[CARDS_TO_COMPLETE_ROOM];
    uint8_t i;
    if (g->deck_length < CARDS_TO_COMPLETE_ROOM) {
        g->room[0] = kept;
        g->room_length = 1;
        finish(g, GAME_WON);
        return;
    }
    draw_cards(g->deck, CARDS_TO_COMPLETE_ROOM, drawn);
    for (i = CARDS_TO_COMPLETE_ROOM; i < g->deck_length; i++) {
        g->deck[i - CARDS_TO_COMPLETE_ROOM] = g->deck[i];
    }
    g->deck_length = (uint8_t)(g->deck_length - CARDS_TO_COMPLETE_ROOM);
    g->room[0] = kept;
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        g->room[i + 1] = drawn[i];
    }
    g->room_length = ROOM_SIZE;
    g->must_complete_room = 0;
    g->potion_used_this_room = 0;
}

static void finish(game_state_t *g, game_status_t status) {
    int16_t health_bonus = status == GAME_WON ? (int16_t)g->player.health : 0;
    g->status = status;
    g->score = health_bonus - monster_sum(g->deck, g->deck_length);
}
