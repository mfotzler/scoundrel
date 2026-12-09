/* Game: the player, the room in play, the deck it is dealt from, what engaging a card does, when
 * the game is won or lost, and the score.
 *
 * Mirrors src/game/game.ts, src/game/dungeon.ts and src/game/player.ts, and it is the shape the
 * shared scenarios (snes/fixtures/cases.txt) are written against: the same three actions, the same
 * state they leave behind, and the same answers for a deck named card by card.
 *
 * The rules are pure C with no hardware in them, so they build two ways: for the host, where the
 * unit tests, the shared scenarios and the mutation gate run, and for the 65816, where the cartridge
 * draws them. Only src/ui/snes may include pvsneslib.h.
 */
#ifndef SCOUNDREL_GAME_H
#define SCOUNDREL_GAME_H

#include <stdint.h>
#include "deck.h"

#define MAX_HEALTH 20
#define ROOM_SIZE 4
/** Engaging this many of a room's cards completes it, and it is also how many cards the next room
 * is dealt from: a completed room keeps its last card, so a room is ROOM_SIZE - 1 new cards and the
 * one it kept. Both numbers being 3 is not a coincidence, and the room is the reason for both. */
#define CARDS_TO_COMPLETE_ROOM (ROOM_SIZE - 1)
/* A weapon's attached monsters strictly decrease in rank (is_weapon_usable only allows a monster
 * weaker than the last one attached), so one weapon can collect at most 14,13,...,2 = 13 of them.
 * The cap must not bite below that, because an attach it drops is silent: the monster is discarded
 * without ever becoming the weapon's limit, so the weapon stays stronger than the rules allow. */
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
    uint8_t must_complete_room;   /* the room before this one was avoided, so this one must be completed */
    uint8_t potion_used_this_room; /* this room has already lent the player a potion. Drinking a
                                      potion sets it, and drinking is what makes a room unavoidable,
                                      so completing a room is the only way it is ever cleared. */
    /** The room's cards engaged so far, in the order they were engaged. They leave the game when
     * the room is completed, which is why the room has to remember them: the game is won by
     * engaging the third card of a room the deck can no longer refill, and a room with a card
     * engaged can no longer be avoided. */
    uint8_t engaged[CARDS_TO_COMPLETE_ROOM];
    uint8_t engaged_count;
} game_state_t;

/* Builds a shuffled deck from the seed and deals the first room. A seed of 0 is treated as 1:
 * xorshift32 never leaves the state 0. */
void create_game(game_state_t *g, uint32_t seed);

/* Deals the first room from an exact deck order (testing/debugging, and what the shared scenarios
 * name). Decks shorter than a room are dealt short (room_length < ROOM_SIZE). */
void create_game_with_deck(game_state_t *g, const uint8_t *deck, uint8_t length);

/* The state, read from the rest of it, and never trusted to be in step with it:
 *
 * - the game is lost at 0 hit points, and won once the third card of a room is engaged and the deck
 *   cannot deal the next room;
 * - the score is the monsters left in the deck counted against the player, and a win pays the hit
 *   points left and forgives those monsters.
 *
 * Both are kept in the state as well, because the cartridge reads them from there, and every action
 * below writes them through. The tests pin that the stored fields and these functions never part
 * company. */
game_status_t game_status(const game_state_t *g);
int16_t game_score(const game_state_t *g);

/* The player may avoid only while the room is untouched: nothing of it engaged yet, and not twice
 * in a row. Engaging a card commits them to the room. */
int can_avoid(const game_state_t *g);

/* Avoid the room. Returns 0 on success, -1 when illegal: a card of the room is already engaged,
 * the previous room was avoided, or the game is over. */
int avoid_room(game_state_t *g);

/* Can the equipped weapon be used against this monster? */
int is_weapon_usable(const game_state_t *g, uint8_t monster);

/* Can the card at this index of the room be engaged? */
int can_engage_card(const game_state_t *g, uint8_t index);

/* Engage the room card at index (weapons: optionally use the equipped weapon). Returns 0 on
 * success, -1 when illegal. A monster asked to be fought with a weapon that cannot be used against
 * it is not refused: the player takes its full damage, which is the rule, and it is the user
 * interface that keeps a player from asking by refusing a worn out weapon before the engine is
 * reached. The engaged card leaves the room and joins the room's engagement list; completing the
 * room is the next action, not this one. */
int engage_card(game_state_t *g, uint8_t index, int use_weapon);

/* Is the room completed? That needs all three of its engaged cards and a deck that can deal the
 * next room: a room whose third card leaves nothing to deal is a win, not a room to complete. */
int can_complete_room(const game_state_t *g);

/* Complete the room: the engaged cards leave the game, the room's last card is kept and dealt LAST
 * in the next room, and CARDS_TO_COMPLETE_ROOM new cards are dealt in front of it. Returns 0 on
 * success, -1 when illegal. */
int complete_room(game_state_t *g);

/* The ABI, asserted where the cartridge's compiler can see it: the state's size, the widths the UIs
 * and the probe print, and a chain proving the published field offsets add up. See the header - it
 * is the one place those numbers are written down, and it is guarded so the host suites, which lay
 * the state out at 80 bytes, are not asked to agree. */
#include "scoundrel_abi.h"

#endif
