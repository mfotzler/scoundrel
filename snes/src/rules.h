/* Rules: the vocabulary the rule modules share.
 *
 * A rule that refuses an action says why with one of these ids, and the user interface turns the id
 * into text. A rule that fails without an id is a bug even when it refuses for the right reason.
 */
#ifndef SCOUNDREL_RULES_H
#define SCOUNDREL_RULES_H

typedef enum {
  /** The action was allowed. */
  REASON_OK = 0,
  /** The player may not avoid a room after avoiding one. */
  REASON_AVOID_AFTER_AVOID,
  /** Only the cards of the room in play can be engaged, and only 3 of them. */
  REASON_CANNOT_ENGAGE_CARD,
  /** Completing a room needs 3 engaged cards and a deck that can deal the next room. */
  REASON_CANNOT_COMPLETE_ROOM,
  /** Only the cards of the room that was engaged can be discarded. */
  REASON_CANNOT_DISCARD_CARD,
  /** A weapon is used on a monster it can no longer be used against. */
  REASON_WEAPON_CANNOT_BE_USED,
  /** The game is won, or lost, and nothing else can be done. */
  REASON_GAME_IS_OVER,
} Reason;

#endif /* SCOUNDREL_RULES_H */
