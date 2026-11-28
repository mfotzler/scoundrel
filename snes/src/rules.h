/* Rules: the vocabulary the rule modules share.
 *
 * A rule that refuses an action says why with one of these ids, and the user interface turns the id
 * into text. A rule that fails without an id is a bug even when it refuses for the right reason.
 *
 * The cartridge compiler is older than the host one: 816-tcc has no _Static_assert, and no
 * declaration in the first clause of a for, which is why a static check is a typedef here and why
 * loop counters are declared before their loop. TOOLCHAIN.md records what the compiler accepts.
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
  /** Only the cards of the room in play can be engaged, and only 3 of them. */
  REASON_CANNOT_ENGAGE_CARD,
  /** Completing a room needs 3 engaged cards and a deck that can deal the next room. */
  REASON_CANNOT_COMPLETE_ROOM,
  /** Nothing can be done once the game is won or lost. */
  REASON_GAME_IS_OVER,
} Reason;

#endif /* SCOUNDREL_RULES_H */
