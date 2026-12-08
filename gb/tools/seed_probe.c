/*
 * What room does a given seed deal? The screens seed the shuffle from the frame START is pressed on
 * (`seed_of` in src/ui/gb/play.c), so a scripted playthrough's input timing picks the deck - and a
 * check that asserts exact cards has to know that deck. The rules are pure C, so this host program
 * answers the question exactly, with the same engine the cartridge runs:

 *   cc -std=c99 -Wall -Wextra -O1 -Igb -Igb/src/game gb/tools/seed_probe.c \
 *      gb/src/game/cards.c gb/src/game/deck.c gb/src/game/game.c gb/src/game/rng.c \
 *      -o build/gb_seed_probe
 *   ./build/gb_seed_probe 46           # one frame
 *   ./build/gb_seed_probe              # every frame 20..140, marked where a room kills the player
 *
 * The seed formula is the SNES port's (`frame * 2654435761 + 12345`), and the engine is byte-identical,
 * so a frame number names the same deck on both cartridges - which is what the ROM checks on each port
 * are comparing. The state's WRAM offsets, for reading the same facts out of a running cartridge, are
 * in src/ui/gb/gb_layout.h.
 */
#include <stdio.h>
#include <stdlib.h>

#include "src/game/game.h"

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
        uint32_t seed = frame * 2654435761u + 12345u; /* play.c's own formula */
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
