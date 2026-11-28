# Overview

This is an implementation of the single player card game, Scoundrel.

# Tech

This is a typescript project using nvm and node 26. The user interface is separate from the game logic. The first user interface will be a command line terminal one.

Unit tests and mutation tests are a must. We want good code quality.

## Modules

- `src/game` — game logic only: cards, deck, dungeon rooms, player (health and weapons), and the game itself (win, loss, score). No UI imports.
- `src/ui/cli` — the command line terminal UI: drives `src/game` and renders it. No game rules of its own.

## Scripts

- `npm run build` — compile TypeScript to `dist/`
- `npm run typecheck` — typecheck without emitting
- `npm run lint` — ESLint (flat config, type-aware rules)
- `npm run format` — Prettier write; `npm run format:check` to check only
- `npm test` — run unit tests with Vitest
- `npm run test:watch` — run unit tests in watch mode
- `npm run mutation` — run mutation tests with Stryker
- `npm run check` — typecheck, lint, format check and tests together
- `npm run play` — build, then play in the terminal (`node dist/ui/cli/index.js`)

# Rules

The user is dealt no cards. The general game loop is the user will go through a dungeon room by room until they complete all the rooms, or run out of health.

## Health

The user starts with 20 health. Their health cannot surpass 20. Game over if they reach 0 or less health (capped at 0).

## Cards

This game is played with a standard 52 card deck. However, all red (diamond and heart) face cards are removed, as well as the Ace of Diamonds and Ace of Hearts.

Diamonds represent weapons.
Hearts represent potions.
Spades and Clubs represent enemies.

## Dungeon rooms

When entering a room, 4 cards are drawn from the top of the deck. The player has two options: 1) attempt to complete the room or 2) avoid the room.

### Avoiding the room

The 4 cards are put at the bottom of the deck. They must be dealt with later.

The user may avoid as many times as they like. However, the user may NOT avoid two rooms in a row. If they avoid a room, they must complete the next one.

### Completing the room

To complete the room, the user must engage 3 of the 4 cards in any order. Upon completing the room by engaging 3 cards, a new room is dealt. This is done by dealing 3 new cards and keeping the last card from the completed room.

## Engaging cards

### Potions

Potions (heart cards) will restore your health based on the number of the card. A 3 of hearts will restore 3 hit points. You cannot exceed 20 hit points.

After a potion has been used, its card is discarded.

Only one potion may be consumed per room. If a second potion card is engaged in the same room, the card is discarded and no health is restored.

### Weapons

Weapons (diamond cards) are used to mitigate the damage done by monsters (spades and clubs).

When a weapon is engaged, the player hangs on to it and "equips" it.

If the player already had a weapon, that weapon is discarded along with any monsters attached to it.

The strength of a weapon is its number. The 10 of diamonds will mitigate 10 points of damage from any monster it is used on.

### Monsters

Monsters (spades and clubs) deal damage based on their number. 2-10 is self-explanatory. Jack is 11 damage. Queen is 12. King is 13, and Ace is 14.

After a monster is fought, its card is discarded.

## Fighting a monster

The user may choose to use or not use their weapon when fighting a monster.

When fighting a monster, damage is reduced by the weapon used.

If a 4 of clubs is fought with a 2 of diamonds, the user receives 2 damage. (4-2 = 2)
If a 6 of spades is fought without a weapon, the user receives 6 damage.

## Using a weapon

When a weapon is used, the monster is attached to that weapon. Subsequently, only monsters with a lower number may be fought with that weapon. You can think of it like the weapon deteriorating.

For example, if a 6 of clubs is fought with the 4 of diamonds, then it may not be used to fight a 7 of spades. It may fight a 2,3,4, or 5 level monster though.

With each additional monster fought, that monster is attached to the weapon. It becomes less and less effective.

But the damage mitigated by the weapon never changes, only what it can be used against. If the weapon can't be used against the engaged monster, the player must take the full damage of that monster.

Getting a new weapon will wipe out any attached monster cards.

# Winning and Losing

The game is won if there are not enough cards to deal the dungeon room.

The game is lost if the user reaches 0 or less hit points.

# Scoring

The user receives negative score for the sum of all monsters remaining in the dungeon deck. In the winning case, the user receives positive score for their remaining hit points.
