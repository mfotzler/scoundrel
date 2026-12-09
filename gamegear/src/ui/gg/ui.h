/* ui.h - the port's entry point, and the loop that never returns. */

#ifndef GG_UI_UI_H
#define GG_UI_UI_H

#include <stdint.h>

#include "src/game/game.h"
#include "src/ui/gg/gg_layout.h"

/* The game, pinned - and the pin is not a style choice, and neither is the way it is used.
 *
 * The Game Boy port's measured failure is the reason, and it is a portable class of failure, so
 * this port takes the rule on trust and checks it here: **a plain cross-translation-unit data
 * global is not resolved by that SDCC link.** The module that defines it plays its own `.bss`
 * object; the modules that reference it play an object at `$0000`, the cartridge's program bytes.
 * The screens drew `HEALTH 201/20 DECK 255` (201 is `0xC9`, a `ret`; 255 is `0xFF` padding), a
 * room of `0xFF`, and a deck whose 44 bytes summed to 60 890 - the padded tail of the ROM read as
 * card ids - while every engine predicate answered the buttons and `verified: true` held.
 *
 * Pinning both halves (the definition, and this `extern`) makes the address a compile-time constant
 * in every module, so the link has nothing to resolve. That is necessary, and on that port it was
 * not sufficient: in a module that only **declares** an `__at` symbol, the expression `&symbol`
 * compiles to a literal zero, and a `static T *g`'s value is folded the same way at the next call.
 * So no module spells `&game` except the one that defines it, and no module carries the state in a
 * variable across a call: every use site is the pinned **integer** cast to the pointer type, which
 * the compiler emits as a literal and which nothing can fold to zero.
 *
 * The probe is the check on this target: `probe.game_addr` (ui.c's `&game`) beside
 * `probe.state_ptr` (play.c's cast) and `probe.state_boot_match` (the argument `play_boot` was
 * handed, compared to its own constant). All three answer $DB00 on a build that plays the state it
 * dealt; the day they disagree, the port has two objects for one name.
 *
 * The host build has no pin, so the macro is the suite's own pointer there. */
#ifdef __SDCC
#define GS ((game_state_t *)(uintptr_t)STATE_RAM)
#else
#define GS gs_host
#endif
#ifndef __SDCC
extern game_state_t game;
#endif

/* The layout report (gg_layout.h): the sizes, every offset, the pinned pages, the linker's data
 * extent, and the frame's account. Filled at boot, read by the emulator checks, used by nothing in
 * the game. */
#ifndef __SDCC
extern layout_probe_t probe;
#endif

/* Publish the frame's counters. Called once per frame from ui_run, after the drawing. */
void ui_probe_report(void);

/* Bring the VDP up, put the tile bank and the palette in it, and run the game. */
void ui_run(void);

#endif /* GG_UI_UI_H */
