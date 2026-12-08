/*
 * What room does a given seed deal? The screens seed the shuffle from the frame START is pressed on
 * (`new_game` in src/ui/snes/ui.c), so a luna manifest's input timing picks the deck - and a manifest
 * that asserts exact cards has to know that deck. The rules are pure C, so this host program answers
 * the question exactly, with the same engine the cartridge runs:
 *
 *   cc -std=c99 -Wall -Wextra -O1 -Isnes/src/game snes/tools/seed_probe.c \
 *      snes/src/game/cards.c snes/src/game/deck.c snes/src/game/game.c snes/src/game/rng.c \
 *      -o build/seed_probe
 *   ./build/seed_probe 46 46          # one seed frame
 *   ./build/seed_probe                # every frame 20..140, marked where a room kills the player
 *
 * `tests/death.toml` is pinned to frame 46: 9h 12s 14s 5d, the room's potion drunk at the cap, twelve
 * damage taken, and an ace of spades with eight hit points to pay for it. luna counts frames from
 * power-on and the UI's counter starts seven frames later, so that seed is bought by a START press on
 * luna frame 53. What the ROM deals is the thing to check when a press frame changes: a manifest that
 * asserts the room bytes to 0 makes luna report what it actually read.
 */
#include <stdio.h>
#include <stdlib.h>
#include "game.h"

static const char *suit_name(suit_t s) {
    switch (s) {
        case SUIT_HEARTS: return "h";   /* hearts: potions */
        case SUIT_DIAMONDS: return "d"; /* diamonds: weapons */
        case SUIT_SPADES: return "s";   /* spades and clubs: monsters */
        case SUIT_CLUBS: return "c";
        default: return "?";
    }
}

/** One line per card engaged at index 0 - the card under the cursor, which stays there as the room
 *  compacts - so the room a player walks into and the hit points it costs are on one screen. */
int main(int argc, char **argv) {
    uint32_t first = argc > 1 ? (uint32_t)atoi(argv[1]) : 20u;
    uint32_t last = argc > 2 ? (uint32_t)atoi(argv[2]) : (argc > 1 ? first : 140u);
    uint32_t frame;

    for (frame = first; frame <= last; frame++) {
        uint32_t seed = frame * 2654435761u + 12345u; /* ui.c's own formula */
        game_state_t g;
        int i;

        create_game(&g, seed);
        printf("frame %3u seed %08x room:", frame, seed);
        for (i = 0; i < g.room_length; i++) {
            printf(" %u%s", card_rank(g.room[i]), suit_name(card_suit(g.room[i])));
        }
        printf("\n");

        while (game_status(&g) == GAME_IN_PROGRESS && g.engaged_count < CARDS_TO_COMPLETE_ROOM) {
            uint8_t card = g.room[0];
            uint8_t which = (uint8_t)(g.engaged_count + 1u); /* this engage is the which-th card */
            if (engage_card(&g, 0, 0) != 0) {
                printf("        engage %u refused\n", which);
                break;
            }
            printf("        engage %u %2u%s  health %2u  room %u  deck %2u  engaged %u  status %d  score %d\n",
                   which, card_rank(card), suit_name(card_suit(card)), g.player.health,
                   g.room_length, g.deck_length, g.engaged_count, (int)game_status(&g), (int)game_score(&g));
        }
        if (game_status(&g) == GAME_LOST) {
            printf("*** frame %u: the room kills the player (engaged %u, room %u, deck %u)\n",
                   frame, g.engaged_count, g.room_length, g.deck_length);
        }
    }
    return 0;
}
