#include "game.h"

Game create_game(Deck shuffled_deck) {
  Game game;
  game.dungeon = create_dungeon(shuffled_deck);
  game.player = create_player();
  game.potion_drunk = false;
  return game;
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
  return game_status(game) == STATUS_PLAYING && can_avoid_room(game.dungeon);
}

Reason game_avoid_room(Game game, Game *next) {
  if (!game_can_avoid_room(game)) {
    return game_status(game) != STATUS_PLAYING ? REASON_GAME_IS_OVER : REASON_ROOM_ALREADY_AVOIDED;
  }

  Dungeon dungeon;
  Reason reason = dungeon_avoid(game.dungeon, &dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  /* Avoiding a room starts the next one with a free potion. */
  Game avoided = game;
  avoided.dungeon = dungeon;
  avoided.potion_drunk = false;

  *next = avoided;
  return REASON_OK;
}

bool game_can_engage_card(Game game, Card card) {
  return game_status(game) == STATUS_PLAYING && can_engage_card(game.dungeon, card);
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

  Dungeon dungeon;
  Reason reason = dungeon_engage(game.dungeon, card, &dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  Game engaged = game;
  engaged.dungeon = dungeon;
  switch (card_kind(card)) {
    case KIND_POTION:
      /* Only the first potion of a room heals. The rest are engaged and discarded. */
      if (!game.potion_drunk) {
        drink_potion(game.player, card, &engaged.player);
      }
      engaged.potion_drunk = true;
      break;
    case KIND_WEAPON:
      engaged.player = equip_weapon(game.player, card);
      break;
    case KIND_MONSTER:
      fight_monster(game.player, card, use_weapon, &engaged.player);
      break;
  }

  *next = engaged;
  return REASON_OK;
}

bool game_can_complete_room(Game game) {
  return game_status(game) == STATUS_PLAYING && can_complete_room(game.dungeon);
}

Reason game_complete_room(Game game, Game *next) {
  if (!game_can_complete_room(game)) {
    return game_status(game) != STATUS_PLAYING ? REASON_GAME_IS_OVER : REASON_CANNOT_COMPLETE_ROOM;
  }

  Dungeon dungeon;
  Reason reason = dungeon_complete(game.dungeon, &dungeon);
  if (reason != REASON_OK) {
    return reason;
  }

  /* The engaged cards leave the game, and the next room's potion is free. */
  Game completed = game;
  completed.dungeon = dungeon;
  completed.potion_drunk = false;

  *next = completed;
  return REASON_OK;
}

int score(Game game) {
  int monsters = 0;
  size_t index;
  for (index = 0; index < game.dungeon.deck.length; index++) {
    Card card = game.dungeon.deck.cards[index];
    if (card_kind(card) == KIND_MONSTER) {
      monsters += (int) card_value(card);
    }
  }
  int prize = game_status(game) == STATUS_WON ? (int) game.player.health : 0;
  return prize - monsters;
}
