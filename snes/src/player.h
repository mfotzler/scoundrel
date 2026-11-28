/* Player: hit points, the equipped weapon, and what engaging a card does to them.
 *
 * Mirrors src/game/player.ts.
 */
#ifndef SCOUNDREL_PLAYER_H
#define SCOUNDREL_PLAYER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cards.h"

/** Hit points are capped here, and 20 is what the player starts with. */
#define MAX_HEALTH 20
#define INITIAL_HEALTH MAX_HEALTH
/** There is no card of rank 0, which is how a struct that cannot be absent says "no weapon". */
#define NO_CARD_RANK 0

/** The weapon in play, and the monsters fought with it. */
typedef struct {
  Card card;
  /** Monsters fought with this weapon. Each one narrows what the weapon can still be used against,
   * without changing the damage it mitigates. */
  Card attached[MAX_ATTACHED_MONSTERS];
  size_t attached_length;
} Weapon;

typedef struct {
  uint8_t health;
  Weapon weapon;
} Player;

/** A weapon is equipped when it is a card, and none is not. */
Weapon weapon_none(void);
bool weapon_is_equipped(Weapon weapon);

/** A player at full hit points, with nothing equipped. */
Player create_player(void);
/** Hit points are capped at 20 and floored at 0, and 0 hit points ends the game. */
uint8_t cap_health(int health);

/** Equipping a new weapon discards the one it replaces, and the monsters attached to it. */
Player equip_weapon(Player player, Card card);

/** A weapon deteriorates with every monster fought with it: it may only be used against monsters
 * lower than every monster already attached to it. */
bool can_fight_with_weapon(Weapon weapon, Card monster);
/** Fights a monster. With the weapon the damage is the monster's rank less the weapon's, and the
 * monster is attached to the weapon; without it, the damage is the monster's rank and the weapon
 * keeps whatever was attached to it. */
void fight_monster(Player player, Card monster, bool use_weapon, Player *next);

/** A potion heals its rank in hit points, up to the cap. */
void drink_potion(Player player, Card potion, Player *next);

/** 0 hit points ends the game. */
bool is_dead(Player player);

#endif /* SCOUNDREL_PLAYER_H */
