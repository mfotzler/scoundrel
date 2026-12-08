# Tasks

Progress tracker. Mark tasks `[x]` when done. Game logic lives in `src/game`, UI in `src/ui`; keep them separate.

## Phase 0 — Tech stack

- [x] Tech stack scaffold (TypeScript, Node 26 via nvm, Vitest, Stryker)
- [x] Separate game logic module (`src/game`) from UI module (`src/ui`)
- [x] README scripts subsection

## Phase 1 — Cards & deck

- [x] Card model: suits (diamonds/hearts/spades/clubs) and values (2–10, jack, queen, king, ace)
- [x] Card category mapping: diamonds = weapons, hearts = potions, spades/clubs = monsters
- [x] Numeric value mapping (jack 11, queen 12, king 13, ace 14)
- [x] Build the reduced 52-card deck (remove red face cards, plus Ace of Diamonds and Ace of Hearts)
- [x] Shuffle and draw from the top of the deck
- [x] Put cards at the bottom of the deck (for avoiding rooms)
- [x] Unit tests for deck construction and ordering

## Phase 2 — Rooms

- [x] Deal a room of 4 cards from the top of the deck
- [x] Avoid a room: move its 4 cards to the bottom of the deck
- [x] Enforce no-two-consecutive-avoids (must complete the next room after avoiding one)
- [x] No avoiding a room once a card of it is engaged (engaging commits the player to completing it)
- [x] Complete a room: track 3 of 4 cards engaged, keep the 4th as the carried card
- [x] Deal the next room: 3 new cards + the carried card
- [x] Unit tests for dealing, avoiding, and completing rooms

## Phase 3 — Engaging cards

- [x] Potions: restore health by card number, capped at 20
- [x] Discard potion after use; no health restored after the first potion in a room
- [x] Equip weapon: player keeps the weapon; previous weapon and its attached monsters are discarded
- [x] Monsters: deal damage by card number, without a weapon
- [x] Fighting with a weapon: damage reduced by weapon strength
- [x] Attach fought monsters to the weapon; only strictly lower-numbered monsters can then be fought with it
- [x] Full damage taken when the weapon cannot be used against the monster
- [x] Unit tests for potions, weapons, monsters, and weapon deterioration

## Phase 4 — Game loop, win/lose

- [x] Player state: health (starts at 20, capped at 20), equipped weapon, current room
- [x] Advance room by room: complete or avoid
- [x] Lose when health reaches 0 or less (capped at 0)
- [x] Win when there are not enough cards to deal the next dungeon room
- [x] Game over state (no further actions allowed)
- [x] Unit tests for the game loop and end conditions

## Phase 5 — Scoring

- [x] Score: negative sum of all monster values remaining in the dungeon deck
- [x] Score: add remaining hit points on winning
- [x] Unit tests for scoring in won and lost games

## Phase 6 — Terminal UI

- [x] Smoke harness (`npm run play`): rooms only — deal, avoid, engage, complete; no card effects yet
- [x] Render game state (health, weapon, current room cards, score)
- [x] Prompt: attempt or avoid the room
- [x] Prompt: choose which cards to engage, in order, and whether to use the weapon
- [x] Show game over screen with final score
- [x] Wire UI to game logic only (no game rules in the UI module)
- [x] Acceptance-style tests for UI flows (driven by scripted input)

## Phase 7 — Quality gates

- [x] Mutation tests pass Stryker thresholds (`src/game` only): 100% score
- [x] Coverage and mutation coverage for all game logic: 100% statements, branches, functions, lines
- [x] Lint/format: ESLint (flat config, type-aware rules via `tsconfig.eslint.json`) + Prettier; `npm run check` runs typecheck, lint, format check and tests

## Phase 8 — Web frontend (PWA)

- [x] Web UI module (`src/ui/web`) drives `src/game` only: no game rules of its own
- [x] App shell in `web/`: phone-sized layout, big tap targets, sticky status chips and menu, dark theme
- [x] Play by tapping: room cards, avoid the room, fight sheet with damage previews, auto-completed rooms
- [x] Game over screen with the final score
- [x] Leaderboard in localStorage: date/time and score only, best 10 kept, no server
- [x] Installable PWA: manifest, service worker (network first, cached offline), icons, phone viewport
- [x] Dev server serving the app shell and the compiled modules (`npm run web`, `HOST`/`PORT`)
- [x] Acceptance tests: the page provides every element the UI reaches for, manifest and icons resolve, leaderboard ordering and cap

## Phase 9 — Super Nintendo port (see `SNES_TASKS.md`)

- [x] The port merged: `snes/` plays (sprite cards, dungeon wall, HUD, messages) and carries the first
      port's testing style — the shared scenarios, the unit suite, the checked-in mutation list
- [x] The rules engine shaped like the TypeScript oracle: an engagement list, completing a room as an
      action of its own, a live score read from the state, the kept card dealt last, full damage when a
      worn-out weapon is used
- [x] Shared scenarios: `snes/fixtures/cases.txt` drives `tests/snes-fixtures.test.ts` and
      `snes/test/fixtures.c`, checksum-pinned, and both are green
- [x] Host gates: `make -C snes/test test` — rules 153 559 checks, UI 65 112 on a mocked SDK, scenarios 878
- [x] Mutation gate: `tools/mutants.tsv` states 159 wrong rules, `tools/mutate.sh` runs them through the
      host tests — 159 killed, 0 survived, source tree byte-identical; per-layer coverage recorded
- [x] Emulator CI: `./snes/tools/snes.sh luna` — 5 manifests on the real ROM (WRAM by symbol, OAM, PPU,
      DMA discipline, checkpoints inside `engage_card`), `5 passed, 0 failed, 0 skipped`
- [x] Container toolchain: pinned PVSnesLib 4.8.0 (sha256 verified), `RUNTIME=podman|docker`
- [ ] `fmt` for the C (the donor had `clang-format` over `src` and `tests`)
- [ ] Music (title screen, `snesmod`)

## Phase 10 — Scoring: the win forgives its leftovers

- [x] Winning scores the remaining hit points alone: monsters left in the deck are forgiven
- [x] Only a loss pays for the monsters remaining in the dungeon deck
- [x] Unit, fixture, and UI tests for both scoring paths
