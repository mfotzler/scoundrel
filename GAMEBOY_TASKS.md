# Game Boy port tasks

Tracker for the `gameboy` branch: Scoundrel on a Game Boy. The rules already exist twice — the
TypeScript original (the design document and the source of the shared scenarios) and the
cartridge engine in `snes/src/game` — and the SNES port is the one that is proven: 153 559 unit
checks, 878 shared-scenario checks, 159 mutants all killed, 5 luna manifests playing the real ROM.
**This port starts from that proven engine and keeps its testing style.**

## Decisions, already made

| Question | Answer |
| --- | --- |
| Where does it live? | `gb/`, beside `snes/`. The branch is cut from `snes`, not `main`: the engine, the shared fixtures and the mutation list live on that branch. |
| Which engine? | A **byte-identical copy** of `snes/src/game` into `gb/src/game`. One rules module, two cartridges. A test diffs the two trees, so a rule that moves in one port fails the other; the shared fixtures stay the oracle. |
| Hardware target | **DMG** (`.gb`, header `$0143 = 0x00`): four greys, one palette byte (`BGP`) for the background, two for sprites. Card kinds are told apart by **shape and rank text**, which is the monochrome answer. CGB colour is a later pass, not the base. |
| Toolchain | romdev's bundled SDCC (sm83) builds, its patched gambatte runs. Nothing is installed on the host. The forked example ships `gb_crt0.s`, `gb_hardware.h`, `gb_runtime.{c,h}` and `patch-header.js`, and they are committed — every byte that compiles is in the repo. |
| How are the cards drawn? | On the **background** layer: a card is 4×5 tiles, four cards is 80 tiles, and the BG map is 32×32 — the room, the HUD and the messages all fit without a scroll. The cursor is a **sprite** (4 tiles, 16×16). No per-line sprite limit, no 40-sprite budget to fight. |
| Screen | 20×18 visible tiles: HUD (health, deck), the weapon and what is attached to it, five rows of cards, the engagement list, three message lines, the key legend. 20 columns wide, so every line is written to fit — the SNES port's UI suite measures its widest line and this port will too. |
| Input | D-pad moves the cursor, **A** engages, **B** avoids, **Select** toggles using the weapon (the GB has no X), **Start** starts a game. |
| Frame discipline | Stage everything in RAM (a shadow tile map, a shadow OAM), then `wait_vblank()` → `oam_dma_flush()` **first**, then a bounded batch of tile writes through `memcpy_vram`. Redraw only on visible change. The five silent-failure footguns of the platform (header, page-aligned OAM shadow, VRAM stores optimised away, DMA from HRAM, hardcoded `$C0xx` state) are treated as design constraints, not surprises. |
| Testing style | The SNES port's, unchanged: a host unit suite for the rules, the shared scenarios, a UI suite over a **mock of the GB runtime**, the same mutation gate, and a scripted playthrough of the real ROM with the state read out of WRAM by symbol. |
| Save game | No battery, no SRAM: a session is 76 bytes of WRAM. Recorded as a deliberate omission, with what an MBC1 battery save would take. |
| Sound | The runtime's APU helpers: a beep per engaged card, a different one for an avoid, a rising figure for a win, a falling one for a loss. No sequenced music. |

## Phase 0 — branch and toolchain probe

- [ ] Branch `gameboy` from `snes`, and say why in the first commit.
- [ ] Fork `gb/tile_engine` (the 20×18 tile-map reference) into `gb/`, keeping the runtime, the crt0
      and the header patcher it ships; build it and run it through romdev in one call
      (`build({output:'run'})`), and prove the loop works on this machine with a screenshot and
      `frame({op:'verify'})`.
- [ ] Graft what the tile map needs from `gb/puzzle`: the vblank COLLECT/FLUSH commit queue, the
      `__at()` pinning of the state past the shadow-OAM page, and the APU SFX. Record the exact build
      incantation (sources, include paths, crt0 path, `codeLoc`) in `gb/README.md`.

## Phase 1 — the engine, byte-identical to the proven one

- [ ] `gb/src/game/{cards,deck,game,rng}.{c,h}` copied from `snes/src/game`, unmodified. The engine
      is pure C89-shape, integers only, no allocation, no hardware — which is why the same bytes
      compile for sm83.
- [ ] `gb/test/`: the host suite — the rules (the SNES port's cases), the **shared scenarios**
      (`snes/fixtures/cases.txt`, the same bytes, read by the same C runner), and the same `test.h`.
- [ ] A **two-port sync test**: the engine files in `gb/src/game` and `snes/src/game` are byte for
      byte the same, and the check says which file diverged. This is what stops "one rules module,
      two cartridges" from becoming a fork.
- [ ] The mutation gate: the same 159 wrong rules, applied to this engine copy, each one killed.

## Phase 2 — the art: 2bpp tiles drawn in code

- [ ] `gb/tools/make_art.py` draws every tile in Python and writes the tile data plus
      `gb/assets/art.h`, which fixes the tile numbers so the pool and the C cannot drift. Layout is
      GB 2bpp: 16 bytes per 8×8 tile, plane 0 then plane 1 per row.
- [ ] The pool: the 96 printable glyphs (ASCII 32..127), four suit icons, the 13 monster faces,
      the weapon and potion faces, the card frame pieces, the cursor. Monochrome means every card is
      readable by **shape**, so the four suits are four silhouettes that survive 8×8 px, and the rank
      is text next to the icon.
- [ ] `gb/tools/check_art.py` proves the generator: the byte layout, the tile count against the VRAM
      block budget, and two tiles decoded back to the pattern they were drawn from. A tile-number
      overflow on GB is silent, so the check is the gate.
- [ ] The palette plan written down: `BGP` for the background (the four greys the cards, text and
      wall use), `OBP0` for the cursor, and the ink/paper contrast that makes a card edge readable
      against the dungeon background.

## Phase 3 — the screens

- [ ] The state machine: title → room → game over, in `gb/src/ui/gb/ui.c`, with **no rule** in it —
      it calls the engine's predicates and actions and draws what the state says.
- [ ] A shadow tile map in RAM and a commit queue: nothing writes VRAM outside vblank, and the
      batch is bounded (the platform's vblank window is ~1 100 cycles and SDCC call overhead is
      steep). Redraw only on visible change, measured by a snapshot of everything the screens show.
- [ ] Input: the `JOYP` multiplex read (both rows, active-low, packed), edge-detected so a held
      button fires once, and the mapping above.
- [ ] The room screen: four cards as BG tiles, the cursor sprite, the HUD, the weapon with its
      attached monsters, the engagement list, the message line, and the key legend.
- [ ] The title and game-over screens, the messages for every action and every refusal (a refusal
      must say why, and its text is pinned by the tests), and the APU SFX.
- [ ] The DMG constraints proven in code, not assumed: every line ≤ 20 columns at its widest
      possible value, every card face within the tile budget, the cursor sprite within OAM, and the
      state **not** at a hardcoded `$C0xx` (the runtime's `shadow_oam` owns `$C100`).

## Phase 4 — the host test suites

- [ ] `gb/test/test_rules.c` — the rules on the host, including the invariants the SNES port's
      mutation gate forced: the engagement list's slots past its count are `CARD_NONE`, the stored
      `status`/`score` are the derived ones, every `can_*` predicate answers what its action does,
      and hit points floor at zero.
- [ ] `gb/test/fixtures.c` — the shared scenarios, byte-identical to the SNES runner, on this engine.
- [ ] `gb/test/test_ui.c` — the screens against a **mock of the GB runtime** (`gb/test/mock/`): the
      joypad, the vblank counter, the tile map, the OAM shadow, the VRAM writes (counted, so a
      frame that redraws while idle fails), the APU registers. Scripted playthroughs: title → room →
      engage three → complete → win, and the loss path, re-checking the drawn tiles against the
      state every frame.
- [ ] `make -C gb/test test` as one gate, with the suites as separate targets so a mutation run can
      say which layer sees a rule.

## Phase 5 — the ROM, measured on the emulator

- [ ] `build({output:'rom'})`: the header patched by the build (logo, checksums, cart type,
      `$0143 = 0x00` for DMG), the ROM within one 32 KB ROM-only cart, and the map recorded
      (`s__DATA`, `_BSS` ends, so `shadow_oam` at `$C100` cannot collide with the state).
- [ ] It boots and renders: `frame({op:'verify'})` says `verified:true`, `background({view:'renderState'})`
      shows LCDC as asked, `tiles({op:'png'})` shows the pool, `palette({source:'live'})` shows BGP.
- [ ] The discipline asserted, not eyeballed: OAM DMA runs from the HRAM stub, the OAM shadow is
      page-aligned, no VRAM write happens outside vblank, and a long run **with input** is stable
      (the platform's classic failure is clean for 3 000 frames and corrupts within 100 once a button
      is pressed).
- [ ] A scripted playthrough, driven by `input` and read out of WRAM by symbol: the same room the
      SNES manifests use, with the engine's fields checked at each press — health, room, deck length,
      the engagement list, the status. The rules watched from outside the ROM.
- [ ] `frame({op:'flash'})` over a real stretch of play (the DMG's high-contrast 4-grey palette is
      exactly the case worth checking), and screenshots kept as the visual record.
- [ ] A `symbols`/`disasm` pass over the built ROM: the engine's routines exist, and the size of the
      code is recorded.

## Phase 6 — gates, docs, and the SNES port untouched

- [ ] `gb/tools/gb.sh`: the host gates (`test`, `mutation`), the art gates (`art`, `art-check`), and
      `rom` printing the exact romdev build to run (the build is the WASM toolchain, not a host
      compiler) — with the `snes.sh` shape so the two ports feel the same.
- [ ] `gb/README.md`: the layout, the build incantation, the memory map this port uses, the frame
      budget with the measurements, and the footguns as they were met here.
- [ ] Root `README.md` and `TASKS.md`: the Game Boy port listed beside the CLI, web and SNES ones,
      with its gates.
- [ ] The **SNES gates re-run** on this branch: the engine copy must not have made the two ports
      drift, and `snes/` must stay green.

## Phase 7 — final verification

- [ ] `npm run check` — TypeScript, the shared scenarios included.
- [ ] `make -C gb/test test` and `make -C snes/test test` — both ports' suites.
- [ ] The mutation gate on **both** engine copies: 159 killed each.
- [ ] Both ROMs build and play: luna 5/5 for SNES, and the GB scripted playthrough plus
      `frame({op:'verify'})` for Game Boy.
- [ ] Deliberate omissions recorded where a reader will look: no CGB colour, no battery save, no
      music, no MBC (32 KB ROM-only is the cart), and what each would take.
