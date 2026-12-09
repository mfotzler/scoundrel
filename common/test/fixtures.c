/* The shared scenarios, run against these rules.
 *
 * The same file is read by the TypeScript test (../../tests/snes-fixtures.test.ts), and it is the
 * oracle both implementations are measured against: a case names the deck it deals from, top first,
 * in the bytes the scenarios spell, and the actions the player takes. What the state has to be
 * afterwards is not written by hand: snes/tools/gen_fixtures.mjs replays the actions against the
 * TypeScript rules and writes it down, which is why this runner reads it rather than argues with
 * it.
 *
 * The checksum at the end of the file covers every byte above it, so both runners can prove they
 * read the same scenarios. Nothing here allocates: the file is read a line at a time, and every
 * card a scenario can name has room in the arrays the rules already have.
 *
 * The one translation is the spelling of a card. A scenario byte is the TypeScript deck's suit
 * index in the high nibble and the rank in the low one; the rules pack a suit into two bits and
 * bias the rank by 2, because that is the byte the cartridge wants. The two spellings meet in
 * from_byte and to_byte, and nowhere else.
 */
#include <stdio.h>
#include <string.h>

#include "../src/game/cards.h"
#include "../src/game/deck.h"
#include "../src/game/game.h"
#include "test.h"

#define LINE_SIZE 512
/** A deck line is the keyword and every card of a Scoundrel deck. */
#define MAX_WORDS (DECK_SIZE + 1)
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
    FIELD_COUNT
} Field;

static const char *const FIELD_NAMES[FIELD_COUNT] = {
    "deck", "room", "engaged", "health", "weapon", "attached", "status", "score", "avoided",
    "potion-drunk"};

typedef struct {
    uint8_t deck[DECK_SIZE];
    uint8_t deck_length;
    uint8_t room[ROOM_SIZE];
    uint8_t room_length;
    uint8_t engaged[CARDS_TO_COMPLETE_ROOM];
    uint8_t engaged_length;
    long health;
    uint8_t weapon;
    uint8_t attached[MAX_ATTACHED];
    uint8_t attached_length;
    game_status_t status;
    long score;
    int avoided;
    int potion_drunk;
    int seen[FIELD_COUNT];
} Expectation;

static char words[MAX_WORDS][WORD_SIZE];

/** Splits a line into words, which is all the fixture grammar is. */
static size_t split_words(const char *line) {
    size_t count = 0;
    size_t offset = 0;
    int consumed = 0;
    while (line[offset] != '\0') {
        while (line[offset] == ' ' || line[offset] == '\t' || line[offset] == '\r' ||
               line[offset] == '\n') {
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
        offset += (size_t)consumed;
    }
    return count;
}

static int word_equals(size_t index, const char *text) {
    return strcmp(words[index], text) == 0;
}

/* The suits in the order the scenarios number them, which is the order the TypeScript deck lists
   them in: clubs, diamonds, hearts, spades. The rules number them the other way round. */
static const suit_t FIXTURE_SUITS[4] = {SUIT_CLUBS, SUIT_DIAMONDS, SUIT_HEARTS, SUIT_SPADES};

/** The number a scenario gives this suit. CARD_NONE has none, and never gets here. */
static uint8_t fixture_suit_index(suit_t suit) {
    uint8_t index;
    for (index = 0; index < 4; index++) {
        if (FIXTURE_SUITS[index] == suit) {
            return index;
        }
    }
    return 0u;
}

/** The card a scenario byte spells, as the rules keep it. Zero says the byte names no card of a
 * Scoundrel deck, which is a broken scenario and not a rule. */
static int translate(uint8_t byte, uint8_t *out) {
    uint8_t rank = byte & 0x0fu;
    uint8_t index = (uint8_t)(byte >> 4);
    if (index >= 4u || rank < MIN_RANK || rank > MAX_RANK) {
        return 0;
    }
    *out = card_make(FIXTURE_SUITS[index], rank);
    return !is_removed(*out);
}

/** One word of a scenario, read both ways at once: the byte as it is spelled, and the card it is
 * to the rules. The expectations keep the spelling and the actions keep the card, so a case is
 * stated in the scenarios' own words and the rules are driven in theirs. */
static int fixture_byte(const char *word, uint8_t *raw, uint8_t *card) {
    unsigned char byte = 0;
    if (sscanf(word, "%2hhx", &byte) != 1) {
        return 0;
    }
    *raw = (uint8_t)byte;
    return translate(*raw, card);
}

/** A rule's card, spelled the way a scenario spells it. */
static uint8_t to_byte(uint8_t card) {
    return (uint8_t)(((uint8_t)fixture_suit_index(card_suit(card)) << 4) | card_rank(card));
}

static void hash_bytes(uint64_t *hash, const char *bytes, size_t length) {
    static const uint64_t prime = 1099511628211ull;
    size_t index;
    for (index = 0; index < length; index++) {
        *hash ^= (uint64_t)(unsigned char)bytes[index];
        *hash *= prime;
    }
}

/** The expectation lines, which are the state the rules have to be in after the case. */
static int parse_expectation(Expectation *expectation, size_t count) {
    Field field;
    size_t index;
    uint8_t card;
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
        return 0;
    }

    if (count < 3) {
        return 0;
    }
    expectation->seen[field] = 1;

    if (field == FIELD_DECK || field == FIELD_ROOM || field == FIELD_ENGAGED ||
        field == FIELD_ATTACHED) {
        uint8_t cards[DECK_SIZE];
        uint8_t length = 0;
        uint8_t cap = DECK_SIZE;
        if (!word_equals(2, "none")) {
            if (field == FIELD_ROOM) {
                cap = ROOM_SIZE;
            } else if (field == FIELD_ENGAGED) {
                cap = CARDS_TO_COMPLETE_ROOM;
            } else if (field == FIELD_ATTACHED) {
                cap = MAX_ATTACHED;
            }
            for (index = 2; index < count; index++) {
                uint8_t raw;
                uint8_t card;
                if (!fixture_byte(words[index], &raw, &card) || length >= cap) {
                    return 0;
                }
                cards[length++] = raw;
            }
        }
        if (field == FIELD_DECK) {
            memcpy(expectation->deck, cards, length);
            expectation->deck_length = length;
        } else if (field == FIELD_ROOM) {
            memcpy(expectation->room, cards, length);
            expectation->room_length = length;
        } else if (field == FIELD_ENGAGED) {
            memcpy(expectation->engaged, cards, length);
            expectation->engaged_length = length;
        } else {
            memcpy(expectation->attached, cards, length);
            expectation->attached_length = length;
        }
        return 1;
    }

    if (field == FIELD_STATUS) {
        expectation->status =
            word_equals(2, "won") ? GAME_WON : (word_equals(2, "lost") ? GAME_LOST : GAME_IN_PROGRESS);
        return word_equals(2, "playing") || word_equals(2, "won") || word_equals(2, "lost");
    }
    if (field == FIELD_AVOIDED || field == FIELD_POTION_DRUNK) {
        const int value = word_equals(2, "yes");
        if (!value && !word_equals(2, "no")) {
            return 0;
        }
        if (field == FIELD_AVOIDED) {
            expectation->avoided = value;
        } else {
            expectation->potion_drunk = value;
        }
        return 1;
    }
    if (field == FIELD_HEALTH || field == FIELD_SCORE) {
        long number;
        if (sscanf(words[2], "%ld", &number) != 1) {
            return 0;
        }
        if (field == FIELD_HEALTH) {
            expectation->health = number;
        } else {
            expectation->score = number;
        }
        return 1;
    }
    if (field == FIELD_WEAPON) {
        /* A weapon that is equipped is a card, and 00 is no card at all. */
        if (strcmp(words[2], "00") == 0) {
            expectation->weapon = 0u;
            return 1;
        }
        return fixture_byte(words[2], &expectation->weapon, &card);
    }
    return 0;
}

/** Every expectation against the game the case ended with. */
static void check_expectations(const char *name, const Expectation *expectation,
                               const game_state_t *game) {
    Field field;
    size_t index;
    char label[MAX_NAME + WORD_SIZE + 8];

    for (field = FIELD_DECK; field < FIELD_COUNT; field++) {
        snprintf(label, sizeof(label), "%s expects its %s", name, FIELD_NAMES[field]);
        test_report(label, __LINE__, expectation->seen[field]);
    }

    CHECK_EQ((long)game->deck_length, (long)expectation->deck_length);
    for (index = 0; index < expectation->deck_length && index < game->deck_length; index++) {
        CHECK_EQ(to_byte(game->deck[index]), expectation->deck[index]);
    }
    CHECK_EQ((long)game->room_length, (long)expectation->room_length);
    for (index = 0; index < expectation->room_length && index < game->room_length; index++) {
        CHECK_EQ(to_byte(game->room[index]), expectation->room[index]);
    }
    CHECK_EQ((long)game->engaged_count, (long)expectation->engaged_length);
    for (index = 0; index < expectation->engaged_length && index < game->engaged_count; index++) {
        CHECK_EQ(to_byte(game->engaged[index]), expectation->engaged[index]);
    }

    CHECK_EQ((long)game->player.health, expectation->health);
    if (expectation->weapon == 0u) {
        CHECK_EQ(game->player.weapon_card, CARD_NONE);
    } else {
        CHECK_EQ(to_byte(game->player.weapon_card), expectation->weapon);
    }
    CHECK_EQ((long)game->player.attached_count, (long)expectation->attached_length);
    for (index = 0; index < expectation->attached_length && index < game->player.attached_count;
         index++) {
        CHECK_EQ(to_byte(game->player.attached[index]), expectation->attached[index]);
    }

    CHECK_EQ((long)game_status(game), (long)expectation->status);
    CHECK_EQ((long)game_score(game), expectation->score);
    /* The cartridge reads the state, not a function: the stored fields have to be the derived ones.
       The luna manifests and the screens both read these by offset. */
    CHECK_EQ((long)game->status, (long)game_status(game));
    CHECK_EQ((long)game->score, (long)game_score(game));
    CHECK_EQ((long)game->must_complete_room, (long)expectation->avoided);
    CHECK_EQ((long)game->potion_used_this_room, (long)expectation->potion_drunk);
}

/** The card a scenario names, for the lines that drive the rules rather than state a result. */
static int scenario_card(const char *word, uint8_t *card) {
    uint8_t raw;
    return fixture_byte(word, &raw, card);
}

/** The index of a card in the room, or the room's length when it is not one of its cards - which is
 * an index the rules refuse, and the only way a scenario can name a card outside the room. */
static uint8_t room_index(const game_state_t *game, uint8_t card) {
    uint8_t index;
    for (index = 0; index < game->room_length; index++) {
        if (is_same_card(game->room[index], card)) {
            return index;
        }
    }
    return game->room_length;
}

/** The cards in play are cards the scenario dealt, and the count is exactly right once the rooms the
 *  case completed are subtracted: the three engaged cards of a completed room are the only cards that
 *  ever leave the game.
 *
 *  The deck, the room and the engagement list are the three places a card of the deck lives, so those
 *  three are counted. The weapon and the monsters attached to it are not a fourth place: the engine
 *  equips a card it has just engaged, so they are the player's copies of cards the engagement list
 *  already holds, and they outlive it. They are checked to be cards that were dealt, and not counted
 *  again.
 *
 *  A room that duplicates a card, an engagement that loses one, a completion that drops the kept card:
 *  the rules break this invariant in ways no single expectation of a case notices, and it is the one
 *  every action has to keep. */
static void check_conservation(const char *name, const uint8_t *dealt, uint8_t dealt_count,
                               uint8_t completions, const game_state_t *game) {
    int counts[256];
    int surplus = 0;
    int outside = 0;
    uint8_t in_play = 0;
    uint8_t index;
    char label[MAX_NAME + 48];

    memset(counts, 0, sizeof(counts));
    for (index = 0; index < dealt_count; index++) {
        counts[dealt[index]]++;
    }

#define TAKE(card)             \
    do {                       \
        counts[card]--;        \
        if (counts[card] < 0) { \
            surplus = 1;       \
        }                      \
        in_play++;             \
    } while (0)

#define MUST_HAVE_BEEN_DEALT(card)   \
    do {                             \
        int copies = 0;              \
        uint8_t dealt_index;         \
        for (dealt_index = 0; dealt_index < dealt_count; dealt_index++) { \
            if (is_same_card(dealt[dealt_index], (card))) { \
                copies = 1;          \
            }                        \
        }                            \
        if (!copies) {               \
            outside = 1;             \
        }                            \
    } while (0)

    for (index = 0; index < game->deck_length; index++) {
        TAKE(game->deck[index]);
    }
    for (index = 0; index < game->room_length; index++) {
        TAKE(game->room[index]);
    }
    for (index = 0; index < game->engaged_count; index++) {
        TAKE(game->engaged[index]);
    }
    if (game->player.weapon_card != CARD_NONE) {
        MUST_HAVE_BEEN_DEALT(game->player.weapon_card);
    }
    for (index = 0; index < game->player.attached_count; index++) {
        MUST_HAVE_BEEN_DEALT(game->player.attached[index]);
    }
#undef TAKE
#undef MUST_HAVE_BEEN_DEALT

    snprintf(label, sizeof(label), "%s never plays a card it was not dealt", name);
    test_report(label, __LINE__, !surplus && !outside);

    snprintf(label, sizeof(label), "%s accounts for every card it dealt", name);
    test_report(label, __LINE__,
                in_play == (uint8_t)(dealt_count - (uint8_t)(completions * CARDS_TO_COMPLETE_ROOM)));
}

/** The engagement list is the engine's whole record of what a room has engaged, so the slots past
 *  its length are cleared, not left holding the previous room's cards. The screens draw the list,
 *  the luna manifests read it by offset, and a slot that is neither counted nor cleared is a third
 *  answer. */
static void check_canonical_list(const char *name, const game_state_t *game) {
    char label[MAX_NAME + 48];
    int canonical = 1;
    uint8_t index;
    for (index = game->engaged_count; index < CARDS_TO_COMPLETE_ROOM; index++) {
        if (game->engaged[index] != CARD_NONE) {
            canonical = 0;
        }
    }
    snprintf(label, sizeof(label), "%s clears the engagement list it is not using", name);
    test_report(label, __LINE__, canonical);
}

/** How many copies of a card a scenario's room holds: a deck may deal the same card twice, so
 *  "is it in the room" is not a question with one answer. */
static uint8_t count_in_room(const game_state_t *game, uint8_t card) {
    uint8_t count = 0;
    uint8_t index;
    for (index = 0; index < game->room_length; index++) {
        if (is_same_card(game->room[index], card)) {
            count++;
        }
    }
    return count;
}

/** Applies the action on the words of the line, and reports whether the rules refused it. */
static int apply_action(game_state_t *game, size_t count) {
    uint8_t card;
    uint8_t index;
    if (word_equals(0, "engage") && count == 3) {
        const int use_weapon = word_equals(2, "with-weapon");
        if (!word_equals(2, "with-weapon") && !word_equals(2, "no-weapon")) {
            test_report("every engagement says with-weapon or no-weapon", __LINE__, 0);
            return 0;
        }
        if (!scenario_card(words[1], &card)) {
            test_report("an engagement names a real Scoundrel card", __LINE__, 0);
            return 0;
        }
        index = room_index(game, card);
        /* The predicate the screen asks, then the action itself: they may not disagree. */
        CHECK_EQ(can_engage_card(game, index), index < game->room_length);
        uint8_t in_room = count_in_room(game, card);
        uint8_t room_length = game->room_length;
        const int refused = engage_card(game, index, use_weapon) != 0;
        if (!refused) {
            /* The engaged card leaves the room - exactly one copy of it, since a scenario's deck may
               deal a card twice - the room shrinks by that one card, and the engagement list records
               it last, in the order the engagements happened. */
            CHECK_EQ(count_in_room(game, card), in_room - 1u);
            CHECK_EQ(game->room_length, room_length - 1u);
            CHECK_CARD(game->engaged[game->engaged_count - 1u], card);
        }
        return refused;
    }
    if (word_equals(0, "avoid") && count == 1) {
        uint8_t sequence[DECK_SIZE];
        uint8_t old_room_length = game->room_length;
        uint8_t old_deck_length = game->deck_length;
        uint8_t length = 0;
        uint8_t i;
        CHECK_EQ(can_avoid(game), 1);
        /* The order the rule says the deck is in afterwards: the deck as it stands - the room's cards
           are not in it, they are in the room - then the avoided room whole. The new room is what
           comes off the top of that. */
        for (i = 0; i < old_deck_length; i++) {
            sequence[length++] = game->deck[i];
        }
        for (i = 0; i < old_room_length; i++) {
            sequence[length++] = game->room[i];
        }
        CHECK_EQ(avoid_room(game), 0);

        const uint8_t dealt = length < ROOM_SIZE ? length : ROOM_SIZE;
        CHECK_EQ(game->room_length, dealt);
        for (i = 0; i < dealt; i++) {
            CHECK_CARD(game->room[i], sequence[i]);
        }
        /* Avoiding costs no cards: the deck is the sequence with the new room taken off its top, and
           so the room the player just left is the last ROOM_SIZE cards of it. */
        CHECK_EQ(game->deck_length, (uint8_t)(length - dealt));
        for (i = 0; i < game->deck_length; i++) {
            CHECK_CARD(game->deck[i], sequence[dealt + i]);
        }
        CHECK_EQ(game->engaged_count, 0u);
        CHECK_EQ(game->must_complete_room, 1u);
        return 0;
    }
    if (word_equals(0, "complete") && count == 1) {
        CHECK_EQ(can_complete_room(game), 1);
        /* The room's last card is the one it keeps, and it is dealt last in the next room: the order
           the scenarios spell, and the order the screen draws. */
        uint8_t kept = game->room[game->room_length - 1u];
        CHECK_EQ(complete_room(game), 0);
        CHECK_EQ(game->room_length, ROOM_SIZE);
        CHECK_CARD(game->room[ROOM_SIZE - 1u], kept);
        CHECK_EQ(game->engaged_count, 0u);
        return 0;
    }
    test_report("every action of the fixture is an action the rules have", __LINE__, 0);
    return 0;
}

/** An action the rules are expected to refuse, and its predicate saying so. */
static int apply_refused_action(game_state_t *game, size_t count) {
    uint8_t card;
    uint8_t index;
    if (word_equals(0, "engage") && count == 3) {
        if (!scenario_card(words[1], &card)) {
            test_report("an engagement names a real Scoundrel card", __LINE__, 0);
            return 0;
        }
        index = room_index(game, card);
        CHECK_CANNOT(can_engage_card(game, index));
        return engage_card(game, index, word_equals(2, "with-weapon")) != 0;
    }
    if (word_equals(0, "avoid") && count == 1) {
        CHECK_CANNOT(can_avoid(game));
        return avoid_room(game) != 0;
    }
    if (word_equals(0, "complete") && count == 1) {
        CHECK_CANNOT(can_complete_room(game));
        return complete_room(game) != 0;
    }
    test_report("every action of the fixture is an action the rules have", __LINE__, 0);
    return 0;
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
    game_state_t game;
    uint8_t deck[DECK_SIZE];
    uint8_t dealt[DECK_SIZE];
    uint8_t dealt_count = 0;
    uint8_t completions = 0;
    Expectation expectation;
    int in_case = 0;
    int deck_seen = 0;
    char name[MAX_NAME];
    size_t index;

    while (fgets(line, sizeof(line), file) != NULL) {
        size_t length = strlen(line);
        const int newline = length > 0 && line[length - 1] == '\n';
        size_t count;
        if (newline) {
            line[length - 1] = '\0';
            length--;
        }

        count = split_words(line);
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
            in_case = 1;
            deck_seen = 0;
            memset(&expectation, 0, sizeof(expectation));
            snprintf(name, sizeof(name), "%s", words[0]);
            /* The name is the rest of the line, and it is only ever read back as a label. */
            if (count > 1) {
                size_t offset = 0;
                for (index = 1; index < count && offset + 1 < sizeof(name); index++) {
                    offset += (size_t)snprintf(name + offset, sizeof(name) - offset, "%s%s",
                                               offset == 0 ? "" : " ", words[index]);
                }
            }
            test_case(name);
            continue;
        }
        if (!in_case) {
            test_report("every line of the fixture is inside a case", __LINE__, 0);
            continue;
        }

        if (word_equals(0, "deck")) {
            uint8_t length_of_deck = 0;
            deck_seen = 1;
            dealt_count = 0;
            completions = 0;
            if (!word_equals(1, "none")) {
                for (index = 1; index < count; index++) {
                    uint8_t card;
                    if (!scenario_card(words[index], &card) || length_of_deck >= DECK_SIZE) {
                        test_report("a fixture deck spells real Scoundrel cards", __LINE__, 0);
                        break;
                    }
                    deck[length_of_deck++] = card;
                }
            }
            /* The deck as dealt is the set of cards every action of the case has to account for. */
            memcpy(dealt, deck, length_of_deck);
            dealt_count = length_of_deck;
            completions = 0;
            create_game_with_deck(&game, deck, length_of_deck);
            check_conservation(name, dealt, dealt_count, completions, &game);
            check_canonical_list(name, &game);
            continue;
        }
        if (word_equals(0, "end")) {
            in_case = 0;
            CHECK(deck_seen);
            check_expectations(name, &expectation, &game);
            continue;
        }
        if (word_equals(0, "expect")) {
            CHECK(parse_expectation(&expectation, count));
            continue;
        }

        const int refused =
            count >= 3 && word_equals(count - 2, "->") && word_equals(count - 1, "refused");
        const size_t action_count = refused ? count - 2 : count;
        const int was_refused = refused ? apply_refused_action(&game, action_count)
                                        : apply_action(&game, action_count);
        if (refused) {
            CHECK(was_refused);
        } else {
            CHECK(!was_refused);
            /* Every action of the case leaves the state holding the scenario's cards, in one place
               each: the invariant the rules keep in every function, not the one a case expects. */
            if (word_equals(0, "complete")) {
                completions++;
            }
            check_conservation(name, dealt, dealt_count, completions, &game);
        }
    }

    fclose(file);
    CHECK_EQ(hash, (uint64_t)digest);
}

int main(int argc, char *argv[]) {
    CHECK_EQ((long)argc, 2L);
    if (argc == 2) {
        run(argv[1]);
    }
    return test_summary();
}
