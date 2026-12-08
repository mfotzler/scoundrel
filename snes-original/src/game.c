/* Game: the dungeon and the player together, and what the player may do to them.
 *
 * Mirrors src/game/game.ts. The three actions hold nothing of their own: they read the game they are
 * given, hand the dungeon rules and the player rules the out parameter to write into, and keep no
 * game or dungeon local, which is the shape the 65816 assembler can address (see rules.h).
 */
#include "game.h"

void create_game(Deck shuffled_deck, Game *out) {
  /* The deck the first room is dealt from, named in a local the assembler can address: see rules.h. */
  Deck dealt_from = shuffled_deck;
  create_dungeon(dealt_from, &out->dungeon);
  create_player(&out->player);
  out->potion_drunk = false;
}

GameStatus game_status(Game game) {
  if (is_dead(game.player)) {
    return STATUS_LOST;
  }
  if (game.dungeon.engaged_length == ENGAGEMENTS_PER_ROOM &&
      !deck_can_draw(game.dungeon.deck, CARDS_DEALT_PER_ROOM)) {
    return STATUS_WON;
  }
  return STATUS_PLAYING;
}

bool game_can_avoid_room(Game game) {
  /* The rule's own condition, kept where the frame can address it: see rules.h. */
  volatile bool playing = game_status(game) == STATUS_PLAYING;
  return playing && can_avoid_room(game.dungeon);
}

Reason game_avoid_room(Game game, Game *next) {
  /* Being over is the game's own refusal; which avoid rule the room broke is the dungeon's to say. */
  if (game_status(game) != STATUS_PLAYING) {
    return REASON_GAME_IS_OVER;
  }

  *next = game;
  Reason reason = dungeon_avoid(game.dungeon, &next->dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  /* Avoiding a room starts the next one with a free potion. */
  next->potion_drunk = false;
  return REASON_OK;
}

bool game_can_engage_card(Game game, Card card) {
  /* The rule's own condition, kept where the frame can address it: see rules.h. */
  volatile bool playing = game_status(game) == STATUS_PLAYING;
  return playing && can_engage_card(game.dungeon, card);
}

Reason game_engage_card(Game game, Card card, bool use_weapon, Game *next) {
  /* Over is not a reason to refuse a card: the game being over is its own reason, and the user
   * interface has nothing to say about the room in that case. */
  if (game_status(game) != STATUS_PLAYING) {
    return REASON_GAME_IS_OVER;
  }
  if (!can_engage_card(game.dungeon, card)) {
    return REASON_CANNOT_ENGAGE_CARD;
  }

  *next = game;
  Reason reason = dungeon_engage(game.dungeon, card, &next->dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  switch (card_kind(card)) {
    case KIND_POTION:
      /* Only the first potion of a room heals. The rest are engaged and discarded. */
      if (!game.potion_drunk) {
        drink_potion(game.player, card, &next->player);
      }
      next->potion_drunk = true;
      break;
    case KIND_WEAPON:
      equip_weapon(game.player, card, &next->player);
      break;
    case KIND_MONSTER:
      fight_monster(game.player, card, use_weapon, &next->player);
      break;
  }

  return REASON_OK;
}

bool game_can_complete_room(Game game) {
  /* The rule's own condition, kept where the frame can address it: see rules.h. */
  volatile bool playing = game_status(game) == STATUS_PLAYING;
  return playing && can_complete_room(game.dungeon);
}

Reason game_complete_room(Game game, Game *next) {
  if (!game_can_complete_room(game)) {
    return game_status(game) != STATUS_PLAYING ? REASON_GAME_IS_OVER : REASON_CANNOT_COMPLETE_ROOM;
  }

  *next = game;
  Reason reason = dungeon_complete(game.dungeon, &next->dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  /* The engaged cards leave the game, and the next room's potion is free. */
  next->potion_drunk = false;
  return REASON_OK;
}

/* Winning pays the hit points left and forgives the deck's leftovers; only a
 * loss pays for the monsters still sitting in the dungeon deck. */
int score(Game game) {
  int monsters = 0;
  size_t index;
  volatile GameStatus status = game_status(game);
  if (status != STATUS_WON) {
    for (index = 0; index < game.dungeon.deck.length; index++) {
      Card card = game.dungeon.deck.cards[index];
      if (card_kind(card) == KIND_MONSTER) {
        monsters += (int) card_value(card);
      }
    }
  }
  int prize = status == STATUS_WON ? (int) game.player.health : 0;
  return prize - monsters;
}
