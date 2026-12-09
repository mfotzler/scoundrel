#ifndef SCOUNDREL_ABI_H
#define SCOUNDREL_ABI_H
/** The engine's layout, as one measured fact stated once - and the fact that it is not the same fact
    on every cartridge.

    The engine is `common/src/game`, compiled by three toolchains for three CPUs: PVSnesLib's 816-tcc
    (65816), SDCC's sm83 (Game Boy) and SDCC's z80 (Game Gear). The two handheld UIs read the state
    **by offset**, and so do the emulator gates that judge those cartridges; the SNES port reads it
    through the struct and publishes no offsets at all. So the layout is an ABI, and it is the ABI this
    header exists to make loud, because the three compilers **do not agree**:

    | cartridge build              | `game_status_t` | `game_state_t` | `player_t` | `void *` | `int` | `long` |
    | ---------------------------- | --------------- | -------------- | ---------- | -------- | ----- | ------ |
    | SDCC sm83, SDCC z80          | 1               | **75**         | 16         | 2        | 16-bit| 32-bit |
    | 816-tcc (PVSnesLib, LoROM)   | **2**           | **76**         | 16         | 4        | 16-bit| 16-bit |

    The enum is the whole difference: SDCC's 8-bit ports size an `enum` by the smallest type that fits
    it, 816-tcc sizes it as an `int`. That one byte shifts every field after `status`, so the state is
    75 bytes on the handhelds and 76 on the SNES, and the fourteen offsets below are the **handhelds'**
    layout. Nothing breaks today, and the reason is structural, not lucky: the SNES port's UI touches
    the state through the struct (`grep OFF_ snes/src` is empty), so it never needs the numbers, and
    the engine is compiled per target, so it is self-consistent on each.

    Two earlier comments in this tree said the 65816 makes an enum one byte and the state 75 on both
    (`gb/src/ui/gb/gb_layout.h`, and `research/common-library/01-census.md`). They are measured false
    here: the sizes in the table came out of 816-tcc's own `.ps` - a const array of `sizeof`s, compiled
    with the port's flags and read from the assembly (`snes/tools/abi_probe.sh`) - and the handheld
    column is what the cartridges' probe pages report. Which is the point of asserting widths at
    compile time: a comment that disagrees with a compiler is a check reading the wrong byte, and a
    wrong byte usually reads a plausible number.

    Two kinds of statement, and the difference between them is a compiler's documented limit, not a
    style choice:

      - **Widths, which every compiler here folds.** Asserted, in the C89 typedef-array form, in the
        **cartridge** builds. Each target asserts the layout measured for it, so a compiler flag that
        packs or pads the state fails a build instead of shifting a byte a gate reads.
      - **Field offsets, which `offsetof` cannot assert here.** SDCC's `offsetof` "does not parse in a
        constant expression" ("'health' not a structure/union member") and an address-of is "not a
        constant expression" in a `_Static_assert` (`gb/src/ui/gb/gb_layout.h:190-199`, from
        experience). So `SC_OFF_LIST` **publishes** the fourteen offsets - which the two handhelds each
        typed by hand, two silent break points - and the cartridges **measure** them: the probe page
        takes each field's address off a null pointer at boot, and each port's emulator gate compares
        that report with this list.

    The offsets are not left uncheckable. `offsetof` is the way to ask "where is this field" that needs
    a constant expression SDCC cannot fold; asking "do these numbers add up" needs only sizes, and
    sizes fold. `SC_CHECK_CHAIN` asserts that each published offset is the one before it plus a
    `sizeof` or an array length from `game.h`, and that the last field ends at `SC_STATE_SIZE`. The
    parts sum to exactly 75, so `sizeof(game_state_t) == 75` **and** the chain together prove there is
    no padding and that the list is the layout - a compile-time proof on both 8-bit compilers, of the
    numbers that used to be settled only by running the probe. The probe stays: it is what pins the
    absolute positions on the silicon.

    Why the asserts are cartridge-only: the **host** suites compile these same sources, and a host
    `int` is 32 bits, so its `enum` is 4 bytes and the state lays out at **80** bytes. That is not a
    bug - no emulator reads a host binary - but an assert on the host layout would fire in every suite
    and teach the wrong lesson. The guard is the cartridge's own compiler: `__SDCC` on the handhelds,
    and `SC_TARGET_CART`, which `snes/Makefile` passes, on the SNES.
*/
#include <stdint.h>

#include "game.h"

/** The state's field offsets, as the handheld cartridges report them: field, then byte. Read by the
 *  probe, by the gates, by the two ports' `OFF_*` macros below - and by the chain, which is what keeps
 *  the list and the type from drifting apart between those readings. */
#define SC_OFF_LIST(X)                                                  \
    X(health, 0) X(weapon_card, 1) X(attached, 2) X(attached_count, 15) \
    X(room, 16) X(room_length, 20) X(deck, 21) X(deck_length, 65)       \
    X(status, 66) X(score, 67) X(must_complete_room, 69)                \
    X(potion_used_this_room, 70) X(engaged, 71) X(engaged_count, 74)

/** The state's size on the handhelds, in the same breath as the offsets that add up to it. The SNES's
 *  is 76, for the enum's sake, and asserts its own number below. */
#define SC_STATE_SIZE 75u
#define SC_SNES_STATE_SIZE 76u

/** The assert, spelled so that **each of the three compilers fails the build** when the condition is
 *  false, and so that a passing assert costs **no bytes**. Both halves of that were measured, and the
 *  first attempt failed the second: the classic `switch (0) { case 0: case (cond): ; }` trick is a
 *  real SDCC error (see the table), but it lives in a function body, and SDCC emits an unused
 *  `static` function - the Game Gear ROM moved at byte 290. A layout check that shifts the bytes it
 *  is guarding is not a check, so the form below is file scope and declares, never defines:
 *
 *  ```c
 *  extern char sc_check_player_size[(cond) ? 1 : 2];
 *  extern char sc_check_player_size[1];
 *  ```
 *
 *  True, the two declarations are identical and C is content. False, they are two array sizes for one
 *  name, which is a constraint violation on every C compiler, and SDCC says so in words:
 *  `error 91: extern definition for 'sc_check_player_size' mismatches with declaration.` The symbol
 *  carries the assert's name, and the diagnostic's line is the assert's line.
 *
 *  The spellings are not interchangeable, which the table below records: it is what SDCC 4.5 z80
 *  printed for each construct, in one build of one file, every condition false. A layout check that
 *  compiles into a warning is a layout check that ships, and three of these compile into nothing at
 *  all.
 *
 *  | construct                                            | SDCC 4.5 z80                | 816-tcc               |
 *  | ---------------------------------------------------- | --------------------------- | --------------------- |
 *  | `typedef char name[(cond) ? 1 : -1]`                  | **silent**                  | `error: invalid array size` |
 *  | `_Static_assert(cond, "msg")`                         | warning 215, quotes msg     | not in this front end |
 *  | file-scope `static char name[-1]` / `extern …[-1]`    | **silent**                  | -                     |
 *  | `enum { n = 1 / 0 }`                                  | warning 122                 | -                     |
 *  | negative-width bitfield                               | **silent**                  | -                     |
 *  | `switch (0) { case 0: case (cond): ; }`               | `error 56: Duplicate label` | -                     |
 *  | `extern char n[2]; extern char n[3];`                 | `error 91: … mismatches`    | -                     |
 *  | `typedef int n; typedef long n;`                      | `error 51: … duplicate`     | -                     |
 *
 *  So: the extern-array conflict everywhere (file scope, no code, an error on all three), and the
 *  `_Static_assert` on SDCC as well, because its warning quotes the assert's name in text and costs
 *  nothing. The typedef-array form stays for the non-SDCC compilers, where it is the known, measured
 *  error; SDCC ignores it, so it is not load-bearing there.
 */
#define SC_ASSERT(name, cond)                                                                    \
    extern char sc_check_##name[(cond) ? 1 : 2];                                                 \
    extern char sc_check_##name[1];                                                              \
    typedef char sc_assert_##name[(cond) ? 1 : -1]

#ifdef __SDCC
#undef SC_ASSERT
#define SC_ASSERT(name, cond)                                                                    \
    _Static_assert(cond, #name);                                                                 \
    extern char sc_check_##name[(cond) ? 1 : 2];                                                 \
    extern char sc_check_##name[1]
#endif

/* One published number per name, so a port's `OFF_*` macros are this list and not a second typing of
 * it. The name is the struct's own field, spelled out: `SC_OFF_deck_length`. These are the
 * **handhelds'** numbers: `game_status_t` is one byte on SDCC's 8-bit ports. */
#define SC_OFF_health 0u
#define SC_OFF_weapon_card 1u
#define SC_OFF_attached 2u
#define SC_OFF_attached_count 15u
#define SC_OFF_room 16u
#define SC_OFF_room_length 20u
#define SC_OFF_deck 21u
#define SC_OFF_deck_length 65u
#define SC_OFF_status 66u
#define SC_OFF_score 67u
#define SC_OFF_must_complete_room 69u
#define SC_OFF_potion_used_this_room 70u
#define SC_OFF_engaged 71u
#define SC_OFF_engaged_count 74u

/* The SNES's own numbers, and the reason a second list is needed: the two-byte `enum` puts every
   field from `score` on up one byte higher. They are not free-standing either - `snes/README.md:214`
   lists them, and the port's five luna manifests type them as `ui_game+65`-style symbol offsets, 37
   occurrences of them, which is a third home for the same ABI and one no C compiler ever sees. So
   they are published here, chained below like the handhelds' list, and checked against the manifests
   by `snes/tools/manifest_offsets.py`, which runs in the port's `make test`. */
#define SC_SNES_OFF_health 0u
#define SC_SNES_OFF_weapon_card 1u
#define SC_SNES_OFF_attached 2u
#define SC_SNES_OFF_attached_count 15u
#define SC_SNES_OFF_room 16u
#define SC_SNES_OFF_room_length 20u
#define SC_SNES_OFF_deck 21u
#define SC_SNES_OFF_deck_length 65u
#define SC_SNES_OFF_status 66u
#define SC_SNES_OFF_score 68u
#define SC_SNES_OFF_must_complete_room 70u
#define SC_SNES_OFF_potion_used_this_room 71u
#define SC_SNES_OFF_engaged 72u
#define SC_SNES_OFF_engaged_count 75u

#if defined(__SDCC) || defined(SC_TARGET_CART)

/* The widths every cartridge compiler agrees on, measured on all three: the exact unsigned types the
   engine's fields are declared with, the exact signed one the score is, and the player's 16-byte
   struct that puts `room` at 16. `uint32_t` is the seed's type: a toolchain without an exact 32-bit
   unsigned has no such typedef, so this is the ABI's floor said out loud rather than assumed by a
   cast - the seed is the field whose print shipped signed on two cartridges. */
SC_ASSERT(byte_is_8_bits, sizeof(uint8_t) == 1u);
SC_ASSERT(score_is_16_bits, sizeof(int16_t) == 2u);
SC_ASSERT(seed_is_32_bits, sizeof(uint32_t) == 4u);
SC_ASSERT(player_size, sizeof(player_t) == 16u);
SC_ASSERT(room_is_four_bytes, ROOM_SIZE == 4);
SC_ASSERT(deck_is_44_bytes, DECK_SIZE == 44);
SC_ASSERT(three_cards_complete_a_room, CARDS_TO_COMPLETE_ROOM == 3);

#endif

#ifdef __SDCC

/* The handheld layout, and the offsets that depend on it: a one-byte `enum`, a 75-byte state, 16-bit
   pointers. The SNES asserts 2 and 76 just below, because that is what 816-tcc measures - and the two
   are not equal, which is the fact this header carries. The SNES port has no `_Static_assert` in its
   sources at all, so this file is also that port's first layout check at compile time. */
SC_ASSERT(status_size, sizeof(game_status_t) == 1u);
SC_ASSERT(state_size, sizeof(game_state_t) == SC_STATE_SIZE);
SC_ASSERT(pointer_is_16_bits, sizeof(void *) == 2u);

/* The 8-bit ports' arithmetic widths, asserted rather than quoted from a manual: 16-bit `int`, which
   is what the engine's `can_avoid`-style 0/1 returns travel in, and 32-bit `long`. If one of these
   is false on some SDCC target, the build says so in words SDCC does not hide. */
SC_ASSERT(int_is_16_bits, sizeof(int) == 2u);
SC_ASSERT(long_is_32_bits, sizeof(long) == 4u);

/* The chain: every published offset is the one before it plus a size the compiler knows. The names
 * come from `game.h`, so a field renamed or resized in the engine breaks a build - on every cartridge
 * at once - rather than a gate three cartridges away. */
SC_ASSERT(off_weapon_card, SC_OFF_weapon_card == SC_OFF_health + sizeof(uint8_t));
SC_ASSERT(off_attached, SC_OFF_attached == SC_OFF_weapon_card + sizeof(uint8_t));
SC_ASSERT(off_attached_count, SC_OFF_attached_count == SC_OFF_attached + MAX_ATTACHED);
SC_ASSERT(off_room, SC_OFF_room == SC_OFF_attached_count + sizeof(uint8_t));
SC_ASSERT(off_room_is_player, SC_OFF_room == sizeof(player_t));
SC_ASSERT(off_room_length, SC_OFF_room_length == SC_OFF_room + ROOM_SIZE);
SC_ASSERT(off_deck, SC_OFF_deck == SC_OFF_room_length + sizeof(uint8_t));
SC_ASSERT(off_deck_length, SC_OFF_deck_length == SC_OFF_deck + DECK_SIZE);
SC_ASSERT(off_status, SC_OFF_status == SC_OFF_deck_length + sizeof(uint8_t));
SC_ASSERT(off_score, SC_OFF_score == SC_OFF_status + sizeof(game_status_t));
SC_ASSERT(off_must_complete, SC_OFF_must_complete_room == SC_OFF_score + sizeof(int16_t));
SC_ASSERT(off_potion_used, SC_OFF_potion_used_this_room == SC_OFF_must_complete_room + sizeof(uint8_t));
SC_ASSERT(off_engaged, SC_OFF_engaged == SC_OFF_potion_used_this_room + sizeof(uint8_t));
SC_ASSERT(off_engaged_count, SC_OFF_engaged_count == SC_OFF_engaged + CARDS_TO_COMPLETE_ROOM);
SC_ASSERT(state_size_covers_the_list, SC_STATE_SIZE == SC_OFF_engaged_count + sizeof(uint8_t));

#endif

#if defined(SC_TARGET_CART) && !defined(__SDCC)

/* The SNES's own layout, measured from 816-tcc's .ps: a two-byte `enum` (it sizes an enum as an
   `int`), a 76-byte state, and 4-byte far pointers. Pinned so that a compiler flag which packs the
   state, or a future field, shows up as a build failure on the port whose bytes change - not as a
   screenshot that looks almost right. */
SC_ASSERT(snes_status_size, sizeof(game_status_t) == 2u);
SC_ASSERT(snes_state_size, sizeof(game_state_t) == SC_SNES_STATE_SIZE);
SC_ASSERT(snes_pointer_is_far, sizeof(void *) == 4u);
SC_ASSERT(snes_int_is_16_bits, sizeof(int) == 2u);

/* The SNES chain, same shape as the handhelds': each published offset is the one before it plus a
   size, and the last field ends at the state's size. It is the two-byte `enum` that makes this list
   differ from the other, at `score` and everywhere after it. */
SC_ASSERT(snes_off_room_length, SC_SNES_OFF_room_length == SC_SNES_OFF_room + ROOM_SIZE);
SC_ASSERT(snes_off_deck, SC_SNES_OFF_deck == SC_SNES_OFF_room_length + sizeof(uint8_t));
SC_ASSERT(snes_off_deck_length, SC_SNES_OFF_deck_length == SC_SNES_OFF_deck + DECK_SIZE);
SC_ASSERT(snes_off_status, SC_SNES_OFF_status == SC_SNES_OFF_deck_length + sizeof(uint8_t));
SC_ASSERT(snes_off_score, SC_SNES_OFF_score == SC_SNES_OFF_status + sizeof(game_status_t));
SC_ASSERT(snes_off_must_complete,
          SC_SNES_OFF_must_complete_room == SC_SNES_OFF_score + sizeof(int16_t));
SC_ASSERT(snes_off_potion_used,
          SC_SNES_OFF_potion_used_this_room == SC_SNES_OFF_must_complete_room + sizeof(uint8_t));
SC_ASSERT(snes_off_engaged,
          SC_SNES_OFF_engaged == SC_SNES_OFF_potion_used_this_room + sizeof(uint8_t));
SC_ASSERT(snes_off_engaged_count,
          SC_SNES_OFF_engaged_count == SC_SNES_OFF_engaged + CARDS_TO_COMPLETE_ROOM);
SC_ASSERT(snes_state_size_covers_the_list,
          SC_SNES_STATE_SIZE == SC_SNES_OFF_engaged_count + sizeof(uint8_t));
/* The two lists agree up to the `enum`, and differ by exactly one byte after it: stated, so a reader
   knows which offsets are shared and which are the SNES's own. */
SC_ASSERT(the_lists_split_at_score,
          SC_SNES_OFF_score == SC_OFF_score + sizeof(game_status_t) - 1u);

#endif

#endif /* SCOUNDREL_ABI_H */
