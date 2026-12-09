/* ui.h - the port's entry point, and the loop that never returns. */

#ifndef GB_UI_UI_H
#define GB_UI_UI_H

#include <stdint.h>

#include "src/game/game.h"
#include "src/ui/gb/gb_layout.h"

/* The game, pinned - and the pin is not a style choice. **This link does not resolve a plain
 * cross-translation-unit data global: the referencing module gets address $0000.** Measured on the
 * build that left `game` in the linker's data: `ui.c`, which defines it, reported `&game` as `$C171`
 * (its .bss, cleared by the crt0, reading health 0), while `play.c`, which plays it, reported
 * `$0000` - the cartridge's own program. Every engine call handed the state's address as ROM address
 * zero, where a write is ignored and every read is the same byte forever: the screens drew
 * `HEALTH 201/20 DECK 255` (201 is `0xC9`, a `ret` in the program, and 255 is `0xFF` padding),
 * `state_deck_sum` was 60 890 (44 bytes of `0xFF`), and the decoded HUD asked for 23 columns of a
 * 20-column screen. None of that reads like a link: it reads like a state with odd numbers, and the
 * game kept answering its buttons - a predicate reading program bytes answers *something*, and
 * "TOO LATE TO AVOID" is what an all-`0xFF` room says.
 *
 * An annotation makes the address a compile-time constant in every module, so there is nothing left
 * to resolve at link time - which is why the sprite page, the probe and the staged map, all
 * annotated and all shared across modules, have always worked. So both halves carry it: the
 * definition in `ui.c` and this `extern`. `probe.game_addr` (ui.c spelling `&game`) beside
 * `probe.state_ptr` (play.c spelling the pointer it hands the engine) is the check that the two
 * halves are one object; the build whose annotated definition met a bare `extern` gave the modules
 * two objects, and the probe is what told them apart.
 *
 * Pinning both halves is necessary, and it is not sufficient. The pinned build still played a state
 * the engine had never dealt - health 201, deck_length 255, 44 cards of `0xFF`, the deck's bytes
 * summing to 60 890 - and the disassembly says why, one instruction at a time:
 *
 *   - In the module that **defines** the symbol, `&game` compiles to the pin: at $6232,
 *     `ld de,$D800` (bytes `11 00 d8`) before `call _play_boot`.
 *   - In the module that only **declares** it, the same expression compiles to a literal zero: at
 *     $4DB1, `ld de,$0` (bytes `11 00 00`) as the state argument of `screen_show`. The compiler
 *     folded the value; there is no relocation in those three bytes for the linker to fix, which is
 *     why an annotated `extern` did not help, and why the numbers it read were the program's first
 *     bytes (`0xC9` = health 201, `0xFF` = 255, and the 255-byte deck window from $0000 sums to
 *     60 890 - the only such window in the image, at offset zero).
 *   - A `static game_state_t *g` assigned the state in one function is folded the same way at the
 *     next function's call, so a variable is not a way around it either.
 *   - Argument passing is not the defect: the `calltest` probe (its own module, three arguments
 *     spelled as constants) comes back with `34 12` for the `uint16_t`, `de 00 00 00` for the
 *     `uint32_t` and `00 d8` for the pointer, and the disassembly matches it - the first argument
 *     travels in `de`, the rest on the stack at `sp + 4` and up.
 *
 * So the cartridge never spells `&game` outside `ui.c`, and never carries the state in a variable:
 * every use site is the pinned **integer** cast to the pointer type, which the compiler emits as a
 * literal, and which nothing can fold to zero. `probe.state_ptr` publishes that literal; on this
 * build it answers $D800 beside `probe.game_addr`'s $D800. The host build has no pin, so the macro
 * is the suite's own pointer there. */
#ifdef __SDCC
#define GS ((game_state_t *)(uintptr_t)STATE_RAM)
#else
#define GS gs_host
#endif
extern GB_AT(STATE_RAM) game_state_t game;

/* The layout report (gb_layout.h): the state's sizes, every field's offset, the pinned pages, and
 * the frame count. Filled in at boot, read by the emulator checks, used by nothing in the game. */
extern GB_AT(PROBE_RAM) layout_probe_t probe;

/* Publish the frame count. Called once per frame from ui_run, after the drawing. */
void ui_probe_report(void);

/* Boot the LCD, put the tile pool in VRAM, and run the game. */
void ui_run(void);

#endif /* GB_UI_UI_H */
