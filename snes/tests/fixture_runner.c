/* The shared scenarios, run against these rules.
 *
 * The same file is read by the TypeScript test (tests/snes-fixtures.test.ts), and it is the oracle
 * both implementations are measured against: a case names the deck it deals from, top first, in the
 * bytes a card is spelled in, and the actions the player takes. What the state has to be afterwards
 * is not written by hand: snes/tools/gen_fixtures.mjs replays the actions against the TypeScript
 * rules and writes it down, which is why this runner reads it rather than argues with it.
 *
 * The checksum at the end of the file covers every byte above it, so both runners can prove they
 * read the same scenarios. Nothing here allocates: the file is read a line at a time and every card
 * a scenario can name has room in the arrays the rules already have.
 */
#include <stdio.h>
#include <string.h>

#include "../src/game.h"
#include "test.h"

#define LINE_SIZE 512
/** A deck line is the keyword and every card of a Scoundrel deck. */
#define MAX_WORDS (SCOUNDREL_DECK_SIZE + 1)
/** The longest word the grammar spells is the checksum, which is 16 hex digits of it. */
#define WORD_SIZE 32
#define MAX_NAME 96

/** Every expectation a case has to name, so a missing one is a failure rather than a pass. */
typedef enum {
  FIELD_DECK,
  FIELD_ROOM,
  FIELD_ENGAGED,
  FIELD_HEALTH,
  FIELD_WEAPON,
  FIELD_ATTACHED,
  FIELD_STATUS,
  FIELD_SCORE,
  FIELD_AVOIDED,
  FIELD_POTION_DRUNK,
  FIELD_COUNT,
} Field;

static const char *const FIELD_NAMES[FIELD_COUNT] = {"deck",     "room",     "engaged", "health",  "weapon",
                                                     "attached", "status",   "score",   "avoided", "potion-drunk"};

typedef struct {
  Card deck[SCOUNDREL_DECK_SIZE];
  size_t deck_length;
  Card room[ROOM_SIZE];
  size_t room_length;
  Card engaged[ENGAGEMENTS_PER_ROOM];
  size_t engaged_length;
  long health;
  Card weapon;
  Card attached[MAX_ATTACHED_MONSTERS];
  size_t attached_length;
  GameStatus status;
  long score;
  bool avoided;
  bool potion_drunk;
  bool seen[FIELD_COUNT];
} Expectation;

static char words[MAX_WORDS][WORD_SIZE];

/** Splits a line into words, which is all the fixture grammar is. */
static size_t split_words(const char *line) {
  size_t count = 0;
  size_t offset = 0;
  int consumed = 0;
  while (line[offset] != '\0') {
    while (line[offset] == ' ' || line[offset] == '\t' || line[offset] == '\r' || line[offset] == '\n') {
      offset++;
    }
    if (line[offset] == '\0' || count >= MAX_WORDS) {
      break;
    }
    /* The width is WORD_SIZE minus its own terminator. */
    if (sscanf(line + offset, "%31s%n", words[count], &consumed) != 1) {
      break;
    }
    count++;
    offset += (size_t) consumed;
  }
  return count;
}

static bool word_equals(size_t index, const char *text) {
  return strcmp(words[index], text) == 0;
}

/** A card byte is the suit in the high nibble and the rank in the low one. */
static bool card_of_word(const char *word, Card *out) {
  unsigned char byte;
  if (sscanf(word, "%2hhx", &byte) != 1) {
    return false;
  }
  *out = (Card) byte;
  return card_suit(*out) <= SUIT_SPADES && card_rank(*out) >= MIN_RANK &&
         card_rank(*out) <= MAX_RANK && !is_removed(*out);
}

static void hash_bytes(uint64_t *hash, const char *bytes, size_t length) {
  static const uint64_t prime = 1099511628211ull;
  size_t index;
  for (index = 0; index < length; index++) {
    *hash ^= (uint64_t) (unsigned char) bytes[index];
    *hash *= prime;
  }
}

/** The expectation lines, which are the state the rules have to be in after the case. */
static bool parse_expectation(Expectation *expectation, size_t count) {
  Field field;
  size_t index;
  const char *keyword = words[1];

  if (!strcmp(keyword, "deck")) {
    field = FIELD_DECK;
  } else if (!strcmp(keyword, "room")) {
    field = FIELD_ROOM;
  } else if (!strcmp(keyword, "engaged")) {
    field = FIELD_ENGAGED;
  } else if (!strcmp(keyword, "health")) {
    field = FIELD_HEALTH;
  } else if (!strcmp(keyword, "weapon")) {
    field = FIELD_WEAPON;
  } else if (!strcmp(keyword, "attached")) {
    field = FIELD_ATTACHED;
  } else if (!strcmp(keyword, "status")) {
    field = FIELD_STATUS;
  } else if (!strcmp(keyword, "score")) {
    field = FIELD_SCORE;
  } else if (!strcmp(keyword, "avoided")) {
    field = FIELD_AVOIDED;
  } else if (!strcmp(keyword, "potion-drunk")) {
    field = FIELD_POTION_DRUNK;
  } else {
    return false;
  }

  if (count < 3) {
    return false;
  }
  expectation->seen[field] = true;

  if (field == FIELD_DECK || field == FIELD_ROOM || field == FIELD_ENGAGED || field == FIELD_ATTACHED) {
    size_t length = 0;
    if (!word_equals(2, "none")) {
      for (index = 2; index < count; index++) {
        Card card;
        if (!card_of_word(words[index], &card)) {
          return false;
        }
        if (length >= SCOUNDREL_DECK_SIZE || (field == FIELD_ROOM && length >= ROOM_SIZE) ||
            (field == FIELD_ENGAGED && length >= ENGAGEMENTS_PER_ROOM) ||
            (field == FIELD_ATTACHED && length >= MAX_ATTACHED_MONSTERS)) {
          return false;
        }
        if (field == FIELD_DECK) {
          expectation->deck[length] = card;
        } else if (field == FIELD_ROOM) {
          expectation->room[length] = card;
        } else if (field == FIELD_ENGAGED) {
          expectation->engaged[length] = card;
        } else {
          expectation->attached[length] = card;
        }
        length++;
      }
    }
    if (field == FIELD_DECK) {
      expectation->deck_length = length;
    } else if (field == FIELD_ROOM) {
      expectation->room_length = length;
    } else if (field == FIELD_ENGAGED) {
      expectation->engaged_length = length;
    } else {
      expectation->attached_length = length;
    }
    return true;
  }

  if (field == FIELD_STATUS) {
    expectation->status = word_equals(2, "won")
                              ? STATUS_WON
                              : (word_equals(2, "lost") ? STATUS_LOST : STATUS_PLAYING);
    return word_equals(2, "playing") || word_equals(2, "won") || word_equals(2, "lost");
  }
  if (field == FIELD_AVOIDED || field == FIELD_POTION_DRUNK) {
    const bool value = word_equals(2, "yes");
    if (!value && !word_equals(2, "no")) {
      return false;
    }
    if (field == FIELD_AVOIDED) {
      expectation->avoided = value;
    } else {
      expectation->potion_drunk = value;
    }
    return true;
  }
  if (field == FIELD_HEALTH || field == FIELD_SCORE) {
    long number;
    if (sscanf(words[2], "%ld", &number) != 1) {
      return false;
    }
    if (field == FIELD_HEALTH) {
      expectation->health = number;
    } else {
      expectation->score = number;
    }
    return true;
  }
  if (field == FIELD_WEAPON) {
    /* A weapon that is equipped is a card, and the zero byte is no card at all. */
    if (strcmp(words[2], "00") == 0) {
      expectation->weapon = NO_CARD;
      return true;
    }
    return card_of_word(words[2], &expectation->weapon);
  }
  return false;
}

/** Every expectation against the game the case ended with. */
static void check_expectations(const char *name, const Expectation *expectation, Game game) {
  Field field;
  size_t index;
  char label[MAX_NAME + WORD_SIZE + 8];
  for (field = FIELD_DECK; field < FIELD_COUNT; field++) {
    snprintf(label, sizeof(label), "%s expects its %s", name, FIELD_NAMES[field]);
    test_report(label, __LINE__, expectation->seen[field]);
  }

  CHECK_EQ(game.dungeon.deck.length, expectation->deck_length);
  for (index = 0; index < expectation->deck_length && index < game.dungeon.deck.length; index++) {
    CHECK_CARD(game.dungeon.deck.cards[index], expectation->deck[index]);
  }
  CHECK_EQ(game.dungeon.room_length, expectation->room_length);
  for (index = 0; index < expectation->room_length && index < game.dungeon.room_length; index++) {
    CHECK_CARD(game.dungeon.room[index], expectation->room[index]);
  }
  CHECK_EQ(game.dungeon.engaged_length, expectation->engaged_length);
  for (index = 0; index < expectation->engaged_length && index < game.dungeon.engaged_length;
       index++) {
    CHECK_CARD(game.dungeon.engaged[index], expectation->engaged[index]);
  }

  CHECK_EQ((long) game.player.health, expectation->health);
  if (expectation->weapon == NO_CARD) {
    CHECK(!weapon_is_equipped(game.player.weapon));
  } else {
    CHECK_CARD(game.player.weapon.card, expectation->weapon);
  }
  CHECK_EQ(game.player.weapon.attached_length, expectation->attached_length);
  for (index = 0; index < expectation->attached_length && index < game.player.weapon.attached_length;
       index++) {
    CHECK_CARD(game.player.weapon.attached[index], expectation->attached[index]);
  }

  CHECK_EQ((long) game_status(game), (long) expectation->status);
  CHECK_EQ((long) score(game), expectation->score);
  CHECK_EQ(game.dungeon.last_room_avoided, expectation->avoided);
  CHECK_EQ(game.potion_drunk, expectation->potion_drunk);
}

static void run(const char *path) {
  FILE *file = fopen(path, "r");
  CHECK(file != NULL);
  if (file == NULL) {
    return;
  }

  char line[LINE_SIZE];
  uint64_t hash = 14695981039346656037ull;
  unsigned long long digest = 0;
  Game game;
  Game next;
  Deck deck;
  Expectation expectation;
  bool in_case = false;
  bool deck_seen = false;
  char name[MAX_NAME];
  size_t index;

  deck.length = 0;
  while (fgets(line, sizeof(line), file) != NULL) {
    size_t length = strlen(line);
    const bool newline = length > 0 && line[length - 1] == '\n';
    if (newline) {
      line[length - 1] = '\0';
      length--;
    }

    size_t count = split_words(line);
    if (count == 0) {
      continue;
    }
    if (word_equals(0, "checksum")) {
      CHECK_EQ(sscanf(words[1], "%16llx", &digest), 1);
      break;
    }
    /* Blank lines and the checksum line are the two things the checksum covers nothing of. */
    hash_bytes(&hash, line, length);
    if (newline) {
      hash_bytes(&hash, "\n", 1);
    }
    if (line[0] == '#') {
      continue;
    }
    if (word_equals(0, "case")) {
      in_case = true;
      deck_seen = false;
      deck.length = 0;
      memset(&expectation, 0, sizeof(expectation));
      snprintf(name, sizeof(name), "%s", words[0]);
      /* The name is the rest of the line, and it is only ever read back as a label. */
      if (count > 1) {
        size_t offset = 0;
        for (index = 1; index < count && offset + 1 < sizeof(name); index++) {
          offset += (size_t) snprintf(name + offset, sizeof(name) - offset, "%s%s",
                                      offset == 0 ? "" : " ", words[index]);
        }
      }
      continue;
    }
    if (!in_case) {
      test_report("every line of the fixture is inside a case", __LINE__, false);
      continue;
    }

    if (word_equals(0, "deck")) {
      size_t index;
      deck.length = 0;
      deck_seen = true;
      if (!word_equals(1, "none")) {
        for (index = 1; index < count; index++) {
          Card card;
          if (!card_of_word(words[index], &card)) {
            test_report("a fixture deck spells real Scoundrel cards", __LINE__, false);
            break;
          }
          deck.cards[deck.length++] = card;
        }
      }
      deck_of(deck.cards, deck.length, &deck);
      create_game(deck, &game);
      continue;
    }
    if (word_equals(0, "end")) {
      in_case = false;
      CHECK(deck_seen);
      check_expectations(name, &expectation, game);
      continue;
    }
    if (word_equals(0, "expect")) {
      CHECK(parse_expectation(&expectation, count));
      continue;
    }

    const bool refused =
      count >= 3 && word_equals(count - 2, "->") && word_equals(count - 1, "refused");
    size_t action_count = refused ? count - 2 : count;
    Reason reason = REASON_OK;
    if (word_equals(0, "engage") && action_count == 3) {
      Card card;
      const bool use_weapon = word_equals(2, "with-weapon");
      CHECK(card_of_word(words[1], &card));
      CHECK(word_equals(2, "with-weapon") || word_equals(2, "no-weapon"));
      reason = game_engage_card(game, card, use_weapon, &next);
    } else if (word_equals(0, "avoid") && action_count == 1) {
      reason = game_avoid_room(game, &next);
    } else if (word_equals(0, "complete") && action_count == 1) {
      reason = game_complete_room(game, &next);
    } else {
      test_report("every action of the fixture is an action the rules have", __LINE__, false);
      continue;
    }

    if (refused) {
      CHECK_REFUSED(reason != REASON_OK, true);
    } else {
      CHECK_ACCEPTED(reason);
      game = next;
    }
  }

  fclose(file);
  CHECK_EQ(hash, (uint64_t) digest);
}

int main(int argc, char *argv[]) {
  CHECK_EQ((long) argc, (long) 2);
  if (argc == 2) {
    run(argv[1]);
  }
  return test_summary();
}
