/* Cartridge shell: the tiles, the pad, and the text the rules leave behind.
 *
 * This is the only place the port touches the hardware, and the only one that may include
 * pvsneslib.h. The rules module says what happened and why an action was refused; turning a card,
 * a refusal id and a score into a screen of tiles is the work below. The tiles themselves are
 * drawn in snes/art/tiles.txt and generated into tiles.h (node snes/tools/tiles.mjs); what follows
 * only lays them out.
 *
 * One screen of tiles, one palette, one map: BG1 in mode 1 is 8x8 tiles in 16 colors, and the
 * whole game is drawn there. Tile addresses are the layout the toolchain's examples use (the
 * breakout demo is what TOOLCHAIN.md measured): the 32x32 map at VRAM word 0x0000, the tiles at
 * 0x1000. The map is rebuilt every frame from the rules and DMA'd during vblank.
 *
 * The state lives in the statics below rather than on the stack: a game is an aggregate the size
 * of the deck, and a frame that is named by its locals but reads a Game handed to it by value is
 * what the assembler cannot encode (TOOLCHAIN.md). Nothing below takes a Game as a parameter; the
 * small helpers that have no locals of their own name their field in a volatile local, which is
 * what gives them a frame to address it through.
 *
 * The toolchain compiles the sources next to themselves and links in the directory it is run from,
 * so the Makefile stages this file and tiles.h as build/rom/src/cart/ next to the rules they
 * include (see snes.mk), which is the only build this file has.
 */
#include <snes.h>

#include <stdio.h>

#include "../game.h"
#include "tiles.h"

/** A message is a card of text plus a little more, and a line of tiles is 32 columns: the two
 * checks below are what say so, and CARD_TEXT_SIZE is where "queen of diamonds" fits with room. */
#define MESSAGE_SIZE 33
#define TEXT_COLUMNS 32
SCOUNDREL_STATIC_ASSERT(a_card_fits_in_a_message, CARD_TEXT_SIZE < MESSAGE_SIZE);
SCOUNDREL_STATIC_ASSERT(a_message_fits_the_screen, MESSAGE_SIZE - 1 <= TEXT_COLUMNS);

/** The rows of the screen: title, status, the room, a cursor, what was engaged, two lines of
 * message, the player's own state, and the pad's legend at the bottom. */
#define TITLE_ROW 0
#define STATUS_ROW 1
#define ROOM_TOP_ROW 2
#define CURSOR_ROW 7
#define ENGAGED_TOP_ROW 8
#define ENGAGED_TEXT_ROW 11
#define FIRST_MESSAGE_ROW 13
#define SECOND_MESSAGE_ROW 14
#define HEALTH_ROW 16
#define WEAPON_ROW 17
#define ATTACHED_ROW 18
#define DECK_ROW 19
#define FIRST_LEGEND_ROW 29

/** A card is five tiles tall and four wide, with one column between cards. */
#define CARD_HEIGHT 5
#define CARD_WIDTH 4
#define CARD_GAP 5
/** Where the four suits' 16x16 icons are, as four tiles each. */
static const uint16_t suit_tiles[SUIT_SPADES + 1][4] = {
  {TILE_CLUB0, TILE_CLUB1, TILE_CLUB2, TILE_CLUB3},
  {TILE_DIAMOND0, TILE_DIAMOND1, TILE_DIAMOND2, TILE_DIAMOND3},
  {TILE_HEART0, TILE_HEART1, TILE_HEART2, TILE_HEART3},
  {TILE_SPADE0, TILE_SPADE1, TILE_SPADE2, TILE_SPADE3},
};

SCOUNDREL_STATIC_ASSERT(a_room_has_room_for_its_cards,
                        ROOM_SIZE * CARD_GAP - CARD_GAP <= TEXT_COLUMNS);
SCOUNDREL_STATIC_ASSERT(engaged_cards_fit_the_screen,
                        ENGAGEMENTS_PER_ROOM * CARD_GAP - CARD_GAP <= TEXT_COLUMNS);
SCOUNDREL_STATIC_ASSERT(health_pips_fit_on_the_screen, MAX_HEALTH <= TEXT_COLUMNS - 12);
SCOUNDREL_STATIC_ASSERT(a_rank_label_is_tiles, CARD_RANK_TEXT_SIZE >= 3);

/** Which palette a tile is drawn in: text and frames are white in palette 0, where '+' is blue
 * and '*' is green; hearts are red in palette 1; diamonds are orange in palette 2; and the cursor
 * is yellow in palette 3. */
#define PALETTE_TEXT 0
#define PALETTE_HEARTS 1
#define PALETTE_DIAMONDS 2
#define PALETTE_CURSOR 3

/** The seed the first shuffle starts from. Nothing on the cartridge says a time, and the deck order
 * is what the player sees, so one seed per game, stepped forward on every new game. */
#define FIRST_SEED 0x1234u

/** The map and the tiles, in the layout the toolchain's examples use: TOOLCHAIN.md. */
#define MAP_VRAM 0x0000
#define TILES_VRAM 0x1000
#define MAP_SIZE (32 * 32)

static uint16_t seed;
static Game game;
/** What the next action writes into, and what the screen becomes when the action is allowed. */
static Game next;
static uint16_t tile_map[MAP_SIZE];
static size_t cursor;
static char first[MESSAGE_SIZE];
static char second[MESSAGE_SIZE];

/** The rules module refuses an action with an id, and this is where an id becomes a line of text. */
static const char *reason_text(Reason reason) {
  switch (reason) {
    case REASON_OK:
      return "";
    case REASON_ROOM_ALREADY_AVOIDED:
      return "no avoiding twice in a row";
    case REASON_ROOM_ALREADY_ENGAGED:
      return "you engaged a card of the room";
    case REASON_CANNOT_ENGAGE_CARD:
      return "that card is not in the room";
    case REASON_CANNOT_COMPLETE_ROOM:
      return "engage 3 cards of the room first";
    case REASON_GAME_IS_OVER:
      return "the game is over";
  }
  return "";
}

/** A card as the player reads it, which is the name the rules already have for it. */
static void card_text(Card card, char out[CARD_TEXT_SIZE]) { format_card(card, out); }

static Suit suit_of(Card card) {
  /* Without a local of its own this function has no frame to read its parameter through. */
  const volatile Card reading = card;
  return (Suit)(reading >> 4);
}

/** One screen cell: a tile, drawn in a palette. */
static void map_at(size_t row, size_t column) {
  const volatile size_t where = row * 32 + column;
  tile_map[where] = 0;
}

static void put(size_t row, size_t column, uint16_t tile, uint8_t palette) {
  if (column < 32 && row < 32) {
    tile_map[row * 32 + column] = (uint16_t)(tile | (uint16_t)(palette << 10));
  }
}

static void blank(void) {
  size_t at;
  for (at = 0; at < MAP_SIZE; at++) {
    tile_map[at] = 0;
  }
}

/** Text is drawn from its ASCII code, which is where the font's tiles are. Lowercase letters are
 * drawn as the capitals this font has. */
static void put_char(size_t row, size_t column, char character, uint8_t palette) {
  uint16_t tile = (uint8_t)(character >= 'a' && character <= 'z'
                              ? character - ('a' - 'A')
                              : character);
  if (tile < ' ' || tile == 127) {
    tile = TILE_SPACE;
  }
  put(row, column, tile, palette);
}

static void text(size_t row, size_t column, const char *message) {
  size_t at;
  for (at = 0; at < TEXT_COLUMNS && message[at] != '\0'; at++) {
    put_char(row, column + at, message[at], PALETTE_TEXT);
  }
}

/** Two digits, right-justified in the two cells that end at the column given. */
static void digits(size_t row, size_t column, long number) {
  char label[8];
  snprintf(label, sizeof(label), "%ld", number);
  size_t width = 0;
  while (label[width] != '\0') {
    width++;
  }
  while (width > 0) {
    put_char(row, column--, label[--width], PALETTE_TEXT);
  }
}

/** The room, what was engaged from it, and what the last action did or why it was refused. */
static void draw_card(size_t top, size_t left, Card card) {
  char number[CARD_RANK_TEXT_SIZE];
  const Suit suit = suit_of(card);
  put(top, left, TILE_FRAME_TL, PALETTE_TEXT);
  put(top, left + 1, TILE_FRAME_TOP, PALETTE_TEXT);
  put(top, left + 2, TILE_FRAME_TOP, PALETTE_TEXT);
  put(top, left + 3, TILE_FRAME_TR, PALETTE_TEXT);
  rank_label(card_rank(card), number);
  size_t at = 0;
  while (number[at] != '\0' && at < 2) {
    put(top + 1, left + 1 + at, number[at], PALETTE_TEXT);
    at++;
  }
  for (; at < 2; at++) {
    map_at(top + 1, left + 1 + at);
  }
  const uint16_t *icon = suit_tiles[suit];
  const uint8_t palette =
    suit == SUIT_HEARTS
      ? PALETTE_HEARTS
      : (suit == SUIT_DIAMONDS ? PALETTE_DIAMONDS : PALETTE_TEXT);
  put(top + 2, left + 1, icon[0], palette);
  put(top + 2, left + 2, icon[1], palette);
  put(top + 3, left + 1, icon[2], palette);
  put(top + 3, left + 2, icon[3], palette);
  map_at(top + 1, left);
  map_at(top + 1, left + 3);
  map_at(top + 4, left + 1);
  map_at(top + 4, left + 2);
  put(top + 2, left, TILE_FRAME_LEFT, PALETTE_TEXT);
  put(top + 3, left, TILE_FRAME_LEFT, PALETTE_TEXT);
  put(top + 2, left + 3, TILE_FRAME_RIGHT, PALETTE_TEXT);
  put(top + 3, left + 3, TILE_FRAME_RIGHT, PALETTE_TEXT);
  put(top + 4, left, TILE_FRAME_BL, PALETTE_TEXT);
  put(top + 4, left + 1, TILE_FRAME_BOTTOM, PALETTE_TEXT);
  put(top + 4, left + 2, TILE_FRAME_BOTTOM, PALETTE_TEXT);
  put(top + 4, left + 3, TILE_FRAME_BR, PALETTE_TEXT);
}

static void health_pip(size_t row, size_t column, bool full) {
  put(row, column, full ? TILE_HEALTH_FULL : TILE_HEALTH_EMPTY, PALETTE_HEARTS);
}

/** How far the cursor can walk: the room's own cards, which is fewer once some are engaged. */
static size_t room_length(void) {
  return game.dungeon.room_length;
}

static size_t next_room(size_t card) {
  return card + 1 >= room_length() ? 0 : card + 1;
}

static void draw(void) {
  GameStatus status = game_status(game);
  blank();
  text(TITLE_ROW, (TEXT_COLUMNS - 9) / 2, "SCOUNDREL");
  text(STATUS_ROW, 0,
       status == STATUS_PLAYING
         ? "the room in play"
         : (status == STATUS_WON ? "you won the deck" : "you lost the deck"));

  size_t index;
  for (index = 0; index < ROOM_SIZE; index++) {
    size_t left = 1 + index * CARD_GAP;
    if (index < game.dungeon.room_length) {
      draw_card(ROOM_TOP_ROW, left, game.dungeon.room[index]);
    } else {
      size_t row;
      for (row = 0; row < CARD_HEIGHT; row++) {
        size_t column;
        for (column = 0; column < CARD_WIDTH; column++) {
          map_at(ROOM_TOP_ROW + row, left + column);
        }
      }
    }
  }
  if (game.dungeon.room_length > 0) {
    put(CURSOR_ROW, 1 + cursor * CARD_GAP + 1, TILE_CURSOR, PALETTE_CURSOR);
  }

  for (index = 0; index < ENGAGEMENTS_PER_ROOM; index++) {
    size_t left = 1 + index * CARD_GAP;
    if (index < game.dungeon.engaged_length) {
      draw_card(ENGAGED_TOP_ROW, left, game.dungeon.engaged[index]);
    } else {
      size_t row;
      for (row = 0; row < CARD_HEIGHT; row++) {
        size_t column;
        for (column = 0; column < CARD_WIDTH; column++) {
          map_at(ENGAGED_TOP_ROW + row, left + column);
        }
      }
    }
  }
  if (game.dungeon.engaged_length > 0) {
    text(ENGAGED_TEXT_ROW, TEXT_COLUMNS - 7, "ENGAGED");
  }

  size_t health;
  for (health = 0; health < MAX_HEALTH; health++) {
    health_pip(HEALTH_ROW, 12 + health, health < game.player.health);
  }
  text(HEALTH_ROW, 0, "HEALTH");

  if (weapon_is_equipped(game.player.weapon)) {
    char number[CARD_RANK_TEXT_SIZE];
    Weapon weapon = game.player.weapon;
    rank_label(card_rank(weapon.card), number);
    text(WEAPON_ROW, 0, "WEAPON");
    put_char(WEAPON_ROW, 12, number[0], PALETTE_TEXT);
    if (number[1] != '\0') {
      put_char(WEAPON_ROW, 13, number[1], PALETTE_TEXT);
    }
    put(WEAPON_ROW, 14, TILE_PIPE_DIAMOND, PALETTE_DIAMONDS);
    text(ATTACHED_ROW, 0, "MONSTERS ATTACHED");
    digits(ATTACHED_ROW, 25, (long)game.player.weapon.attached_length);
  } else {
    text(WEAPON_ROW, 12, "nothing equipped");
  }

  text(DECK_ROW, 0, "DECK");
  digits(DECK_ROW, 13, (long)game.dungeon.deck.length);

  /* A finished game has no actions left, so the message lines become its score screen. */
  if (status == STATUS_PLAYING) {
    text(FIRST_MESSAGE_ROW, 0, first);
    text(SECOND_MESSAGE_ROW, 0, second);
  } else {
    char score_line[MESSAGE_SIZE];
    snprintf(score_line, sizeof(score_line), "score %ld", (long)score(game));
    text(FIRST_MESSAGE_ROW, 0, score_line);
    text(SECOND_MESSAGE_ROW, 0,
         status == STATUS_WON
           ? "deck dealt out, health counts"
           : "monsters left in the deck count");
  }

  text(FIRST_LEGEND_ROW, 0, "left right pick a card");
  text(FIRST_LEGEND_ROW + 1, 0, "a engage  b avoid  x next room");
  text(FIRST_LEGEND_ROW + 2, 0, "y or start new game");

  dmaCopyVram((u8 *)tile_map, MAP_VRAM, MAP_SIZE * 2);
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
      if ((int)after->player.health > (int)before->player.health) {
        snprintf(first, MESSAGE_SIZE, "you heal %d",
                 (int)after->player.health - (int)before->player.health);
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
               (int)before->player.health - (int)after->player.health);
      if (after->player.weapon.attached_length > before->player.weapon.attached_length) {
        snprintf(second, MESSAGE_SIZE, "a monster hangs on your weapon");
      }
      return;
    }
  }
  snprintf(first, MESSAGE_SIZE, " ");
}

/** Starts a game out of a fresh shuffle, which is the only way the cartridge has of shuffling. */
static void new_game(void) {
  seed = (uint16_t)(seed + 1u);
  Rng rng = rng_of(seed);
  Deck shuffled;
  build_shuffled_deck(&rng, &shuffled);
  create_game(shuffled, &game);
}

int main(void) {
  setMode(BG_MODE1, 0);
  bgSetDisable(1);
  bgSetDisable(2);
  setPalette((u8 *)art_palette, 0, 16 * 2);
  dmaCopyVram((u8 *)art_tiles_0x00, TILES_VRAM, 0x80 * 32);
  dmaCopyVram((u8 *)art_tiles_0x80, TILES_VRAM + 0x80 * 16, 0x80 * 32);
  bgSetGfxPtr(0, TILES_VRAM);
  bgSetMapPtr(0, MAP_VRAM, SC_32x32);

  seed = FIRST_SEED;
  cursor = 0;
  new_game();
  snprintf(first, MESSAGE_SIZE, "engage 3 cards of the room first");
  snprintf(second, MESSAGE_SIZE, "then take the next room");

  setScreenOn();
  setBrightness(15);
  draw();

  for (;;) {
    WaitForVBlank();
    uint16_t pressed = padsDown(0);
    if (pressed == 0) {
      continue;
    }

    const char *refusal = "";
    if ((pressed & KEY_Y) != 0 || (pressed & KEY_START) != 0) {
      new_game();
      cursor = 0;
      snprintf(first, MESSAGE_SIZE, "a fresh shuffle");
      snprintf(second, MESSAGE_SIZE, " ");
    } else if ((pressed & KEY_RIGHT) != 0) {
      if (room_length() > 0) {
        cursor = next_room(cursor);
      }
    } else if ((pressed & KEY_LEFT) != 0) {
      if (room_length() > 0) {
        cursor = cursor == 0 ? room_length() - 1 : cursor - 1;
      }
    } else if ((pressed & KEY_A) != 0) {
      /* The cartridge always offers the weapon, and the rules are what say whether it can be used
       * against this monster. What it could not be used against is a line of the message. */
      Card card = game.dungeon.room[room_length() > 0 ? cursor : 0];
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
        snprintf(first, MESSAGE_SIZE, "the room goes under the deck");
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

    if (refusal[0] != '\0') {
      snprintf(first, MESSAGE_SIZE, "%s", refusal);
      snprintf(second, MESSAGE_SIZE, " ");
    }
    if (room_length() > 0 && cursor >= room_length()) {
      cursor = room_length() - 1;
    }
    draw();
  }

  return 0;
}
