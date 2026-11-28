/* Cartridge shell: the screen, the pad, and the text the rules leave behind.
 *
 * This is the only place the port touches the hardware, and the only one that may include
 * pvsneslib.h. The rules module says what happened and why an action was refused; turning a card, a
 * refusal id and a score into a screen is the work below. Text is what the cartridge prints until
 * the card tiles are drawn (research/port-plan.md, task 4), so the console font is the UI today,
 * and every line of it has to fit the 32 columns of a 256 pixel wide screen.
 *
 * The state lives in the statics below rather than on the stack: a game is an aggregate the size of
 * the deck, and the cartridge keeps its aggregates where the assembler can address them.
 *
 * The toolchain compiles the sources next to themselves and links in the directory it is run from, so
 * the Makefile stages this file as build/rom/src/cart/main.c next to the rules it includes (see
 * snes.mk), which is the only build this file has.
 */
#include <snes.h>

#include <stdio.h>

#include "../game.h"

/** A message is a card of text plus a little more, and a line of text is 32 columns: the two checks
 * below are what say so, and CARD_TEXT_SIZE is where "queen of diamonds" fits with room to spare. */
#define MESSAGE_SIZE 33
#define TEXT_COLUMNS 32
SCOUNDREL_STATIC_ASSERT(a_card_fits_in_a_message, CARD_TEXT_SIZE < MESSAGE_SIZE);
SCOUNDREL_STATIC_ASSERT(a_message_fits_the_screen, MESSAGE_SIZE - 1 <= TEXT_COLUMNS);

#define TITLE_ROW 0
#define HEADER_ROW 2
#define FIRST_CARD_ROW 4
#define FIRST_ENGAGED_ROW 9
#define HEALTH_ROW 13
#define WEAPON_ROW 14
#define ATTACHED_ROW 15
#define DECK_ROW 16
#define FIRST_MESSAGE_ROW 17
#define FIRST_LEGEND_ROW 20

/** The seed the first shuffle starts from. Nothing on the cartridge says a time, and the deck order
 * is what the player sees, so one seed per game, stepped forward on every new game. */
#define FIRST_SEED 0x1234u

static uint16_t seed;
static Game game;
/** What the next action writes into, and what the screen becomes when the action is allowed. */
static Game next;
static size_t cursor;
static char first[MESSAGE_SIZE];
static char second[MESSAGE_SIZE];

/** The rules module refuses an action with an id, and this is where an id becomes a line of text. */
static const char *reason_text(Reason reason) {
  switch (reason) {
    case REASON_OK:
      return " ";
    case REASON_ROOM_ALREADY_AVOIDED:
      return "no avoiding twice in a row";
    case REASON_CANNOT_ENGAGE_CARD:
      return "that card is not in the room";
    case REASON_CANNOT_COMPLETE_ROOM:
      return "engage 3 cards of the room first";
    case REASON_GAME_IS_OVER:
      return "the game is over";
  }
  return " ";
}

/** A card as the player reads it, which is the name the rules already have for it. */
static void card_text(Card card, char out[CARD_TEXT_SIZE]) { format_card(card, out); }

/** The room, what was engaged from it, and what the last action did or why it was refused. */
static void draw(void) {
  GameStatus status = game_status(game);
  consoleDrawText(0, TITLE_ROW, "SCOUNDREL");
  consoleDrawText(0, HEADER_ROW, "%s",
                  status == STATUS_PLAYING   ? "the room in play"
                  : (status == STATUS_WON ? "you won the deck" : "you lost the deck"));

  size_t index;
  for (index = 0; index < game.dungeon.room_length; index++) {
    char card[CARD_TEXT_SIZE];
    card_text(game.dungeon.room[index], card);
    consoleDrawText(2, FIRST_CARD_ROW + index, "%s%s", index == cursor ? ">" : " ", card);
  }
  for (index = game.dungeon.room_length; index < ROOM_SIZE; index++) {
    consoleDrawText(2, FIRST_CARD_ROW + index, " ");
  }

  for (index = 0; index < game.dungeon.engaged_length; index++) {
    char engaged[CARD_TEXT_SIZE];
    card_text(game.dungeon.engaged[index], engaged);
    consoleDrawText(2, FIRST_ENGAGED_ROW + index, "engaged %s", engaged);
  }
  for (index = game.dungeon.engaged_length; index < ENGAGEMENTS_PER_ROOM; index++) {
    consoleDrawText(2, FIRST_ENGAGED_ROW + index, " ");
  }

  consoleDrawText(0, HEALTH_ROW, "health %d of %d", (int) game.player.health, MAX_HEALTH);
  if (weapon_is_equipped(game.player.weapon)) {
    char weapon[CARD_TEXT_SIZE];
    card_text(game.player.weapon.card, weapon);
    consoleDrawText(0, WEAPON_ROW, "weapon %s", weapon);
    consoleDrawText(0, ATTACHED_ROW, "%d monster attached", (int) game.player.weapon.attached_length);
  } else {
    consoleDrawText(0, WEAPON_ROW, "weapon nothing equipped");
    consoleDrawText(0, ATTACHED_ROW, " ");
  }
  consoleDrawText(0, DECK_ROW, "%d cards left in the deck", (int) game.dungeon.deck.length);

  /* A finished game has no actions left, so the message lines become its score screen. */
  if (status == STATUS_PLAYING) {
    consoleDrawText(0, FIRST_MESSAGE_ROW, "%s", first);
    consoleDrawText(0, FIRST_MESSAGE_ROW + 1, "%s", second);
  } else {
    consoleDrawText(0, FIRST_MESSAGE_ROW, "score %d", score(game));
    consoleDrawText(0, FIRST_MESSAGE_ROW + 1,
                    status == STATUS_WON ? "the deck is dealt out, health counts"
                                         : "the monsters left in the deck count");
  }

  consoleDrawText(0, FIRST_LEGEND_ROW, "left right pick a card");
  consoleDrawText(0, FIRST_LEGEND_ROW + 1, "a engage  b avoid  x next room");
  consoleDrawText(0, FIRST_LEGEND_ROW + 2, "y or start new game");
}

/** What engaging a card did to the player. The terminal version printed a line of this for every
 * card, and a line of it is what the cartridge keeps: the healing, the weapon, the damage. */
static void describe(const Game *before, const Game *after, Card card) {
  snprintf(second, MESSAGE_SIZE, " ");
  switch (card_kind(card)) {
    case KIND_POTION:
      if (before->potion_drunk) {
        snprintf(first, MESSAGE_SIZE, "the room drank a potion already");
        return;
      }
      if ((int) after->player.health > (int) before->player.health) {
        snprintf(first, MESSAGE_SIZE, "you heal %d",
                 (int) after->player.health - (int) before->player.health);
        return;
      }
      snprintf(first, MESSAGE_SIZE, "you are already at full health");
      return;
    case KIND_WEAPON: {
      char weapon[CARD_TEXT_SIZE];
      card_text(card, weapon);
      snprintf(first, MESSAGE_SIZE, "you equip %s", weapon);
      return;
    }
    case KIND_MONSTER: {
      snprintf(first, MESSAGE_SIZE, "you take %d damage",
               (int) before->player.health - (int) after->player.health);
      if (after->player.weapon.attached_length > before->player.weapon.attached_length) {
        char monster[CARD_TEXT_SIZE];
        card_text(card, monster);
        snprintf(second, MESSAGE_SIZE, "%s hangs on your weapon", monster);
      }
      return;
    }
  }
  snprintf(first, MESSAGE_SIZE, " ");
}

/** Starts a game out of a fresh shuffle, which is the only way the cartridge has of shuffling. */
static void new_game(void) {
  seed = (uint16_t) (seed + 1u);
  Rng rng = rng_of(seed);
  Deck shuffled;
  build_shuffled_deck(&rng, &shuffled);
  create_game(shuffled, &game);
}

int main(void) {
  consoleInitDefaultText(0);
  bgSetGfxPtr(0, 0x3000);
  bgSetMapPtr(0, 0x6800, SC_32x32);
  setMode(BG_MODE1, 0);
  bgSetDisable(1);
  bgSetDisable(2);

  seed = FIRST_SEED;
  cursor = 0;
  new_game();
  snprintf(first, MESSAGE_SIZE, "engage 3 cards of the room");
  snprintf(second, MESSAGE_SIZE, "then take the next room");

  setScreenOn();
  draw();

  for (;;) {
    WaitForVBlank();
    uint16_t pressed = padsDown(0);
    if (pressed == 0) {
      continue;
    }

    const char *refusal = " ";
    if ((pressed & KEY_Y) != 0 || (pressed & KEY_START) != 0) {
      new_game();
      cursor = 0;
      snprintf(first, MESSAGE_SIZE, "a fresh shuffle");
      snprintf(second, MESSAGE_SIZE, " ");
    } else if ((pressed & KEY_RIGHT) != 0) {
      cursor = cursor + 1 >= game.dungeon.room_length ? 0 : cursor + 1;
    } else if ((pressed & KEY_LEFT) != 0) {
      if (game.dungeon.room_length > 0) {
        cursor = cursor == 0 ? game.dungeon.room_length - 1 : cursor - 1;
      }
    } else if ((pressed & KEY_A) != 0) {
      /* The cartridge always offers the weapon, and the rules are what say whether it can be used
       * against this monster. What it could not be used against is a line of the message. */
      Card card = game.dungeon.room[cursor];
      Reason reason = game_engage_card(game, card, true, &next);
      if (reason != REASON_OK) {
        refusal = reason_text(reason);
      } else {
        describe(&game, &next, card);
        game = next;
      }
    } else if ((pressed & KEY_B) != 0) {
      Reason reason = game_avoid_room(game, &next);
      if (reason != REASON_OK) {
        refusal = reason_text(reason);
      } else {
        game = next;
        snprintf(first, MESSAGE_SIZE, "the room goes to the bottom of the deck");
        snprintf(second, MESSAGE_SIZE, " ");
      }
    } else if ((pressed & KEY_X) != 0) {
      Reason reason = game_complete_room(game, &next);
      if (reason != REASON_OK) {
        refusal = reason_text(reason);
      } else {
        game = next;
        snprintf(first, MESSAGE_SIZE, "a new room, and a free potion");
        snprintf(second, MESSAGE_SIZE, " ");
      }
    }

    if (refusal[0] != ' ') {
      snprintf(first, MESSAGE_SIZE, "%s", refusal);
      snprintf(second, MESSAGE_SIZE, " ");
    }
    if (game.dungeon.room_length > 0 && cursor >= game.dungeon.room_length) {
      cursor = game.dungeon.room_length - 1;
    }
    draw();
  }

  return 0;
}
