#include "player.h"

void weapon_none(Weapon *out) {
  out->card = NO_CARD;
  out->attached_length = 0;
}

bool weapon_is_equipped(Weapon weapon) { return weapon.card != NO_CARD; }

void create_player(Player *out) {
  out->health = INITIAL_HEALTH;
  weapon_none(&out->weapon);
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

void equip_weapon(Player player, Card card, Player *next) {
  /* The weapon the card becomes, and nothing more: the weapon the card replaces is discarded along
   * with every monster attached to it, which is why the new weapon starts out with nothing attached.
   * The new weapon is named in a local the assembler can address: see rules.h. */
  Weapon equipped;
  equipped.card = card;
  equipped.attached_length = 0;

  *next = player;
  next->weapon = equipped;
}

bool can_fight_with_weapon(Weapon weapon, Card monster) {
  size_t index;
  for (index = 0; index < weapon.attached_length; index++) {
    if (card_rank(monster) >= card_rank(weapon.attached[index])) {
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
  int damage = used ? (int) card_rank(monster) - (int) card_rank(player.weapon.card)
                    : (int) card_rank(monster);
  if (used && damage < 0) {
    damage = 0;
  }

  *next = player;
  next->health = cap_health((int) player.health - damage);
  if (used) {
    next->weapon.attached[player.weapon.attached_length] = monster;
    next->weapon.attached_length = player.weapon.attached_length + 1;
  }
}

void drink_potion(Player player, Card potion, Player *next) {
  *next = player;
  next->health = cap_health((int) player.health + (int) card_rank(potion));
}

bool is_dead(Player player) { return player.health == 0; }
