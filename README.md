# Overview

This is an implementation of the single player card game, Scoundrel.

# Tech

This is a typescript project using nvm and node 26. The user interface is separate from the game logic. There are two user interfaces in TypeScript: a command line terminal one and a web frontend that plays on a phone. There are also three cartridge ports, in C: a Super Nintendo one in `snes/`, a Game Boy one in `gb/`, and a Sega Game Gear one in `gamegear/`.

Unit tests and mutation tests are a must. We want good code quality.

## Modules

- `src/game` — game logic only: cards, deck, dungeon rooms, player (health and weapons), and the game itself (win, loss, score). No UI imports.
- `src/ui/cli` — the command line terminal UI: drives `src/game` and renders it. No game rules of its own.
- `src/ui/web` — the web frontend: drives `src/game` in the browser and keeps finished runs in a localStorage leaderboard. No game rules of its own. The app shell it renders into lives in `web/`.
- `common/src/game` — the same rules in pure C, **one copy compiled by all three cartridges** (65816, sm83, z80): no hardware includes, no allocation, integers only. Tested on the host by every port, and against the shared scenarios the TypeScript reads (`snes/fixtures/cases.txt`). `common/test` is the rules suite and the shared-scenario runner, compiled by all three ports' test builds; `common/tools/engine_sync.py` bans a port from owning a copy of either. `research/common-library/` is the measurement that moved them.
- `snes/src/ui/snes` — the cartridge UI on PVSnesLib: sprites, the text console, the pad. No game rules of its own.
- `gb/src/ui/gb` — the cartridge UI on the Game Boy's tile map: 20×18 tiles, the card faces and glyphs as background tiles, the cursor as sprites, the `JOYP` pad. No game rules of its own.
- `gamegear/src/ui/gg` — the cartridge UI on the Game Gear's VDP: the 20×18 tile grid inside the console's visible 160×144 window, the faces and glyphs as 4bpp planar background tiles, the cursor as four sprites, the port `$BF`/`$DC` pad. No game rules of its own.

## Scripts

- `npm run build` — compile TypeScript to `dist/`
- `npm run watch` — compile TypeScript to `dist/` on every change
- `npm run typecheck` — typecheck without emitting
- `npm run lint` — ESLint (flat config, type-aware rules)
- `npm run format` — Prettier write; `npm run format:check` to check only
- `npm test` — run unit tests with Vitest
- `npm run test:watch` — run unit tests in watch mode
- `npm run mutation` — run mutation tests with Stryker
- `npm run check` — typecheck, lint, format check and tests together
- `npm run play` — build, then play in the terminal (`node dist/ui/cli/index.js`)
- `npm run web` — build, then serve the web frontend (`node scripts/serve-web.mjs`)
- `npm run dev` — serve the web frontend while `dist/` rebuilds on every change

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

The user may avoid as many times as they like. However, the user may NOT avoid two rooms in a row. If they avoid a room, they must complete the next one. Nor may they avoid a room once they have engaged any card of it: an engaged room must be completed.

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

The user receives negative score for the sum of all monsters remaining in the dungeon deck when they lose. In the winning case, the user receives positive score for their remaining hit points, and the monsters left in the deck are forgiven.

# Cartridge Ports

The rules are one module in C: `common/src/game`, compiled by all three cartridges — the SNES's
65816, the Game Boy's sm83 and the Game Gear's z80 — from the same bytes. It used to be three
one copy, where it used to be three byte-identical copies kept in step by a test; `research/common-library/` is the measurement that
ended that, and `common/tools/engine_sync.py` is the gate that keeps it true: no port tree owns an
engine file, and every port's build names the shared tree. The rules suite is shared the same way —
`common/test/{test_rules.c,fixtures.c,test.h}` compiles in all three ports' test builds — and
`snes/tools/mutants.tsv` was already shared by reference, so a wrong rule is now caught by three
gates over one file. The engine's **layout** is shared too — `common/src/game/scoundrel_abi.h` publishes
the state's field offsets once, chains them so a compiler proves they add up, and asserts the widths on
all three cartridge compilers (42 asserts; 27 compiled per handheld, 22 by the SNES). That pin is what
found the ports do not agree: 816-tcc sizes an `enum` as an `int`, so the SNES's state is **76** bytes and
`score` sits at +68, one above the handhelds' +67. `snes/fixtures/cases.txt` is a set of scenarios all four implementations read,
and the checksum at the end of the file proves the runners read the
same bytes. That file is the oracle: when a rule changes, it changes first, regenerated from the
TypeScript by `node snes/tools/gen_fixtures.mjs`.

## Super Nintendo

`snes/` is the same game on a cartridge: the rules rebuilt in pure C, the cards drawn as sprites, and
the dungeon wall painted into the text layer. `snes/README.md` is that port's own document — the
toolchain research, the frame budget, the art pipeline, and everything the emulator measured.

The gates, beside the npm ones:

- `npm run check` — typecheck, lint, format check and tests, the shared scenarios included
- `make -C snes/test test` — the rules unit tested (153 580 checks), the cartridge UI against a mocked SDK (65 112), the shared scenarios (878)
- `./snes/tools/snes.sh mutation` — 159 wrong rules stated one at a time in the C source, every one caught by those tests
- `./snes/tools/snes.sh rom` — build `snes/scoundrel.sfc` (pinned PVSnesLib 4.8.0 in a container: `RUNTIME=podman|docker`)
- `./snes/tools/snes.sh sdk` — build that SDK's tools from their pinned sources, in the same container, at `-march=x86-64-v2`, for a CPU below the shipped binaries' x86-64-v3; `SNES_SDK=v2 … rom` with it gives the record cart, `ae5cb00a…` (measured 2026-12-10 at `0713d15`)
- `./snes/tools/snes.sh luna` — play the ROM as CI: 5 manifests assert WRAM by symbol, the sprite layer, the PPU, the DMA discipline, and checkpoints inside the engine's own routines

## Game Boy

`gb/` is the same game on a Game Boy: 32 KB, DMG only, the cards and text as background tiles from a
generated 256-tile pool, the cursor as sprites. `gb/README.md` is that port's document — the work-RAM
layout, the frame budget, the build manifest, and the platform's traps as they were met.

- `make -C gb/test test` — the rules unit tested (153 580 checks), the screens against a mocked Game Boy runtime (481), the shared scenarios (878), and the two-port engine sync (8 files, byte for byte)
- `./gb/tools/gb.sh mutation` — the same 159 wrong rules, applied to this engine copy: **159 killed**
- `./gb/tools/gb.sh art` — regenerate the tile pool, then check it (a tile index that points at the wrong bitmap is silent on this platform)
- `./gb/tools/gb.sh rom` — the romdev build manifest `scoundrel.gb` is made from, and the eight checks the ROM is held to on the emulator

## Game Gear

`gamegear/` is the same game on a Game Gear: 32 KB, Z80, 12-bit colour, the cards and text as
background tiles from a generated 256-tile pool and the cursor as four sprites, laid out for the
console's visible **160×144** window — 20 columns × 18 tiles, the Game Boy's grid, at name-table column
6, row 3. `gamegear/README.md` is that port's document — the work-RAM pages, the frame boundary as the
hardware answers it, the tear budget, the build manifest, and the platform's traps as they were met.

- `make -C gamegear/test test` — the rules unit tested (153 580 checks), the screens against a mocked Game Gear runtime (3 221), the shared scenarios (878), and the engine sync — the ban, measured 2026-12-09: one engine of 9 files and 817 lines (`848312bf…`), and no port owns a copy of it
- `./gamegear/tools/gg.sh mutation` — the same 159 wrong rules, applied to this engine copy: **159 killed**
- `./gamegear/tools/gg.sh art` — regenerate the tile pool, then check it, and `format`/`cram` — what the emulator's own picture says the tile format and the palette are
- `./gamegear/tools/gg.sh rom` — the romdev build manifest `scoundrel.gg` is made from, the header step that makes the image a Game Gear cartridge, and the 21 checks the ROM is held to on the emulator
- `./gamegear/tools/gg.sh shot FILE --expect TEXT` — a screenshot decoded back into 18 rows of 20 characters, so a claim that the cartridge draws a screen is a string match on the picture: the room decodes as `9D 6D 5S KS` and the end panel as `THE 7C HITS YOU FOR 4` — the face's own spelling of the card, which is the notation every card name on this port uses. The decode is not a look at the picture, and the port learned the difference the hard way: a build whose glyphs were hairlines decoded as `SCOUNDREL / A CARD CRAWL / PRESS START` and read perfectly to a player as garbage, so the screenshot is looked at as well, and `tools/check_art.py` answers the art's bytes to the canvas the generator drew
- `gamegear/diag/diag.c` — a second, tiny cartridge to hand someone whose screen is garbled: the same VDP setup, no game code, a 16-tile palette bar that is 16 colours on a core reading 4bpp planar and stripes on one reading nibbles, and `$BF`, the V-counter, the frame and START counts printed as glyphs
- To play it: the **unzipped `gamegear/scoundrel.gg`** (`1af2676e…`) — built from source, not in git, like the other two cartridges: `./gamegear/tools/gg.sh rom` prints the romdev manifest and runs the header check against the ROM in the tree — in a Game Gear core with **System hardware: `auto`** and **Game Gear Extended Screen: Disabled**. Genesis Plus GX chooses the console from the **file name**, so a `.bin`/`.zip` of it runs in Mega Drive mode and a pinned Master System setting reads its 4bpp tiles as 2bpp — in both, the layout lands where the game put it and every glyph is mangled. `gamegear/README.md` has the three modes side by side, from the core's source, and the section after them: a player's "all garbled up" report that was **not** a mode, and the art's byte format that was the cause

A rule change is finished when all four sides are green: `npm test`, `make -C snes/test test`,
`make -C gb/test test`, `make -C gamegear/test test`, and the mutation gate — on all three engine
copies — still killing every mutant.

## Research: one library for three ports

`research/common-library/` measures what the three cartridge ports duplicate and what they cannot
share. Headline numbers, all re-runnable with `python3 research/common-library/census.py`: **11 files
are byte-identical across all three ports — 5 272 redundant lines**, the engine's 552 and the rules
suite's 2 084, kept in step by a sync test; **26 UI functions are byte-identical between the Game Boy
and Game Gear (396 lines) and 9 more sit at ≥ 90 %**, so 632 lines of one screen model are written
twice; the mutation gate runs **three times over one engine** (477 mutant compiles a sweep) on a list
that is already shared by reference.

- **Landed, and every cartridge hash held**: the engine, `test_rules.c`, `fixtures.c`, `test.h` and the
  mutation list are one copy in `common/`, and the layout is asserted in `scoundrel_abi.h`.
  `ae5cb00a…` `.sfc`, `28a695bb…` `.gb`, `1af2676e…` `.gg` — byte-identical through every phase,
  because the toolchain is deterministic and no ROM source embeds a path, so "nothing changed" is a hash,
  not a promise. The rules suite counts what it counted: 153 580 checks in all three ports, 878 shared
  scenarios, 159 mutants killed by each port's gate over one file.
- **Landed, phase 0, and it earned its keep**: the first SNES build with the ABI header failed, because
  the widths do not agree — 816-tcc's `enum` is 2 bytes, so its state is 76 and the field offsets split
  at `score`. Two comments in this tree claimed the two families matched; they are corrected in place,
  and three gates now read the published numbers: `snes/tools/abi_probe.sh` (816-tcc's widths, out of
  its own assembly), `gamegear/tools/gg_probe.mjs` (the cartridge's offsets against the header, 14 of
  14, exit 1 on a mismatch) and `snes/tools/manifest_offsets.py` (every `ui_game+N` in the SNES's luna
  manifests, 12 reads, all named).
- Shareable with a seam, for two ports of three: the 8-bit UI kernel. Its boundary is measured — the
  seven UI functions below 70 % similarity are exactly the hardware ones.
- Not shareable, measured: the renderers (the handheld shims share 3 names of 17; the SNES SDK's 45
  names share none with them), the art formats and their encoders and gates, the frame boundary, CRT0
  and linker pages, ROM headers, mocks, screenshot decoders, and each cartridge's own emulator gate.
- The duplication's price, paid twice: the seed printed **narrow and signed** on both handhelds, and
  the copy of the drawing code decided its own fate. The Game Gear's was fixed (`7923fec`,
  `SEED -31003` → `SEED 2197328771`); the Game Boy's shipped that way until 2026-12-09, when its
  cartridge was measured printing `SEED -575` for a run dealt from 4 055 629 249. The fix is the
  Game Gear's, and on its own branch (`gb-seed-print`) with its own suite checks and an A/B gate —
  the same script on the pre-fix cart and the fixed one, the same run, `SEED -575` against
  `SEED 4055629249`. The Game Boy's ROM bytes move with it: `28a695bb…` → `bd0f4c7b…`, and the
  pre-fix commit rebuilt in a worktree reproduces `28a695bb…` byte for byte, so the hash is the
  fix and not the toolchain.

# Web UI

`npm run web` builds and serves the web frontend. The server prints a localhost url and the lan urls, so a phone on the same network plays it straight from the browser.

While developing, `npm run dev` serves the frontend and keeps rebuilding `dist/` on every change: no server restart, no bundler step. A browser reload shows the latest compile.

- Played by tapping: the room's cards, avoiding the room, and a fight sheet that shows the damage each way would take. A cancel button backs out of the sheet without engaging, so thinking it over costs nothing. A room completes itself once 3 of its 4 cards are engaged, so there is nothing to confirm.
- The leaderboard is localStorage only: the best 10 scores, each shown with the date and time it was earned. Nothing goes to a server.
- The dungeon in play is saved in localStorage too, rooms cleared and all: tap over to the rules page, close the tab, reopen it tomorrow, and the same room is dealt where you left it. A finished game wipes its own save — by then the leaderboard holds the score.
- Installable as a PWA: `web/manifest.webmanifest`, the icons in `web/icons/` (drawn by `scripts/make-icons.py`), and `web/sw.js` caching network first — every deploy is instantly live, every finished game plays offline. The manifest, the worker, and the icons speak relative paths only, so they install from the Pages folder, a subdirectory, or the domain root alike; tests watch that no root path ever creeps in.
- The rules page (`web/rules.html`) hangs off the menu: the whole game explained on the phone you play it on. It is prose only — no module, no buttons beyond the way back.
- A **console port, in the page**: the menu offers the port for every cartridge whose cart is pinned, and as of 2026-12-10 that is all three. `npm run emulators:build` recompiles each port's ROM of record into a self-contained `.wasm` (romdev's static recompile — gambatte, Genesis Plus GX, snes9x), and the page fetches it, instantiates it with an empty import object and drives it. The served bytes, from `web/emulators/manifest.json`: `gb.wasm` 1 866 015 B `734bfb59…` (from `bd0f4c7b…`), `gamegear.wasm` 4 614 274 B `473295b3…` (from `1af2676e…`), `snes.wasm` 42 698 264 B `ff7bb5a0…` (from the record's `ae5cb00a…`). No emulator is in git — the carts are build outputs, gitignored, and the manifest is the one committed artifact, so the pin is the claim. Two gates, both in the deploy workflow: `npm run emulators:check` (the bytes match the pin, and the page's own host draws the pinned frame) and `npm run emulators:pads` (36 button-bit runs against a control run on the 3 pinned carts, against the record in `scripts/pad_probe.mjs`, and every bound key's promise held against what the cartridge itself printed). The key table is **per port**, `src/ui/emulator/pads.ts`, because measurement says the two handhelds' face bits are the opposite way round, the SNES's face bits are the **Game Boy's** order (`1<<1` is its A: `z` engages, and the cart prints `THE 3S HITS YOU FOR 3` with health 20 → 17), and the SNES's weapon key is the bit its header names Y. Each key carries the promise the page makes and the console's own word for the button, and the hint under the pad is built from those promises, so the sentence and the bits cannot disagree. The 42.7 MB of `snes.wasm` is the core, not the cartridge: `node scripts/wasm_sections.mjs` measures it 94.349% wasm code — 256 `shardN` functions, the recompiler's translated core, 94.148% of the file — and **0.61% cartridge image** (one data segment of 262 144 B at linear `0x100000`), 1 158 901 B under `gzip -9 -c`. The core's own note inside the file — `romdev.recompile` — says what that code is licensed as: snes9x `LicenseRef-snes9x AND LGPL-2.1-or-later`, "non-commercial, the cart may not be sold or used commercially, and the licence must go with every copy"; the Game Gear's Genesis Plus GX the same shape, the Game Boy's gambatte `GPL-2.0-only AND MIT`. So this page serves the carts for nothing, sells nothing and keeps no emulator in git, and a version that charges for anything drops the SNES and Game Gear carts. All three carts measure `peakSample 0`, so the manifest says `hasAudio: false` and the page promises no sound. The whole record, with the measurements and the follow-ups: `research/wasm-emulators/README.md`. To build a new game in this shape, from the shared engine to the pad gate, `guidance/` is the sequence, the gates and the traps — a directory that copies into a new repo as that repo's guidance.
- Deploy: the page reaches its stylesheet and UI module through relative paths, so the files of `web/` — both pages and the stylesheet — and `dist/` drop side by side into any folder on the server, the domain root included, and play from that folder's url. GitHub Pages is preassembled for you: `.github/workflows/deploy-pages.yaml` compiles and publishes the frontend on every push to main — the SNES ROM in the port's own container, the three carts from it, and the two cart gates — turn it on once under Settings → Pages → Source: GitHub Actions.

`HOST` and `PORT` steer the dev server (it listens on `0.0.0.0:4173` by default). The browser loads the modules `tsc` emitted: there is no bundler.
