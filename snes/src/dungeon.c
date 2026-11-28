#include "dungeon.h"

Dungeon create_dungeon(Deck deck) {
  Card room[ROOM_SIZE];
  Deck remaining = deck_draw(deck, ROOM_SIZE, room);

  Dungeon dungeon;
  dungeon.deck = remaining;
  /* A deck that cannot deal a full room deals the room it has, which is how the game ends. */
  size_t dealt = deck.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    dungeon.room[index] = room[index];
  }
  dungeon.room_length = dealt;
  dungeon.engaged_length = 0;
  dungeon.last_room_avoided = false;
  return dungeon;
}

bool can_avoid_room(Dungeon dungeon) { return !dungeon.last_room_avoided; }

Reason dungeon_avoid(Dungeon dungeon, Dungeon *next) {
  if (!can_avoid_room(dungeon)) {
    return REASON_ROOM_ALREADY_AVOIDED;
  }

  /* The room's cards go to the bottom of the deck, keeping the order they were dealt in, and a new
   * room is dealt from the top. */
  Deck refilled = deck_put_bottom(dungeon.deck, dungeon.room, dungeon.room_length);
  Card room[ROOM_SIZE];
  Deck remaining = deck_draw(refilled, ROOM_SIZE, room);

  Dungeon avoided;
  avoided.deck = remaining;
  size_t dealt = refilled.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    avoided.room[index] = room[index];
  }
  avoided.room_length = dealt;
  avoided.engaged_length = 0;
  avoided.last_room_avoided = true;

  *next = avoided;
  return REASON_OK;
}

bool can_engage_card(Dungeon dungeon, Card card) {
  if (dungeon.engaged_length >= ENGAGEMENTS_PER_ROOM) {
    return false;
  }
  size_t index;
  for (index = 0; index < dungeon.room_length; index++) {
    if (is_same_card(dungeon.room[index], card)) {
      return true;
    }
  }
  return false;
}

Reason dungeon_engage(Dungeon dungeon, Card card, Dungeon *next) {
  if (!can_engage_card(dungeon, card)) {
    return REASON_CANNOT_ENGAGE_CARD;
  }

  Dungeon engaged = dungeon;
  engaged.engaged[engaged.engaged_length] = card;
  engaged.engaged_length = dungeon.engaged_length + 1;

  /* The room keeps its order, and the cards after the engaged one shift down: the user interface
   * labels the room by position, so the labels move with them. */
  size_t kept = 0;
  size_t index;
  for (index = 0; index < dungeon.room_length; index++) {
    if (!is_same_card(dungeon.room[index], card)) {
      engaged.room[kept++] = dungeon.room[index];
    }
  }
  engaged.room_length = kept;

  *next = engaged;
  return REASON_OK;
}

bool can_complete_room(Dungeon dungeon) {
  return dungeon.engaged_length == ENGAGEMENTS_PER_ROOM &&
         deck_can_draw(dungeon.deck, CARDS_DEALT_PER_ROOM);
}

Reason dungeon_complete(Dungeon dungeon, Dungeon *next) {
  if (!can_complete_room(dungeon)) {
    return REASON_CANNOT_COMPLETE_ROOM;
  }

  /* The engaged cards leave the game, the last card of the room is kept, and the new cards are
   * dealt alongside it. The kept card is dealt last, which is what keeps it the last card of the
   * room, and lifts the avoid restriction with the new room. */
  Card kept_card = dungeon.room[dungeon.room_length - 1];
  Card dealt_cards[CARDS_DEALT_PER_ROOM];
  Deck remaining = deck_draw(dungeon.deck, CARDS_DEALT_PER_ROOM, dealt_cards);

  Dungeon completed;
  completed.deck = remaining;
  size_t dealt = dungeon.deck.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    completed.room[index] = dealt_cards[index];
  }
  completed.room[dealt] = kept_card;
  completed.room_length = dealt + 1;
  completed.engaged_length = 0;
  completed.last_room_avoided = false;

  *next = completed;
  return REASON_OK;
}
