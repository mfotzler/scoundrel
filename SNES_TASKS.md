# SNES merge tasks

Tracker for the `snes` branch: merging the two SNES ports into one. `snes/` is the port that
**plays** - sprite cards, a dungeon wall, a headless UI suite, emulator CI - and `snes-original/`
is the port that was **proven**: shared scenarios both implementations read, a checked-in mutation
list, and a host unit suite. The goal is the first with the second's testing style.

## Decisions, already made

| Question | Answer |
| --- | --- |
| Where does the merged port live? | `snes/`. `snes-original/` is the donor: its tests, scenarios and tooling get grafted, then it goes. |
| Which engine wins? | `snes/`'s (`src/game/{cards,deck,game,rng}`). The shared scenarios are the oracle, so where the engine did not satisfy them, the **engine moved**. |
| What is grafted? | `fixtures/cases.txt` + `tools/gen_fixtures.mjs` + a C scenario runner; the mutation gate (`mutants.tsv`, `mutate.sh`, `make mutation`); `snes-original`'s unit cases as the test bodies, on its `test.h` harness. |
| What is dropped? | `snes-original`'s screen and its pipeline: `cart/`, `art/tiles.txt`, `tools/tiles.mjs`, `snes.mk`, `research/`, `TOOLCHAIN.md`. The generated art, sprites, wall and mock-SDK tests are the ones we keep. |
| UX | Untouched. Where the rules gained an action the player never presses for, the UI takes it itself. |
| Build path | **Both.** romdev is the dev loop (it runs the ROM on snes9x: screenshots, sprite/VRAM/DMA inspectors, breakpoints, a live playtest window); the pinned 4.8.0 container build stays the ROM of record, with luna CI. The C is the same in both. |

## Phase 0 - branch and checkpoint

- [x] Branch `snes` from `main`; the half-finished reorganisation is committed as two checkpoints, so
      the move of the first port to `snes-original/` and the second port's files are both recoverable.

## Phase 1 - the engine shaped like the oracle

The scenarios are generated from the TypeScript rules, and `snes`'s engine disagreed with them in
five ways. All five are fixed in `src/game/`.

- [x] An engagement list in the state (`engaged`, `engaged_count`), so a room remembers what it has
      engaged: the win, the no-avoid-after-engaging rule and the scenario field all need it.
- [x] Completing a room is its own action (`can_complete_room`, `complete_room`) instead of being
      folded into the third engagement.
- [x] `game_status` and `game_score` read from the rest of the state - so the score is live, not 0
      until the game ends - and every action writes them through, because the cartridge, the screens
      and the luna manifests read the stored fields by offset.
- [x] The card a completed room keeps is dealt **last** in the next room, which is the order the
      rules and the scenarios spell.
- [x] A monster fought with a weapon that cannot be used against it takes its **full damage** (the
      rule), and is not refused; the screen is what keeps a player out of it.
- [x] Avoiding is ruled by what has been engaged, not by the room's length.
- [x] `MIN_RANK`, `MAX_RANK`, `FACE_RANK`, `is_removed`, `is_same_card`, `card_value` in `cards.h`,
      and `build_deck` built from them, so the rules say what they mean and the mutants have something
      to bite.
- [x] `src/ui/snes/ui.c` drives the completion in the same input that engaged the third card, refuses
      a worn out weapon before reaching the engine, and carries `engaged_count` in its view snapshot -
      the headless UI suite is green and unchanged at 65 112 checks, which is the UX pinned.
- [x] New state fields are **appended** (`engaged` at +72, `engaged_count` at +75), so every offset a
      luna manifest asserts is still its own. The state is 76 bytes in the ROM, 80 on the host.

## Phase 2 - the shared scenarios

- [x] `snes/fixtures/cases.txt`: the same bytes, so the checksum still proves both runners read them,
      and `tests/snes-fixtures.test.ts` is green again (16 tests).
- [x] `snes/tools/gen_fixtures.mjs`: regenerates every expectation from the TypeScript rules, and the
      checksum with it.
- [x] `snes/test/fixtures.c`: the scenarios against these rules - 635 checks. It also pins two things
      the donor could not: that the predicates and the actions never disagree, and that the stored
      `status`/`score` are the derived ones.
- [x] One translation for a card byte - the scenario spelling (suit index, rank) against the rules'
      packing (two-bit suit, rank biased by 2) - in `fixtures.c` and nowhere else.

## Phase 3 - the host unit suite (in progress)

- [ ] `snes/test/test_rules.c`: `snes-original/tests/unit_tests.c`'s cases, ported to this engine, on
      the `test.h` CHECK harness - cards and the deck's order, the register and the shuffle
      (permutation, deterministic, a card may stay at home, no favourite seat: measured, 1246 of 2000
      deals with a card at home and seat counts 144..226 against a 127..236 band, so the donor's
      bounds stand), rooms, the player, the game loop, the score.
- [ ] Keep what only this engine can state, from `test_game.c`: a deck shorter than a room, seed 0
      shuffling, the 13-monster attachment chain, index-based engagement, and a greedy playthrough
      that ends - now driving the completion step the way the UI does.
- [ ] Refusal style: this engine answers 0 / -1, so `CHECK_ACCEPTED` / `CHECK_REFUSED` read that, and
      the `can_*` predicates are checked against the actions (`CHECK_CAN` / `CHECK_CANNOT`) in place of
      the donor's reason ids.
- [ ] Retire `test/test_game.c` once its cases live in `test_rules.c`: one suite for the rules, in the
      donor's style, one for the UI. **It is red now, on purpose**: 66 of its checks assert the engine
      as it was before Phase 1 (a room completed inside the third engagement, a score of 0 while
      playing, the kept card dealt first). Fixing them by hand is the wrong move — the donor's cases
      replace them, and the scenarios already pin the new behaviour.
- [ ] `snes/test/Makefile`: `make test` goes green again only when this phase ends, because
      `test_game.c` is part of it.

## Phase 4 - the build gates

- [ ] `snes/test/Makefile`: `make test` = rules + UI + scenarios; `unit-test` and `fixture-test` as
      their own targets, `clean` cleaning them; host build needs no SNES toolchain.
- [ ] `snes/tools/snes.sh`: `test`, `mutation`, `rom`, `luna`, `clean` - the host gates run in the
      container (`tools/Containerfile`) exactly as `test` does now.

## Phase 5 - the mutation gate

- [ ] `snes/tools/mutants.tsv`: the donor's ~100 mutants re-derived for this engine. Its list names
      its own files and its own source text (`src/dungeon.c`, `REASON_*`, `deck_draw`), so each mutant
      is re-expressed as the same **wrong rule** in `src/game/{cards,deck,game,rng}.{c,h}` - the list
      is a catalogue of rules, and it is the part worth keeping.
- [ ] `snes/tools/mutate.sh`: applied to a copy of the tree, and the copy has to carry what this build
      needs - `src`, `test`, `fixtures`, `assets/art.h` and `assets/wall.h` (the UI test compiles the
      generated headers) - then the same `make test` gate decides killed or survived.
- [ ] Every mutant killed, and the run leaves the source tree byte for byte as it found it.
- [ ] Coverage worth naming: the mutants the scenarios kill, the ones only the unit suite kills, and
      the ones only the UI suite kills, so the three layers are known to be load-bearing.

## Phase 6 - emulator CI against the real ROM

The manifests in `snes/tests/` assert machine state by symbol and offset. The engine grew, so:

- [ ] Re-read each manifest against the new engine: `boot.toml` and `avoid.toml` keep their offsets
      (fields appended), `midroom.toml`'s "TOO LATE TO AVOID NOW" is now gated on `engaged_count`, and
      `room.toml`'s checkpoint on `engage_card` is joined by one on `complete_room` - the room is now
      completed by a step the manifest can watch from the inside.
- [ ] A manifest for the rule the engine gained: the third engagement leaves the room uncompleted
      until the completion lands, and the win arrives with a deck that cannot deal.
- [ ] `luna test` run and `fbhash`/VRAM blocks recaptured with `--update` where the pixels legitimately
      moved (the kept card now sits in the last slot).

### Toolchain findings (measured on this machine, 2026-12-08)

The "blocked" note in the earlier draft was wrong in both directions, and the fix was small.

- **luna is here.** `snes/luna_v1.44.0_linux_x86_64/luna` runs, and all four manifests pass - against
      the committed pre-merge ROM, and again against **the merged engine's ROM**: `avoid`, `boot`,
      `midroom`, `room`, `4 passed, 0 failed, 0 skipped`. No `fbhash`/VRAM block needed recapturing:
      the merged rules did not move a pixel at the pinned frames.
- [x] `snes/tools/snes.sh`: `RUNTIME=podman|docker`, autodetected, printed on each run. Docker needed
      two more things podman tolerates: `-f .../Containerfile` (docker only reads `Dockerfile` by
      default) and no `:Z` volume label (SELinux is podman's concern). One `in_container` helper now
      spells the mount spec once.
- [x] The pinned SDK: the README's own download, sha256 verified (`2ff76017…cee49`), at
      `~/pvsneslib/pvsneslib`. `./snes/tools/snes.sh rom` and `... luna` both run here.
- [x] The offsets the manifests read, **confirmed on the running ROM** (WRAM `$7E:2000`):
      health `+0`, weapon `+1`, attached_count `+15`, room `+16..19`, room_length `+20`,
      deck `+21..64`, deck_length `+65`, status `+66`, score `+68`, must_complete_room `+70`,
      potion_used_this_room `+71`, engaged `+72..74`, engaged_count `+75`.
- **romdev cannot be the ROM-of-record build, and can be the dev-loop one.** `build` for SNES is
  `tcc816+wladx` — the same 816-tcc the SDK ships — and it rendered this project's committed ROM
  (title screen, sprite cards, dungeon wall) on its snes9x core. Its vendored SDK is
  **PVSnesLib 4.5.0**, not 4.8.0, and 4.5.0 has **no built-in console font**:
  `consoleInitText(palnum, palsize, tilfont, palfont)` (4.5.0) vs `consoleInitDefaultText(priority)`
  (4.8.0), which is what `main.c` calls, and the whole dungeon-wall trick (the wall is the default
  font's never-printed glyphs, tile ids 128+) is built on that font.
  - [ ] Deferred by decision: to build our UI under romdev, the port must **own its font** -
        `make_art.py` draws the 256-glyph 4bpp font + palette, `art.h` declares it, `main.c` picks the
        console call from `_PVSNESLIB_MAJOR_/_PVSNESLIB_MINOR_` (both trees define them). That is the
        whole cost; it makes the font project art (stronger wall invariants), and it moves the pinned
        ROM of record, so the luna pins get recaptured with it.
  - Kept from this probe: `src/ui/snes/{ui.c,ui.h}` now name the engine headers **from the project
    root**, because romdev's build flattens sources into one directory and cannot follow a `../`.
    That is also how the SDK build already resolved them, so the pinned path is unaffected.

### The merged rules, watched from outside the ROM

Driven by pad input on the running ROM (romdev, snes9x, WRAM read by offset), one room:

| | hp | room | room_len | deck | score | engaged (count) |
| --- | --- | --- | --- | --- | --- | --- |
| room dealt | 20 | `c1 03 81 04` | 4 | 40 | **-202** | `ff ff ff` (0) |
| engage `c1` (monster 3) | 17 | `03 81 04` | 3 | 40 | -202 | `c1` (1) |
| engage `03` (potion 5) | 20 | `81 04` | 2 | 40 | -202 | `c1 03` (2) |
| engage `81` → room completed | 17 | `86 8c 8a **04**` | 4 | 37 | -168 | `ff ff ff` (0) |

That is every rule the merge moved, on hardware: the **score is live** (it was 0 until game over),
the room **remembers what it engaged**, the completion is taken by the UI in the same input (no
frame shows a 3-engaged room waiting), the card the room kept is dealt **last** (`04` in slot 3),
and a room costs three cards (deck 40 → 37). The second potion of a room heals nothing, and healing
caps at 20 (`potion_used_this_room` +71 set, health 17 → 20, not 22).

- [ ] One manifest the merge deserves, which only luna's cycle-accurate `at_symbol` can see: the
      third engagement leaves the room **uncompleted** inside `engage_card`, and `complete_room` is
      the step that closes it. Frame-granularity reads cannot show that window at all.

## Phase 7 - the docs

- [ ] `snes/README.md`: the layout of the merged port, the gates and what each one proves, and the
      donor's "rules of engagement" rewritten for this engine - integers only, fixed sizes, no hardware
      outside `src/ui/snes`, and **every rule change needs both sides green**: the scenarios first,
      `npm test` and `make -C snes/test test` with them.
- [ ] The offsets a debugger needs: `game_state_t` is 76 bytes in the ROM and 80 on the host, with
      `status` +66, `score` +68, `must_complete_room` +70, `potion_used_this_room` +71, `engaged` +72,
      `engaged_count` +75.
- [ ] The two divergences this merge closed, written down where a reader will meet them: the score is
      live, and completing a room is an action the UI takes for the player.
- [ ] `TASKS.md` and the root `README.md`: the SNES gates listed beside the TypeScript ones.

## Phase 8 - retire the donor

- [ ] Nothing left in `snes-original/` that the merged port needs: `fixtures/cases.txt`,
      `tools/gen_fixtures.mjs`, `tests/{unit_tests.c,fixture_runner.c,test.h}` (as cases and harness),
      `tools/{mutants.tsv,mutate.sh}` - all grafted.
- [ ] `git rm -r snes-original`, in one commit that says what came over and what was left behind.

## Phase 9 - final verification

- [ ] `npm run check` (typecheck, lint, format, tests) green, including `tests/snes-fixtures.test.ts`.
- [ ] `make -C snes/test test` green: rules, UI, scenarios.
- [ ] `snes/tools/mutate.sh`: 0 mutants survived.
- [ ] `./snes/tools/snes.sh rom` and `... luna`: the ROM builds, its header validates, every manifest
      passes (needs the SDK and the container runtime).
- [ ] Play it: `playtest`/Mesen2, and confirm the screen is the one `snes/` drew before the merge.
