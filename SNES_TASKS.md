# SNES merge tasks

Tracker for the `snes` branch: merging the two SNES ports into one. `snes/` is the port that
**plays** - sprite cards, a dungeon wall, a headless UI suite, emulator CI - and `snes-original/`
is the port that was **proven**: shared scenarios both implementations read, a checked-in mutation
list, and a host unit suite. The goal is the first with the second's testing style.

## Decisions, already made

| Question                         | Answer                                                                                                                                                                                                                                         |
| -------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Where does the merged port live? | `snes/`. `snes-original/` is the donor: its tests, scenarios and tooling get grafted, then it goes.                                                                                                                                            |
| Which engine wins?               | `snes/`'s (`src/game/{cards,deck,game,rng}`). The shared scenarios are the oracle, so where the engine did not satisfy them, the **engine moved**.                                                                                             |
| What is grafted?                 | `fixtures/cases.txt` + `tools/gen_fixtures.mjs` + a C scenario runner; the mutation gate (`mutants.tsv`, `mutate.sh`, `make mutation`); `snes-original`'s unit cases as the test bodies, on its `test.h` harness.                              |
| What is dropped?                 | `snes-original`'s screen and its pipeline: `cart/`, `art/tiles.txt`, `tools/tiles.mjs`, `snes.mk`, `research/`, `TOOLCHAIN.md`. The generated art, sprites, wall and mock-SDK tests are the ones we keep.                                      |
| UX                               | Untouched. Where the rules gained an action the player never presses for, the UI takes it itself.                                                                                                                                              |
| Build path                       | **Both.** romdev is the dev loop (it runs the ROM on snes9x: screenshots, sprite/VRAM/DMA inspectors, breakpoints, a live playtest window); the pinned 4.8.0 container build stays the ROM of record, with luna CI. The C is the same in both. |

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
- [x] `snes/test/fixtures.c`: the scenarios against these rules - 878 checks. It also pins things
      the donor could not: that the predicates and the actions never disagree, and that the stored
      `status`/`score` are the derived ones, and that the engagement list's slots past its count are `CARD_NONE` (phase 5).
- [x] One translation for a card byte - the scenario spelling (suit index, rank) against the rules'
      packing (two-bit suit, rank biased by 2) - in `fixtures.c` and nowhere else.

## Phase 3 - the host unit suite

- [x] `snes/test/test_rules.c`: the donor's 36 cases, ported to this engine on its `test.h` harness -
      **153 559 checks**. Cards and the deck's order, the register, the shuffle (permutation,
      deterministic, a card may stay at home, no favourite seat), rooms, what each kind of card does to
      the player, the game loop, the score, `monster_sum`.
- [x] Bounds **measured, not copied** - the donor's generator is a 16-bit LFSR and this one is
      xorshift32, on the donor's own seed formula:
      | Case | Donor's bound | This register measures |
      | --- | --- | --- |
      | a card stays at home | 1000..1600 of 2000 deals | **1290** |
      | no favourite seat | 0.7..1.3 x mean (127..236) | **141..233** |
      | index uniformity | spread < 10% of mean | **10.7%**; band widened to 15% |
      The last row is a real difference, named in the test: a 32-bit draw reduced mod 44 favours the
      low residues, because 44 does not divide 2^32.
- [x] The register's own case rewritten for a 32-bit generator - the donor enumerated all 65 535
      states of its LFSR: 65 535 draws from state 1 answer with no zero and no repeated value.
- [x] Cases only this engine can state, kept from `test_game.c`: a deck shorter than a room, seed 0,
      the 13-rank attachment chain - with the proof that `MAX_ATTACHED` is beyond the rules, not
      inside them, since an attach the cap drops would be silent - index-based engagement,
      `monster_sum`, a greedy playthrough, and two sweeps that walk a whole game asserting
      `status`/`score` are the derived values and that every `can_*` predicate answers what its action
      does.
- [x] Refusal style: 0 / -1 read by `CHECK_ACCEPTED` / `CHECK_REFUSED`, with `CHECK_CAN` /
      `CHECK_CANNOT` checking the predicates the screen asks, in place of the donor's reason ids.
- [x] `test/test_game.c` retired (`git rm`), every case accounted for: `card_packing`, `build_deck`,
      `shuffle`, `draw_and_bottom`, `monster_sum`, `create_game`, `avoid`, `avoid_after_engaging`,
      `avoid_then_complete`, `potions`, `weapons`, `fighting`, `attachment_chain`,
      `deck_shorter_than_a_room`, `seed_zero_shuffles`, `room_completion`, `win_loss`, `playthrough`.
- [x] The donor's hand-built states, expressed as decks. It constructed fixtures directly (a room of
      one card, two engaged, the room already avoided); here a state has to be dealt into, which makes
      the cases longer and stronger - every state asserted about is a state a player can be in.
- [x] One rule the donor had and this engine cannot reach: `avoid_room` clears the room's potion flag,
      and in this engine a flag is only set by engaging a potion, which is what makes a room
      unavoidable. The test says so, and pins the reachable half (completing clears it).

## Phase 4 - the build gates

- [x] `snes/test/Makefile`: `test` = `unit-test` (rules + UI) + `fixture-test` (the scenarios), with
      `clean` cleaning all three; no SNES toolchain involved. `./snes/tools/snes.sh test` runs them in
      the container.
- [x] `mutation` beside them: `./snes/tools/snes.sh mutation` and `make -C snes/test mutation`. It
      runs on the host (node, and the host compiler for the test binaries) - the container is the
      ROM's toolchain, and this gate is about the rules. `MUTATE_GATE=rules-test` runs one layer.
- [x] `fmt` / `fmt-check` beside them, in the donor's shape: `snes/Makefile` runs clang-format over
      `src/game`, `src/ui/snes`, `test/` and `test/mock/`, and `./snes/tools/snes.sh fmt [check]` runs
      it in the container (SteamOS has no clang-format), which `tools/Containerfile` now installs.
      Where the formatter is absent the target says so and fails, rather than installing it.
      Two things are deliberately left for a pass of their own: a `.clang-format` that states **this**
      code's style (without one, clang-format reformats ~2 500 hand-aligned lines to LLVM style), and
      rebuilding the image to pick up the new package. The C is pinned by `-Wall -Wextra -Werror` and
      by the manifests, so this is the one gate that is polish and not proof.

## Phase 5 - the mutation gate

The donor shipped ~100 mutants over its own files. Every entry is re-expressed here as the same
**wrong rule** in this engine's files, because that is the part worth keeping: a catalogue of everything
the rules commit to, each one stated wrongly, and the tests are trusted to cover exactly what is on it.

- [x] `snes/tools/mutants.tsv`: **159 mutants** - `game.c` 88, `deck.c` 28, `cards.c` 21, `cards.h` 9,
      `rng.c` 8, `game.h` 5. Five tab fields: the name, the text the rule says, the text the wrong rule
      says, the file, and how many sites that text sits at (three rules are written twice - at the room
      that starts and at the room that is completed - so the gate refuses an entry that quietly edits
      both when the entry names one). Find and replace are **literal text**, not a `sed` program: what
      is written is what lands in the file, which is why the list reads as a checklist of rules and a
      BRE backslash cannot break it.
- [x] `snes/tools/mutate.mjs` (with `mutate.sh`, and `make -C snes/test mutation`): copies `src`,
      `test`, `fixtures` and `assets` into a scratch tree, applies one mutant to a pristine copy of its
      file, and runs the same `make -C test test` gate the rules are tested by. Killed = that gate
      fails. `--check` applies every mutant and builds nothing, which finds an entry whose source text
      has moved in a second; `--only=potion` runs a slice; `--gate=rules-test --report=f.tsv` runs one
      layer of the tests and records it.
- [x] **159 killed, 0 survived, 0 unapplied** in 40 s, and the source tree is byte-identical after the
      run. Mutants are applied to a copy, so a mutant applied to `src/` would be a mutated
      specification; the gate digests `src` before and after and says so. It ignores the `.asm`/`.o`
      files the SNES build drops next to the sources, so a ROM build running alongside cannot make the
      guard cry wolf (it did, once).
- [x] Coverage worth naming, the three suites run one at a time:

      | Layer | kills | of which uniquely |
      | --- | --- | --- |
      | `test_rules.c` - the rules, unit tested | 155 | **25** |
      | `fixtures.c` - the shared scenarios | 109 | **2** |
      | `test_ui.c` - the UI on the mock SDK | 74 | **2** |

      Every mutant is killed by at least one layer, and 29 of them are killed by exactly one - which is the
      proof the three layers are not one layer written three times. The four only the scenarios and the UI
      see are the sharpest:
      - the **scenarios** alone kill `the game is won a card before the deck runs out` and `a room can
        be completed a card before the deck can deal`. Only a long game gets a deck down to three
        cards, and the scenarios are the suite that plays whole games.
      - the **rules suite** alone kills the register's period, the shuffle's permutation and its
        seats, the weapon's wear limit, the deck shorter than a room, the cap on hit points: statistical
        and structural properties, which no scenario spells.
      - the **UI suite** alone kills `the register taps are one bit high at the top` (the taps move to
        another full-period triple, so the register's own property tests pass - and the UI suite pins
        the exact cards a seed deals, so it sees the deck order change) and `create_game does not
        shuffle the deck` (a deck dealt in build order is a perfectly legal deck; only a pinned screen
        notices).

- [x] Four donor entries have no counterpart, and the file's footer states why - a mutant only tests a
      rule if a state exists for the wrong rule to show in. Three are unreachable by construction (the
      status term of `can_avoid` is implied by its engagement term, since hit points only fall by
      engaging a card; the deck term of `can_complete_room` is only ever asked about a deck of three or
      more, because three engaged and a short deck is a won game; the engagement list's slots are clear
      before an avoid, since an avoid requires the count to be zero already) and one is an **equivalent**
      mutant (xorshift32 has 64 full-period tap triples, so moving a tap to another good triple is not
      a wrong rule - every triple that breaks the period is on the list, and dies).
- [x] What the gate made the tests learn, and where it is now asserted: the engagement list's slots
      past its count are `CARD_NONE` - at every site that sets the count to zero, and in every scenario
      (`fixtures.c`) - because the screens draw the list and the luna manifests read it by offset, so a
      slot that is neither counted nor cleared is a third answer; and a player on one hit point is in
      the game, dying on the third card of a room that is ready to complete, with no completion to take
      (`test_rules.c`). Both were live mutants, not test gaps found in advance.

## Phase 6 - emulator CI against the real ROM

The manifests in `snes/tests/` assert machine state by symbol and offset. The engine grew, so:

- [x] Every manifest re-read against the new engine, and **5 pass**: `avoid`, `boot`, `death`,
      `midroom`, `room`. The offsets are unchanged (the new fields were appended), `midroom`'s "TOO LATE
      TO AVOID NOW" is gated on `engaged_count`, and `room.toml`'s checkpoint on `engage_card` measures
      the room with two cards engaged, which is the state the completion consumes.
- [x] A manifest for the rule the engine gained: `snes/tests/death.toml`. The third card of a room
      kills the player, so the room is **never completed** - the state a frame read cannot tell from the
      win (three cards engaged) or from any other loss (the player is dead). Every value is exact:
      health floors at 0, `status` = GAME_LOST, `engaged_count` = 3, `room_length` = 1 (the room keeps
      its last card, undrawn), `deck_length` = **40** (a completion would have dealt three), the loss
      pays no score, and a fourth A after the death changes nothing. Its checkpoint on the third arrival
      at `engage_card` reads the state just before the third card is applied: 8 hit points, 2 cards
      engaged, a full deck - no win looks like that.
- [x] `fbhash` recaptured with `--update` where the picture legitimately moved (the over screen,
      `5339b0e38e6e9055`); the other manifests needed nothing.
- [x] The seed a manifest buys is measured, not guessed: `new_game` seeds the shuffle from the UI's own
      frame counter, which starts seven frames after luna's count, so a START press on frame 53 deals
      the room a deck seeded from 46 deals. A scratch manifest that asserts the room bytes to 0 reports
      what the ROM actually dealt (luna prints what it read), and a host probe of the pure-C rules names
      the room for a seed - the two together are how the exact numbers above were chosen.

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

|                              | hp  | room              | room_len | deck | score    | engaged (count) |
| ---------------------------- | --- | ----------------- | -------- | ---- | -------- | --------------- |
| room dealt                   | 20  | `c1 03 81 04`     | 4        | 40   | **-202** | `ff ff ff` (0)  |
| engage `c1` (monster 3)      | 17  | `03 81 04`        | 3        | 40   | -202     | `c1` (1)        |
| engage `03` (potion 5)       | 20  | `81 04`           | 2        | 40   | -202     | `c1 03` (2)     |
| engage `81` → room completed | 17  | `86 8c 8a **04**` | 4        | 37   | -168     | `ff ff ff` (0)  |

That is every rule the merge moved, on hardware: the **score is live** (it was 0 until game over),
the room **remembers what it engaged**, the completion is taken by the UI in the same input (no
frame shows a 3-engaged room waiting), the card the room kept is dealt **last** (`04` in slot 3),
and a room costs three cards (deck 40 → 37). The second potion of a room heals nothing, and healing
caps at 20 (`potion_used_this_room` +71 set, health 17 → 20, not 22).

- [x] The manifest only luna's cycle-accurate `at_symbol` can write: `snes/tests/death.toml`, above.
      It pins the third engagement inside `engage_card` and the uncompleted room after it - the window a
      frame-granularity read cannot show at all, and the reason the manifest set is a gate and not a
      smoke test.

## Phase 7 - the docs

- [x] `snes/README.md` meets the port that exists: the current-state numbers (rules 153 559 checks,
      UI 65 112, scenarios 878, 159 mutants, 5 manifests), a **Testing** section that says what each of
      the four gates proves and what only it can see (with the per-layer mutation coverage and the seed
      probe), the layout tree naming every tool and test, the testing-strategy table with the mutation
      row no longer "not wired yet", and Mull off the risk list.
- [x] The donor's **rules of engagement**, rewritten for this engine: integers only (and `int` is 16
      bits on the 816, so score and damage are `int16_t`); fixed sizes, no allocation, no recursion;
      no hardware on the logic side of the boundary and no rule on the UI side; derived state read
      through functions and written through, because the cartridge, the screens and the manifests read
      the stored fields by offset; state handed in, never returned (with the two 816-tcc assembler
      failures that established it stated inline, so nothing dangles once `TOOLCHAIN.md` is deleted);
      C89 shape; and **every rule change needs both sides green**, fixtures first.
- [x] The offsets a debugger needs, as the ROM has them, in decimal: `room_length` +20, `deck_length`
      +65, `status` +66, `score` +68, `must_complete_room` +70, `potion_used_this_room` +71, `engaged`
      +72..74, `engaged_count` +75; the state is 76 bytes in the ROM and 80 on the host, and new fields
      are **appended** so a manifest's offsets stay its own.
- [x] The two divergences this merge closed, where a reader meets them: the score is **live** (it was 0
      until the game ended), and completing a room is an action the UI takes for the player in the same
      input that engaged the third card - no frame shows a 3-engaged room waiting, which is exactly why
      `death.toml` measures from inside `engage_card`.
- [x] `TASKS.md` (a Phase 9 that points here) and the root `README.md`: the port listed beside the CLI
      and web UIs, the shared fixtures named as the oracle, and the SNES gates beside the npm ones.
- [x] `.prettierignore`, found the hard way: Prettier reads the **root** ignore file only, so
      `npm run check` was formatting the vendored emulator's README and the generated `*.sym.map.json`
      that `snes/.gitignore` already ignores. The new file says which of those are vendored and which
      are generated.
- [x] `fmt` for the C, grafted as a target (Phase 4). What it still needs is a `.clang-format` for
      this style and an image rebuild; both are recorded there, and neither is a merge concern.

## Phase 8 - retire the donor

- [x] Everything the merged port needs is grafted, and verified as grafted: `fixtures/cases.txt` is
      byte-identical to the donor's (sha256 `9b59f43f…`), `tools/gen_fixtures.mjs` is identical,
      the donor's 39 unit cases are the bodies in `snes/test/test_rules.c` (48 cases) on its own
      `test.h`, its `fixture_runner.c` is the shape of `snes/test/fixtures.c`, and its 89 mutants are
      159 entries here with four documented as impossible to kill.
- [x] `git rm -r snes-original` - 33 files, in one commit that names what came over and what was left
      behind: `cart/` (the tile-mode cartridge shell), `art/tiles.txt` + `tools/tiles.mjs`, `snes.mk`,
      `research/`, `TOOLCHAIN.md` (its governing findings are restated in `snes/README.md`), its
      `README.md` and `Makefile`.
- [x] Nothing references the donor: the only mentions left in the tree are the provenance notes in
      `SNES_TASKS.md` and `snes/tools/mutants.tsv`, which are statements about where the list came from.

## Phase 9 - final verification

All of it run on this machine, 2026-12-08, after `snes-original/` was deleted:

- [x] `npm run check` - typecheck, lint, format check, **187 tests passed** (the shared-scenario
      TypeScript test among them).
- [x] `make -C snes/test test` - rules **153 559**, UI **65 112**, scenarios **878** checks, 0 failures.
- [x] `./snes/tools/mutate.sh` - **159 mutants: 159 killed, 0 survived, 0 unapplied**, source tree
      byte-identical, 40 s.
- [x] `./snes/tools/snes.sh rom` then `... luna` - the ROM builds under pinned PVSnesLib 4.8.0, and
      `luna test snes/tests` says **5 passed, 0 failed, 0 skipped**.
- [x] Played it, on the container-built ROM (romdev's snes9x, pad input scripted): START deals
      `11c 12c 13s 4d` out of 40 cards, A on the 11 of clubs takes 11 - the HUD reads `HEALTH 9/20`,
      the band draws the three cards the room has left, the engagement list shows `11C`, and the message
      is "THE 11C HITS YOU FOR 11". The screen is the one `snes/` drew before the merge, in the
      machine-checked sense: `boot`/`avoid`/`midroom`/`room`'s `fbhash`, OAM and VRAM blocks were
      captured before the merge and pass against the merged ROM, so no pixel moved at the pinned frames.
- [x] A playtest window is the one thing this machine will not do: SDL selects the `offscreen` video
      driver (the server has no display), so `playtest` refuses with that reason. The frames and the
      manifests above are the check; a window opened from a desktop session is the human's version.
- [ ] One pre-existing UI nit kept exactly as the merge found it: a fight message spells a card as
      "THE 3S HITS YOU FOR 3", where `3S` is meant to be the rank 3 of spades and reads as a suit. The
      UI suite pins the message text, so this is a chosen string, not an accident - it is a wording
      change for a pass over the screen text, not for this merge.

## Phase 10 - the SDK builds on a CPU below x86-64-v3 (2026-12-10)

The port's build was unrunnable on this machine: PVSnesLib 4.8.0 ships prebuilt x86-64-v3 binaries,
this CPU (i7-3615QM) is x86-64-v2. Measured at `0713d15`, before anything changed:

```console
$ SNES_SDK unset; ./snes/tools/snes.sh rom
/opt/pvsneslib/devkitsnes/bin/wla-65816: CPU ISA level is lower than required
make: *** [/opt/pvsneslib/devkitsnes/snes_rules:207: hdr.obj] Error 127        # exit 2
$ readelf -nW devkitsnes/bin/wlalink | grep x86
x86 ISA needed: x86-64-baseline, x86-64-v2, x86-64-v3
$ devkitsnes/tools/816-opt src/ui/snes/main.asm …
make: *** [snes_rules:194: src/ui/snes/main.asm] Illegal instruction (core dumped)   # 132
```

- [x] `snes/tools/sdk-build.sh` (new) + `./snes/tools/snes.sh sdk`: it clones the tags the 4.8.0 zip
      was cut from (tcc `ed114611`, wla-dx `91c52b1f`) and compiles the SDK **inside the port's own
      container** at `CC="gcc -march=x86-64-v2"` - a floor, so the output runs on v2, v3 and v4 - into
      `$HOME/scoundrel-snes-sdk` (`SNES_SDK_OUT` moves it, `SNES_SDK_MARCH` the floor). 70 s, exit 0.
      Nothing is installed on the host; the SDK checkout _is_ `PVSNESLIB_HOME`, because the SDK's
      `compiler/Makefile` hard-codes `BIN_DIR := ../devkitsnes/bin`.
- [x] `snes/tools/Containerfile` gains `cmake flex bison patch git which` (the SDK's build needs them;
      `which` is what its Makefiles call). The added layer moves no toolchain version: the pre-branch
      image (id `81d20f7b00e4`) and the rebuilt one (id `321e00b40f7d`) both report clang-format
      23.1.5 and gcc 16.2.1.
- [x] `snes/tools/snes.sh` selects the SDK and says which it picked: `PVSNESLIB_HOME` wins, else
      `SNES_SDK=v2` → `$HOME/scoundrel-snes-sdk`, else `$HOME/pvsneslib/pvsneslib` (the release-zip
      SDK, which is what the ROM of record came from). `rom` prints the SDK path, the reason, the
      `816-tcc`'s sha256, its `.note.gnu.property` ISA note, the ROM's length and sha256, so a build
      cannot be read as the record build by accident.
- [x] **The v2 SDK's cartridge is the ROM of record, byte for byte.** `SNES_SDK=v2 ./snes/tools/snes.sh rom`
      at `0713d15` → 262 144 B, sha256 `ae5cb00a4f0d8f54c5156aab8d3fe6378ffc2eb9a88216840d8117e2de004dba` - the hash in `research/common-library/04-migration.md:10`, which CI built with the release-zip
      SDK. The library explains it: built here, `crt0_snes.obj` (all four modes: `1115c335`,
      `b3d52ddd`, `b92f4716`, `77bb6ae4`), `libm.obj` (`8d0b9931`) and `libtcc.obj` (`3b684337`) are
      byte-identical to the zip's; only `libc.obj` differs (`cfc73037` against `28df55b4`), and the
      identical ROM says no byte of that difference survives the link. Not measured: _why_ `libc.obj`
      differs, and the CI build itself was not re-run (the comparison is the recorded hash).
- [x] The build is checked against the SDK's own contract, not a hand-written list: the 15
      `$(PVSNESLIB_HOME)` paths `devkitsnes/snes_rules` calls (`bin/4`, `tools/10`, `include/hdr.asm.in`),
      the four `LoROM_FastROM` objects by name, every binary executed (a binary this CPU cannot run
      exits 127 with the loader's note, or dies of SIGILL at 132), `816-tcc` compiling a real 65816
      `.ps`, four modes with four distinct `crt0_snes.obj`, and the port's own ROM built by that SDK.
      `SNES_SDK_MARCH=x86-64-v3` on this CPU is refused before a compile: exit 1, no output directory.
- [x] Two defects in the first version of the script, each found by measuring the build it produced,
      and each with a check that fails on it. **(a)** `make -C pvsneslib -j8` races on
      `comp_defs.asm`: `hdr.asm:26: FIND_FILE: Could not open "comp_defs.asm"`, and the driver's
      `.include` fails to parse, `crt0_snes.obj Error 1` - and the SDK's one-line `;`-chained
      top-level recipe reports **exit 0** with all four modes sharing one `crt0_snes.obj`
      (`17785cbd`), i.e. three modes linked another mode's driver. The first v2 cart, `2608d904…`,
      is that artifact; it is retired. The stage is now serial, and the script greps the log (no
      parse failure, at least one `816-tcc` line) and requires four distinct crt0 hashes. **(b)** A
      command-line `CC="gcc -march=x86-64-v2"` in that stage lands on `$(CC)` in
      `pvsneslib/source/Makefile`, which is where 816-tcc belongs, and gcc ran
      `gcc -march=x86-64-v2 -c libc_c.c -H -F -o libc_c.ps` - 0 `816-tcc` lines,
      `pvsneslib/lib/` empty, again **exit 0**. That stage takes no
      `CC=`. Teeth, re-run 2026-12-10 against a copy of the built SDK: mutant A (`-j8`) exits 0 and
      fails the log check (one parse failure) and the crt0 check (1 distinct hash over 4 modes);
      mutant B (`CC=`) exits 0 and fails the `816-tcc` check (0 lines).
- [x] All five luna manifests replay on that cart, through `luna mcp`, with the frame offset measured
      rather than assumed: a manifest's `f:mask` is applied by `set_joypad` **before loop step f+1**,
      and `frames = N` is read after N steps (loop step = manifest frame + **1**). The four-point
      sweep: k = 1 meets 13 of 13 `death` value pins and its pinned `fbhash`; k = 2, the offset
      calibrated on the retired cart, meets 5 of 13 and draws a different picture. `boot` and `death`
      hit their pinned `fbhash` (`814fec5dd107454d`, `5339b0e38e6e9055`), `avoid`'s sprite 0 is exact
      (`x 0, y 32, tile 0x1E0, 16×16, priority 3`), `midroom` reads "TOO LATE TO AVOID NOW", `room`'s
      checkpoint reads `room_length` 2 / deck 40 / status 0 at its frame, `death`'s checkpoint reads
      health 8 / `room_length` 2 / deck 40 / status 0 / engaged 7 / 138 at loop 89 (the 2→3 transition
      is loop 90). WDM is empty on all five; DMA records 26 816–30 912 DMA→VRAM bytes per schedule with
      **0** written while the screen is drawn, and the worst vblank frame from frame 8 on is 2 048 B,
      the `avoid` bound, never over. The numbers, per manifest, are in `snes/README.md`.
- [x] Gates on the branch, all at `0713d15` with these tool changes in the tree: `./snes/tools/snes.sh test`
      exit 0 (rules **153 580**, UI **65 112**, shared scenarios **878**; engine sync 9 files / 817 lines
      / `848312bf`; `manifest_offsets.py` 12 of 12 keys), `./snes/tools/snes.sh mutation` exit 0
      (**159 mutants, 159 killed, 0 survived**), `./gb/tools/gb.sh test` and `./gamegear/tools/gg.sh test`
      exit 0, `npm run check` exit 0 (**236 tests, 15 files**), and `SNES_SDK=v2 ./snes/tools/snes.sh rom`
      exit 0 with the record hash above. `git diff` on `snes/scoundrel.sfc` is not a claim - it is a
      build output; the claim is the sha256.
- [x] `./snes/tools/snes.sh fmt-check` is **red, and was red before this branch**: exit 2, **4 055**
      `code should be clang-formatted` diagnostics over 17 files (1 169 in `common/test/test_rules.c`,
      848 in `snes/test/test_ui.c`, 625 in `common/test/fixtures.c`). Measured against a clean worktree
      at `0713d15` (`/tmp/opencode/base-fmt`): the diagnostic set is byte-identical to the branch's, so
      the branch moves none of it. It is not fixed here: `common/src/game` compiles into all three
      cartridges, so a reformat is a ROM-moving commit that needs its own re-record - and the formatter
      is Arch rolling (23.1.5 today). Recorded in `snes/README.md` "Risks".

Not measured by this phase: `luna test`'s own verdict - the CLI named in Phase 6
(`snes/luna_v1.44.0_linux_x86_64/luna`) is not on this machine and installing an emulator is not
allowed, so the manifests were replayed by hand over MCP and **`hit = 3` checkpoint counting is
unverified** (`bp_add` + `run_until_break` reported `hit: false` with `steps` at the cap, the CPU not
advanced; the values were read by polling once per frame instead). Also unverified: the CGRAM block
beyond the pinned 16 colours (luna returns 128 words, the pin is 32 bytes), DMA in loop frame 1 (over
the 20 000-event trace cap, so that frame is not measured), the SDK built at a real `-v3` floor, and
anything under music.

## Phase 11 - the port is a served cart in the web page (2026-12-10)

The page's console-port menu lists a port only when its cart has a measured `cartSha256` in
`web/emulators/manifest.json`, so the SNES was a declared stub: the gate reported it, the menu
did not offer it. This phase makes the menu offer it, by measurement.

- [x] **The cart.** `npm run emulators:build` → `disasm({target:'recompile', emit:'wasmcart',
platform:'snes', path:'snes/scoundrel.sfc'})` gives `web/emulators/snes.wasm`: 42 698 264 B,
      sha256 `ff7bb5a026e9472a3a0d67b76d27d22a7410bc9959eef2efdc4e1af0864b3af5`, from the ROM of
      record 262 144 B at `ae5cb00a4f0d…` - the record's hash, unmodified, so no cartridge of this
      port moves: the bytes of this commit are the manifest, the probes, the key table, the tests
      and the docs. `gzip -9 -c` of the cart: 1 158 901 B (measured here; what Pages sends is not
      measured). Nothing is installed: the recompile is romdev's, the ROM came from
      `SNES_SDK=v2 ./snes/tools/snes.sh rom` (Phase 10).
- [x] **The pin is the change.** `node scripts/emulator-carts.mjs --only=snes --manifest`, run on
      the build that produced those bytes, filled `carts[2]`'s measured fields and appended the
      `served` entry (label SNES, 256x224, `audioSampleRate` 32 040, `hasAudio: false`). It is the
      one committed artifact: `web/emulators/*.wasm` is gitignored, as the `.sfc` is.
- [x] `npm run emulators:check` on this tree → `CHECK OK: 3 cart(s) match their pin, and the page
host draws the pinned frame.` - the page's own host (`src/ui/emulator/host.ts`) instantiating
      the served bytes. SNES fields: abiVersion 4, imports 0, exports 30, `missing: []`,
      `peakSample: 0`, `trapped: 0`, `firstOutputFrame 9`, `msPerFrame 8.593`, `nonBlack 57 344`,
      28 colours, `contentBox` 0,0..255,223 (full-bleed - the SNES panel has no black margin, unlike
      the Game Gear's 8 px), and `frameSha256 c5b9c7704821…` equal to the `shippedFrameSha256`.
- [x] **The core agrees it is a SNES.** `frame({op:'verifyRecompile', platform:'snes',
cart:web/emulators/snes.wasm, reference:snes/scoundrel.sfc, auto:true})` → `VERIFIED`,
      `reasons: []`, `stateIdentical: true`, alignment `offset: 4` (`refSettle 5 - cartSettle 1 -
cartWarmup 0`), six sampled frames from ref 540 to ref 3600 (cart +4) each `exactPct: 100`
      over 57 344 of 57 344 px, `mismatchedPx: 0`, and `differ: 0` in wram 131 072, vram 65 536,
      cgram 512, oam 544, aram 65 536.
- [x] **The pad is its own table, measured on the served cart.** `scripts/pad_probe.mjs` grew to all
      12 `WC_BTN_*` bits (the handhelds' `x`/`y`/`l`/`r` had never been driven; they measure 0 and
      are recorded as such) and a `START_AT.snes`, `MEASURED.snes` and a `PortPad`. `START_AT.snes`
      is **7**, from a sweep of the START window - the same command reproduces the Game Boy's
      recorded 8. The button the help row calls **X** (`ui.c:362` `X FIGHT WITH WEAPON: %d DAMAGE`)
      is the bit `wasmcart.h` names `WC_BTN_Y` (`1<<3`, 13 684 bytes), while the bit it names
      `WC_BTN_X` (`1<<2`) moves **0 bytes**, as do L, R and SELECT. `handle_input`
      (`src/ui/snes/ui.c:508-542`) reads no other key, so the page binds `z`, `x`, `c`, the four
      arrows and Enter and promises nothing else; START is live mid-room (`new_game()`, the room went
      `81430483 → 88418240`), 13 333 bytes, so the hint says "mid-room too".
- [x] **The face bits were first read wrong, and the fix is to read the cartridge.** The pixel rows
      say `1<<0` moves 13 479 bytes and `1<<1` moves 11 979, and the first version of this bullet
      read the bigger count as the bigger action: **A, engages**, with the Game Gear's polarity. It
      is backwards - `1<<1` is the SNES's **A** (engage), the **Game Boy's** polarity - and a player
      found it first: on the page `x` engaged the card beside a line that said `x is B and avoids`.
      The rows cannot tell the two apart: both answers print on the same text row (199..206 in both
      lists) and the rest of each list is the card band the room redraws either way. So the probe
      reads the cart's own linear memory, out through the page's host - `Cart.memory()`, new on
      `Cart` in `src/ui/emulator/host.ts`, read by the probe and never by the page - at the
      addresses `snes/scoundrel.luna.sym` names: `7e:2054` `ui_message`, `7e:2000` `ui_game` (byte
      0 `player.health`, byte 16 the room's first card, byte 20 its length), `7e:204c` `ui_cursor`.
      Measured 2026-12-10 at frame 120 against a control with nothing held (control: message "",
      health 20, cursor 0, room `81430483`): `1<<0` prints `YOU SLIPPED PAST THE ROOM`, health 20;
      `1<<1` prints `THE 3S HITS YOU FOR 3`, health **17**, room length **4 → 3**; `1<<3` prints
      `THAT WEAPON IS TOO WORN OUT`; `1<<2` prints nothing. An anchor is read first - `ui_screen` 1,
      health 20, the weapon row starting `WEAPON: `, the control's message row empty - so a message
      in a pressed run is that key's doing. The handhelds have no runtime text in RAM (what the probe
      finds at `0x42d94` / `0xf39d1` is the compiled literals, identical every run), so their face
      bits are read as the engine's number: bytes going `20 → 17` below the framebuffer. The Game
      Boy pays 5 (`0xc074`, `0xc156`, `0x19175`, `0x1921f`, `0x19800`) on `1<<1` and 0 on `1<<0`;
      the Game Gear pays 5 (`0xc088`, `0xc16a`, `0xd1ce`, `0xd1eb`, `0xdb00`) on `1<<0` and 0 on
      `1<<1`. On the SNES that scan is weak - 1 byte at `0x78600` on an avoid, 3 on an engage - so
      it is reported there and asserted nowhere.
- [x] **The hint is built from promises, and the gate holds each one against the cart.** Every key in
      `src/ui/emulator/pads.ts` is a four-tuple `[key, bit, promise, console name]` -
      `['z', 1 << 1, 'engages', 'A']` - and `keysHint` renders the page's sentence from the table
      (grouping keys that share a promise, pluralising its verb, naming the console's word in
      parentheses), so no hand-written line can be right about `z` and wrong about `x`. The SNES
      line the page now shows reads: z engages (A), x avoids (B), c fights with the weapon (X),
      left and up move the cursor left, right and down move the cursor right, Enter starts a new
      game mid-room too (START). The words in parentheses are the cartridges' help rows -
      `A ENGAGE B AVOID` (`ui.c:366`) and `X FIGHT WITH WEAPON` (`ui.c:362`) - not the page's
      invention. `node --max-old-space-size=12288 scripts/pad_probe.mjs --check` reads those
      promises out of `dist/` (so the gate checks the table the page ships) and holds each one
      against the cart: a key with no promise, a promise with no rule, and a promise the cart
      refuses all fail by key name. The pass line and the failure lines it took to prove that
      half has teeth are below this list. (The Game Boy's and Game Gear's promise "starts a new
      game at the title" has no rule: the probe drives the carts mid-room, so that promise is
      reported unchecked rather than passed.)
- [x] **Teeth, measured by reversing the fix** (each restored afterwards): one byte of a lie about
      the SNES weapon bit (13 684 to 13 683) exits 1 naming `snes y`; `START_AT.snes` 7 to 12 exits
      1 with 8 problems; the face bits swapped in `src/ui/emulator/pads.ts` fails
      `tests/emulator-pads.test.ts` (1 of 24 - the suite is 31 tests on the final tree).
      `START_AT.snes` 7 to 8 **passes**, because the control run holds START too and a table of
      differences cancels a shift both runs share - so the gate pins that count to a few frames and
      no further, which is written where a reader will find it. The promise half has its own teeth,
      measured 2026-12-10 the same way: swapping the SNES's `z`/`x` **promises** in `pads.ts`, bits
      untouched so the keymap and the page's behaviour do not change, exits 1 with 2 problems (the
      two lines quoted below). The pixel gate alone cannot see that failure: both bits' counts stay
      exactly the record's.

The gate passing, and the two runs that name a key by what the cartridge said. Measured
2026-12-10, `node --max-old-space-size=12288 scripts/pad_probe.mjs --check` on the pinned carts
(first line, exit 0), then with the SNES's `z`/`x` promises swapped in `src/ui/emulator/pads.ts`
(second and third, exit 1):

```
CHECK OK: 36 bit runs against the control on 3 pinned carts match the record, and every bound
key's promise was held by the cartridge; 16 of the bits move no byte of the frame at all,
which is why those keys are not bound on that port.

snes z (1<<1) promises "avoids", and the cartridge says message "THE 3S HITS YOU FOR 3",
cursor 0, health 17, room 43048383 (the control: message "", cursor 0, health 20, room 81430483)

snes x (1<<0) promises "engages", and the cartridge says message "YOU SLIPPED PAST THE ROOM",
cursor 0, health 20, room 44c88482 (the control: message "", cursor 0, health 20, room 81430483)
```

- [x] **Why 42.7 MB for a 256 KB cartridge, measured.** `node scripts/wasm_sections.mjs` (new; it
      walks the wasm section table, then every function body, every data segment, the `memory`
      section and the file's own `romdev.recompile` descriptor, and each walk
      checks it landed on its section's end) on the pinned bytes: `snes.wasm` is 94.349% code
      (40 285 384 B in 485 function bodies) and 5.610% data (2 395 205 B), and inside the data the
      cartridge image is one segment of 262 144 B at linear `0x100000` - **0.61% of the file**. The
      bulk is the recompiler's translated core, which the code section's `name` section labels
      `shard0`...`shard255`: 256 bodies, 40 199 465 B, **94.148% of the file**, a mean of
      157 029 B (min 116 946, max 168 412) - 8× the Game Boy's 32 shards at 3.4× the size per
      shard (its mean 46 445 B; the Game Gear's 51 021 B over 80 shards). **209 of the 256 are
      exactly 160 657 B** - 33 577 313 B, 78.6% of the file in one repeated shape, which is what
      gzip's 36.8× eats: 1 158 901 B under `gzip -9 -c` (the script's own node zlib prints
      1 156 032 B, a 2 869 B gap that is not explained; no transfer is claimed). The named
      hand-written runtime around the shards is 200 functions, 84 050 B, 0.2% of the file - its
      three biggest are `interp` 32 044 B, `smp_step` 21 409 B, `step` 5 970 B. The Game Boy's
      cart from the same builder is 82.559% code, 306 bodies, none over 100 KB (largest
      68 243 B), and the Game Gear's 91.616%, 175 bodies, one over 100 KB (its `z80_interp`,
      131 827 B): the 23x is a per-core property, not a per-container one. The recompiler's translated source is `snes` 30 files / 5 614 504 B against
      `gb` 11 / 583 476, `sms` 12 / 386 628, `nes` 8 / 212 851, and the SNES's four biggest files are
      precompiled chip units (`ares-chips.json` 3 023 846 B - `necdsp`, `armdsp`;
      `snes9x-chips.json` 1 173 054 B - `dsp`, `seta`, `st018`, `obc1`, `srtc`, `msu1`;
      `snes9x-superfx.json` 705 979 B; `snes9x-apu.json` 152 333 B) - silicon this port's cartridge
      does not use. Not measured: which units the served cart carries (the names in the file are
      `shardN`, not unit names, and no per-unit size was taken), and what the 2 097 152 B data
      segment at linear `0x240000` is.
- [x] **What the served cart says about itself, and the licence that follows.** The
      `romdev.recompile` section of `web/emulators/snes.wasm` (10 863 B, read by the same script)
      names its upstream - snes9x at `185488cd...` - the source it was translated from
      (`romdevtools 0.156.3 (npm), src/analysis/recompile/wat/snes/`) and the licence:
      `LicenseRef-snes9x AND LGPL-2.1-or-later`, whose first term the file writes as "snes9x
      licence: non-commercial, the cart may not be sold or used commercially, and the licence must
      go with every copy". The Game Gear's cart says
      `LicenseRef-GenesisPlusGX AND LGPL-2.1-or-later` (also non-commercial) and the Game Boy's
      `GPL-2.0-only AND MIT` (a source-offering obligation). The page is free, sells nothing and
      keeps no emulator in git -
      the shape the non-commercial term describes - and the rule that follows is that a version
      which charges for anything drops the SNES and Game Gear carts. The `memory` section says the
      42.7 MB is not address space either: 125 pages = 8 192 000 B reserved, no max, and the
      descriptor's largest window with nothing named in it, `0x9b7f1..0x600000` = 5 654 543 B,
      contains the 2 097 152 B segment at `0x240000` - where it sits, not what it is. Not read:
      romdevtools' `LICENSES/` texts, so this is the file's own `terms` array, not the full licence.
- [x] **Served, not just built.** Re-measured on the dev server at :4173 through the page's own
      host: `snes emulators/snes.wasm 42698264B sha256match=true 256x224 litPixels=57344` - 57 344
      lit pixels is every pixel of the frame, the same fact as the `contentBox`. The two handheld
      rows reproduce their 2026-12-09 counts (19 711, 41 119). `curl -sI` on the carts:
      `content-type: application/wasm`, and no `content-encoding`, so the gzip column in the research
      doc is a local `gzip -9 -c`, not a transfer.
- [x] `npm run check` on the final tree → exit 0, **244 tests in 15 files** (`tests/emulator-pads.test.ts`
      31, `tests/web-scale.test.ts` 21; the pad file gained the promise assertions, the per-port
      face bits, the console names and a test that recomputes `keysHint` from the table, so a
      hand-edited sentence cannot drift). The same gate measured 237 tests in 15 files earlier in
      this phase, before the promise work; both counts are of their own tree.
- [x] **A dead citation retired.** `research/wasm-emulators/README.md` cited
      "`snes/MENTAL_MODEL.md:205`" for 814 464 B of wasm / 140 356 B of `.wasc`. No such file is in
      the tree (`git ls-files '*MENTAL_MODEL*'` names only the Game Boy's and the Game Gear's), the
      sentence arrived in `9224c38` (2026-12-09), and the cart measured here is 52x the quoted
      figure. The claim that the port's hand-written 65816 lives at `snes/src/engine/*.s` is stale
      too - `snes/src` is two `.c` files, the assembly is `hdr.asm`, `cards_data.asm`,
      `dungeon_data.asm`. Both are deleted, and the SNES's recompile statement now cites the copy
      romdev bundles.
- [x] **Why the cart is silent, in the port's terms.** `grep -rn "sfx\|SFX\|sound_play\|spc700\|SPC700\|dsp"
src Makefile hdr.asm` (from `snes/`) prints **nothing** - `snes/src` is `ui/snes/main.c` and
      `ui/snes/ui.c`. So `peakSample: 0` is not a recompile defect: this port has no sound to lose,
      and the fix is an SPC700 driver here. Recorded in `snes/README.md` "In the browser" and in the
      research doc's follow-ups.

Not measured by this phase: a browser session (the gates drive the page's host, not Chrome), what
GitHub Pages sends for 42.7 MB (this sandbox has no egress, so the transfer encoding and the
deployed `Content-Type` are unconfirmed), a `frame({op:'flash'})` check on this cart, the `.wasc`
container's size (the build unpacks it and keeps the wasm), a second SNES recompile by hand - so
"the next build prints the same cart bytes" is a claim `--check` will make on CI's run, not one
measured twice - the cart's audio beyond the ring's peak, and the weapon help row itself: the runs
that measured `1<<3` never printed `X FIGHT WITH WEAPON`, because the cursor was not on a usable
monster, so that row's meaning is read from `ui.c`, not from a screenshot. Also not measured: the
served cart's per-unit code sizes (so nothing here says what a LoROM-only recompile would save),
the 2 097 152 B data segment at linear `0x240000`, a browser session with the pad - the promises
are checked against the cartridge, and the browser's key events are unit-tested against `padKey`.
