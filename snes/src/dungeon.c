/* Dungeon: a room of cards dealt from the top of the deck, avoided, or completed by engaging 3 of
 * its 4 cards.
 *
 * Every transition here reads the dungeon it is given and writes the next one into its out
 * parameter, and holds no dungeon of its own: a local dungeon on top of the dungeon parameter is
 * more stack frame than the 65816 assembler can address, and TOOLCHAIN.md records the assembler
 * error that said so.
 */
#include "dungeon.h"

void create_dungeon(Deck deck, Dungeon *out) {
  Card room[ROOM_SIZE];
  Deck remaining;
  deck_draw(deck, ROOM_SIZE, room, &remaining);

  out->deck = remaining;
  /* A deck that cannot deal a full room deals the room it has, which is how the game ends. */
  size_t dealt = deck.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    out->room[index] = room[index];
  }
  out->room_length = dealt;
  out->engaged_length = 0;
  out->last_room_avoided = false;
}

bool can_avoid_room(Dungeon dungeon) {
  /* The flags the rules are about, kept where the frame can address them: see rules.h. */
  volatile bool avoided = dungeon.last_room_avoided;
  volatile bool engaged = dungeon.engaged_length != 0;
  return !avoided && !engaged;
}

Reason dungeon_avoid(Dungeon dungeon, Dungeon *next) {
  if (!can_avoid_room(dungeon)) {
    return dungeon.engaged_length != 0 ? REASON_ROOM_ALREADY_ENGAGED : REASON_ROOM_ALREADY_AVOIDED;
  }

  /* The room's cards go to the bottom of the deck, keeping the order they were dealt in, and a new
   * room is dealt from the top. */
  Deck refilled;
  deck_put_bottom(dungeon.deck, dungeon.room, dungeon.room_length, &refilled);
  Card room[ROOM_SIZE];
  Deck remaining;
  deck_draw(refilled, ROOM_SIZE, room, &remaining);

  next->deck = remaining;
  size_t dealt = refilled.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    next->room[index] = room[index];
  }
  next->room_length = dealt;
  next->engaged_length = 0;
  next->last_room_avoided = true;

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

  /* The deck, the room and the engagements so far carry over as they are: only the card added to the
   * engagements, and the room with the engaged card taken out of it, are written below. */
  *next = dungeon;
  next->engaged[dungeon.engaged_length] = card;
  next->engaged_length = dungeon.engaged_length + 1;

  /* The room keeps its order, and the cards after the engaged one shift down: the user interface
   * labels the room by position, so the labels move with them. */
  size_t kept = 0;
  size_t index;
  for (index = 0; index < dungeon.room_length; index++) {
    if (!is_same_card(dungeon.room[index], card)) {
      next->room[kept++] = dungeon.room[index];
    }
  }
  next->room_length = kept;

  return REASON_OK;
}

bool can_complete_room(Dungeon dungeon) {
  /* The rule's own condition, kept where the frame can address it: see rules.h. */
  volatile bool three_engaged = dungeon.engaged_length == ENGAGEMENTS_PER_ROOM;
  return three_engaged && deck_can_draw(dungeon.deck, CARDS_DEALT_PER_ROOM);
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
  Deck remaining;
  deck_draw(dungeon.deck, CARDS_DEALT_PER_ROOM, dealt_cards, &remaining);

  next->deck = remaining;
  size_t dealt = dungeon.deck.length - remaining.length;
  size_t index;
  for (index = 0; index < dealt; index++) {
    next->room[index] = dealt_cards[index];
  }
  next->room[dealt] = kept_card;
  next->room_length = dealt + 1;
  next->engaged_length = 0;
  next->last_room_avoided = false;

  return REASON_OK;
}
