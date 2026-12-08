/* Rules: the vocabulary the rule modules share.
 *
 * A rule that refuses an action says why with one of these ids, and the user interface turns the id
 * into text. A rule that fails without an id is a bug even when it refuses for the right reason.
 *
 * The cartridge compiler is older than the host one: 816-tcc has no _Static_assert, and no
 * declaration in the first clause of a for, which is why a static check is a typedef here and why
 * loop counters are declared before their loop. TOOLCHAIN.md records what the compiler accepts.
 *
 * The other thing the cartridge compiler has is a 65816 assembler that addresses the stack of a
 * function through one label, with 8 bit displacements. A struct the size of the deck is bigger
 * than that room, so the rules hold their state the way the cartridge can address it:
 *
 * - an aggregate (a deck, a dungeon, a player, a game) is never returned by value: every one of
 *   them comes out through an out parameter, because returning one makes the caller keep a copy of
 *   it in its own stack frame;
 * - a function that takes an aggregate by value keeps no aggregate of its own in its frame: the
 *   parameter is read and the result is written into the out parameter, because a local copy puts
 *   every access to the parameter past the displacement the assembler can encode;
 * - a function that hands an aggregate on, or hands back a field of one, names what it hands on in
 *   a local: a function the compiler gives no frame at all gets no label for the assembler to
 *   address its parameters through, and that is an unresolved reference at link time. A field is
 *   named with `volatile` so the compiler cannot hold it in a register instead, an aggregate needs
 *   no qualifier because the compiler has nowhere to put a copy of it but the frame.
 *
 * TOOLCHAIN.md records the assembler and linker errors that were the measurement for that.
 */
#ifndef SCOUNDREL_RULES_H
#define SCOUNDREL_RULES_H

/** A check the compiler has to pass, with a name for the failure. The cartridge has no keyword for
 * one, so there it is an array of an object that does not exist when the check fails. */
#ifdef SCOUNDREL_HOST
#define SCOUNDREL_STATIC_ASSERT(name, condition) _Static_assert(condition, #name)
#else
#define SCOUNDREL_STATIC_ASSERT(name, condition) typedef int name[(condition) ? 1 : -1]
#endif

typedef enum {
  /** The action was allowed. */
  REASON_OK = 0,
  /** The player may not avoid a room after avoiding one. */
  REASON_ROOM_ALREADY_AVOIDED,
  /** The player may not avoid a room after engaging one of its cards. */
  REASON_ROOM_ALREADY_ENGAGED,
  /** Only the cards of the room in play can be engaged, and only 3 of them. */
  REASON_CANNOT_ENGAGE_CARD,
  /** Completing a room needs 3 engaged cards and a deck that can deal the next room. */
  REASON_CANNOT_COMPLETE_ROOM,
  /** Nothing can be done once the game is won or lost. */
  REASON_GAME_IS_OVER,
} Reason;

#endif /* SCOUNDREL_RULES_H */
