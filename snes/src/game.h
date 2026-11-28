/* Game: the dungeon and the player together, what engaging a card does to them, when the game is
 * won or lost, and the final score.
 *
 * Mirrors src/game/game.ts.
 */
#ifndef SCOUNDREL_GAME_H
#define SCOUNDREL_GAME_H

#include <stdbool.h>
#include <stddef.h>

#include "cards.h"
#include "deck.h"
#include "dungeon.h"
#include "player.h"
#include "rules.h"

/** The game is won when the deck cannot deal the next room, and lost at 0 hit points. */
typedef enum { STATUS_PLAYING, STATUS_WON, STATUS_LOST } GameStatus;

typedef struct {
  Dungeon dungeon;
  Player player;
  /** Only one potion is consumed per room; a second one in the same room is discarded instead. */
  bool potion_drunk;
} Game;

/** A game starts with a shuffled deck, a healthy player and nothing drunk. */
Game create_game(Deck shuffled_deck);

/** The game is lost at 0 hit points, won when the deck cannot deal the next room. */
GameStatus game_status(Game game);

/** The player may only act while the game is still being played. */
bool game_can_avoid_room(Game game);
Reason game_avoid_room(Game game, Game *next);
bool game_can_engage_card(Game game, Card card);
/** Engages one of the room's cards and applies its effect: the first potion of a room heals, a
 * weapon is equipped, a monster deals damage, and the weapon asked for is used on it if the weapon
 * can be used against that monster. */
Reason game_engage_card(Game game, Card card, bool use_weapon, Game *next);
bool game_can_complete_room(Game game);
/** The engaged cards leave the game, a new room is dealt and the next potion is free. */
Reason game_complete_room(Game game, Game *next);

/** The monsters left in the deck count against the player, and winning rewards them with their
 * remaining hit points. */
int score(Game game);

#endif /* SCOUNDREL_GAME_H */
