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
  REASON_ROOM_ALREADY_AVOIDED,
  /** Only the cards of the room in play can be engaged, and only 3 of them. */
  REASON_CANNOT_ENGAGE_CARD,
  /** Completing a room needs 3 engaged cards and a deck that can deal the next room. */
  REASON_CANNOT_COMPLETE_ROOM,
  /** Nothing can be done once the game is won or lost. */
  REASON_GAME_IS_OVER,
} Reason;

#endif /* SCOUNDREL_RULES_H */
