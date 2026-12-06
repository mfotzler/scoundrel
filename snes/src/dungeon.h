/* Dungeon: a room of cards dealt from the top of the deck, avoided, or completed by engaging 3 of
 * its 4 cards.
 *
 * Mirrors src/game/dungeon.ts. Card effects are out of scope here: engaging a card only records
 * that it was engaged.
 */
#ifndef SCOUNDREL_DUNGEON_H
#define SCOUNDREL_DUNGEON_H

#include <stdbool.h>
#include <stddef.h>

#include "cards.h"
#include "deck.h"
#include "rules.h"

/** A room is this many cards dealt from the top of the deck. */
#define ROOM_SIZE 4
/** Engaging this many of the room's cards completes the room. */
#define ENGAGEMENTS_PER_ROOM 3
/** A completed room keeps its last card, so only this many cards are dealt anew. */
#define CARDS_DEALT_PER_ROOM (ROOM_SIZE - 1)

/** The dungeon: the deck, the room in play, what has been engaged, and the avoid restriction. */
typedef struct {
  Deck deck;
  /** The cards of the room in play, in the order they were dealt, minus those already engaged. The
   * user interface labels them by position, and the positions shift down as cards are engaged. */
  Card room[ROOM_SIZE];
  size_t room_length;
  /** Room cards engaged so far, in the order they were engaged. */
  Card engaged[ENGAGEMENTS_PER_ROOM];
  size_t engaged_length;
  /** The player may not avoid two rooms in a row, nor a room they already engaged a card of. */
  bool last_room_avoided;
} Dungeon;

/** Deals the room of 4 cards from the top of a shuffled deck. */
void create_dungeon(Deck deck, Dungeon *out);

/** The player may not avoid a room after avoiding one, nor after engaging a card of it. */
bool can_avoid_room(Dungeon dungeon);
Reason dungeon_avoid(Dungeon dungeon, Dungeon *next);

/** Only the cards of the room in play can be engaged, and only 3 of them. */
bool can_engage_card(Dungeon dungeon, Card card);
Reason dungeon_engage(Dungeon dungeon, Card card, Dungeon *next);

/** A room is completed by engaging exactly 3 of its cards, and the next room needs enough cards
 * left in the deck to deal. Engaging 3 of them means the room has a card left to keep. */
bool can_complete_room(Dungeon dungeon);
Reason dungeon_complete(Dungeon dungeon, Dungeon *next);

#endif /* SCOUNDREL_DUNGEON_H */
