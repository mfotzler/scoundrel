#include "player.h"

Weapon weapon_none(void) {
  Weapon weapon;
  weapon.card = card_of(SUIT_CLUBS, NO_CARD_RANK);
  weapon.attached_length = 0;
  return weapon;
}

bool weapon_is_equipped(Weapon weapon) { return weapon.card.rank != NO_CARD_RANK; }

Player create_player(void) {
  Player player;
  player.health = INITIAL_HEALTH;
  player.weapon = weapon_none();
  return player;
}

uint8_t cap_health(int health) {
  if (health > MAX_HEALTH) {
    return MAX_HEALTH;
  }
  if (health < 0) {
    return 0;
  }
  return (uint8_t) health;
}

Player equip_weapon(Player player, Card card) {
  /* The weapon the card replaces is discarded along with every monster attached to it, which is
   * why the new weapon starts out with nothing attached. */
  Player equipped = player;
  equipped.weapon = weapon_none();
  equipped.weapon.card = card;
  return equipped;
}

bool can_fight_with_weapon(Weapon weapon, Card monster) {
  size_t index;
  for (index = 0; index < weapon.attached_length; index++) {
    if (monster.rank >= weapon.attached[index].rank) {
      return false;
    }
  }
  return true;
}

void fight_monster(Player player, Card monster, bool use_weapon, Player *next) {
  /* A weapon that is not equipped, or one that cannot be used against this monster, is not used:
   * the player takes the monster's full damage and the weapon keeps what it had attached. */
  bool used = use_weapon && weapon_is_equipped(player.weapon) &&
              can_fight_with_weapon(player.weapon, monster);
  int damage = used ? (int) monster.rank - (int) player.weapon.card.rank : (int) monster.rank;
  if (used && damage < 0) {
    damage = 0;
  }

  Player fought = player;
  fought.health = cap_health((int) player.health - damage);
  if (used) {
    fought.weapon.attached[player.weapon.attached_length] = monster;
    fought.weapon.attached_length = player.weapon.attached_length + 1;
  }

  *next = fought;
}

void drink_potion(Player player, Card potion, Player *next) {
  Player drunk = player;
  drunk.health = cap_health((int) player.health + (int) potion.rank);
  *next = drunk;
}

bool is_dead(Player player) { return player.health == 0; }
