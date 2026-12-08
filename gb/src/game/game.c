/* The rules: what the three actions do to the game, and what the game is worth.
 *
 * Everything here is in place, on a state the caller owns: the 65816 addresses a stack frame
 * through one label with 8 bit displacements, and a state the size of the deck does not fit in one,
 * so no aggregate is ever returned, and none is copied into a frame.
 *
 * `status` and `score` are derived from the rest of the state, and every action writes them through
 * at its end (see update_state), so the cartridge can read them out of the state - which is what
 * the luna manifests do by offset, and what the screens do - without a second rulebook.
 */
#include "game.h"
#include "cards.h"
#include "rng.h"

static void start_room(game_state_t *g, const uint8_t *deck, uint8_t length);
static void update_state(game_state_t *g);

void create_game(game_state_t *g, uint32_t seed) {
    uint32_t rng = seed;
    /* xorshift32 holds 0 as an absorbing state: rng_next(0) is 0 forever, and a shuffle driven by
       it leaves the deck in build order. */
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
    /* A room is dealt out of the deck, so a deck shorter than a room is not a legal deck. Deal it
       short: the slots nobody dealt are cleared rather than filled with the cards after `length`
       (the deck array holds stale cards there), and the remaining-deck length is clamped rather
       than wrapping a uint8_t when `length` is below ROOM_SIZE. */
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
    g->must_complete_room = 0;
    g->potion_used_this_room = 0;
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        g->engaged[i] = CARD_NONE;
    }
    g->engaged_count = 0;
    update_state(g);
}

game_status_t game_status(const game_state_t *g) {
    const player_t *p = &g->player;
    uint8_t engaged = g->engaged_count;
    uint8_t left = g->deck_length;
    if (p->health == 0) {
        return GAME_LOST;
    }
    /* The third card of a room engaged, and no cards left to deal the next room with: the dungeon
       is out of rooms, and the player is standing in the last one. */
    if (engaged == CARDS_TO_COMPLETE_ROOM && left < CARDS_TO_COMPLETE_ROOM) {
        return GAME_WON;
    }
    return GAME_IN_PROGRESS;
}

int16_t game_score(const game_state_t *g) {
    const player_t *p = &g->player;
    uint8_t length = g->deck_length;
    /* Winning pays the hit points left and forgives the deck's leftovers; only a game that is still
       being played, or one that ended at 0 hit points, pays for the monsters sitting in the deck. */
    if (game_status(g) == GAME_WON) {
        return (int16_t)p->health;
    }
    return (int16_t)(0 - monster_sum(g->deck, length));
}

static void update_state(game_state_t *g) {
    g->status = game_status(g);
    g->score = game_score(g);
}

/* The player may avoid only while the room is untouched: no card of it engaged yet, the last room
   was not avoided, and the game is still being played. */
int can_avoid(const game_state_t *g) {
    uint8_t engaged = g->engaged_count;
    uint8_t avoided = g->must_complete_room;
    return game_status(g) == GAME_IN_PROGRESS && !avoided && engaged == 0;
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
    /* Room cards go to the bottom; the next room is dealt from the top. An avoided room is a full
       one, so the cards it contributes alone fill a room's worth and the room dealt is full. The
       short deal below only covers a caller whose deck cannot supply a room - a deck with nothing
       in it deals nothing, which the rules allow. */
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
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        g->engaged[i] = CARD_NONE;
    }
    g->engaged_count = 0;
    g->must_complete_room = 1;
    /* The new room is not cleared of a potion: the flag can only be set by engaging a potion, and
       engaging anything is what makes a room unavoidable, so a room the player can avoid never has
       one to clear. can_avoid is what makes that true; the flag's own comment names the invariant. */
    update_state(g);
    return 0;
}

int is_weapon_usable(const game_state_t *g, uint8_t monster) {
    const player_t *p = &g->player;
    uint8_t attached = p->attached_count;
    if (p->weapon_card == CARD_NONE) {
        return 0;
    }
    if (attached == 0) {
        return 1; /* a fresh weapon works on any monster */
    }
    /* Every monster the weapon has fought narrows it, and the ranks attached are strictly
       decreasing, so the last one is the limit. */
    return card_rank(monster) < card_rank(p->attached[attached - 1]);
}

int can_engage_card(const game_state_t *g, uint8_t index) {
    uint8_t engaged = g->engaged_count;
    uint8_t length = g->room_length;
    return game_status(g) == GAME_IN_PROGRESS && index < length &&
           engaged < CARDS_TO_COMPLETE_ROOM;
}

int engage_card(game_state_t *g, uint8_t index, int use_weapon) {
    uint8_t card;
    uint8_t i;
    player_t *p = &g->player;

    if (!can_engage_card(g, index)) {
        return -1;
    }
    card = g->room[index];

    g->engaged[g->engaged_count++] = card;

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
        /* A weapon asked for and usable pays its rank; one asked for and worn out pays nothing,
           and the player takes the monster's full rank. That is the rule, not a refusal: the user
           interface is what keeps a player out of it. */
        uint8_t mitigation =
            (use_weapon && is_weapon_usable(g, card)) ? card_rank(p->weapon_card) : 0u;
        int16_t damage = (int16_t)card_rank(card) - (int16_t)mitigation;
        if (damage < 0) {
            damage = 0;
        }
        p->health = (uint8_t)((int16_t)p->health - damage < 0 ? 0 : (int16_t)p->health - damage);
        if (use_weapon && is_weapon_usable(g, card) && p->attached_count < MAX_ATTACHED) {
            p->attached[p->attached_count++] = card;
        }
    }

    /* Discard the engaged card from the room; the cards after it keep their order. */
    for (i = index; i + 1 < g->room_length; i++) {
        g->room[i] = g->room[i + 1];
    }
    g->room_length--;
    update_state(g);
    return 0;
}

int can_complete_room(const game_state_t *g) {
    uint8_t engaged = g->engaged_count;
    uint8_t left = g->deck_length;
    return game_status(g) == GAME_IN_PROGRESS && engaged == CARDS_TO_COMPLETE_ROOM &&
           left >= CARDS_TO_COMPLETE_ROOM;
}

int complete_room(game_state_t *g) {
    uint8_t kept;
    uint8_t drawn[CARDS_TO_COMPLETE_ROOM];
    uint8_t i;
    if (!can_complete_room(g)) {
        return -1;
    }
    /* The room has one card left: the three engaged ones are out of the game. The kept card is
       dealt LAST in the next room, which is the order the rules spell it in and the order the
       shared scenarios assert. */
    kept = g->room[0];
    draw_cards(g->deck, CARDS_TO_COMPLETE_ROOM, drawn);
    for (i = CARDS_TO_COMPLETE_ROOM; i < g->deck_length; i++) {
        g->deck[i - CARDS_TO_COMPLETE_ROOM] = g->deck[i];
    }
    g->deck_length = (uint8_t)(g->deck_length - CARDS_TO_COMPLETE_ROOM);
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        g->room[i] = drawn[i];
    }
    g->room[CARDS_TO_COMPLETE_ROOM] = kept;
    g->room_length = ROOM_SIZE;
    for (i = 0; i < CARDS_TO_COMPLETE_ROOM; i++) {
        g->engaged[i] = CARD_NONE;
    }
    g->engaged_count = 0;
    g->must_complete_room = 0;
    g->potion_used_this_room = 0;
    update_state(g);
    return 0;
}
