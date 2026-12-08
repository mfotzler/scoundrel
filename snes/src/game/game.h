#ifndef SCOUNDREL_GAME_H
#define SCOUNDREL_GAME_H

#include <stdint.h>
#include "deck.h"

#define MAX_HEALTH 20
#define ROOM_SIZE 4
#define CARDS_TO_COMPLETE_ROOM 3
/* A weapon's attached monsters strictly decrease in rank (is_weapon_usable
 * only allows a monster weaker than the last one attached), so one weapon can
 * collect at most 14,13,...,2 = 13 of them. The cap must not bite below that,
 * because an attach it drops is silent: the monster is discarded without ever
 * becoming the weapon's limit, so the weapon stays stronger than the rules
 * allow. */
#define MAX_ATTACHED 13

typedef enum { GAME_IN_PROGRESS = 0, GAME_WON = 1, GAME_LOST = 2 } game_status_t;

typedef struct {
    uint8_t health;
    uint8_t weapon_card; /* CARD_NONE when unarmed */
    uint8_t attached[MAX_ATTACHED];
    uint8_t attached_count;
} player_t;

typedef struct {
    player_t player;
    uint8_t room[ROOM_SIZE];
    uint8_t room_length; /* ROOM_SIZE while no card of the room is engaged */
    uint8_t deck[DECK_SIZE];
    uint8_t deck_length;
    game_status_t status;
    int16_t score;
    uint8_t must_complete_room;   /* previous room was avoided */
    uint8_t potion_used_this_room;
} game_state_t;

/* Builds a shuffled deck from the seed and deals the first room. A seed of 0
 * is treated as 1: xorshift32 never leaves the state 0. */
void create_game(game_state_t *g, uint32_t seed);

/* Deals the first room from an exact deck order (testing/debugging). Decks
 * shorter than a room are dealt short (room_length < ROOM_SIZE). */
void create_game_with_deck(game_state_t *g, const uint8_t *deck, uint8_t length);

/* The player may avoid only while the room is untouched: nothing of it engaged
   yet, and not twice in a row. Engaging a card commits them to the room. */
int can_avoid(const game_state_t *g);

/* Avoid the room. Returns 0 on success, -1 when illegal: a card of the room is
   already engaged, the previous room was avoided, or the game is over. */
int avoid_room(game_state_t *g);

/* Can the equipped weapon be used against this monster? */
int is_weapon_usable(const game_state_t *g, uint8_t monster);

/* Engage the room card at index (weapons: optionally use the equipped weapon).
 * Returns 0 on success, -1 when illegal. Handles room completion, win and loss. */
int engage_card(game_state_t *g, uint8_t index, int use_weapon);

#endif
