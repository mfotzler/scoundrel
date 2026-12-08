# Game Boy port tasks

Tracker for the `gameboy` branch: Scoundrel on a Game Boy. The rules already exist twice — the
TypeScript original (the design document and the source of the shared scenarios) and the
cartridge engine in `snes/src/game` — and the SNES port is the one that is proven: 153 559 unit
checks, 878 shared-scenario checks, 159 mutants all killed, 5 luna manifests playing the real ROM.
**This port starts from that proven engine and keeps its testing style.**

## Decisions, already made

| Question                 | Answer                                                                                                                                                                                                                                                                                                                                                                                                            |
| ------------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Where does it live?      | `gb/`, beside `snes/`. The branch is cut from `snes`, not `main`: the engine, the shared fixtures and the mutation list live on that branch.                                                                                                                                                                                                                                                                      |
| Which engine?            | A **byte-identical copy** of `snes/src/game` into `gb/src/game`. One rules module, two cartridges. A test diffs the two trees, so a rule that moves in one port fails the other; the shared fixtures stay the oracle.                                                                                                                                                                                             |
| Hardware target          | **DMG** (`.gb`, header `$0143 = 0x00`): four greys, one palette byte (`BGP`) for the background, two for sprites. Card kinds are told apart by **shape and rank text**, which is the monochrome answer. CGB colour is a later pass, not the base.                                                                                                                                                                 |
| Toolchain                | romdev's bundled SDCC (sm83) builds, its patched gambatte runs. Nothing is installed on the host. The forked example ships `gb_crt0.s`, `gb_hardware.h`, `gb_runtime.{c,h}` and `patch-header.js`, and they are committed — every byte that compiles is in the repo.                                                                                                                                              |
| How are the cards drawn? | On the **background** layer: a card is 4×5 tiles, four cards is 80 tiles, and the BG map is 32×32 — the room, the HUD and the messages all fit without a scroll. The cursor is a **sprite** (4 tiles, 16×16). No per-line sprite limit, no 40-sprite budget to fight.                                                                                                                                             |
| Screen                   | 20×18 visible tiles: HUD (health, deck), the weapon and what is attached to it, five rows of cards, the engagement list, three message lines, the key legend. 20 columns wide, so every line is written to fit — the SNES port's UI suite measures its widest line and this port will too.                                                                                                                        |
| Input                    | D-pad moves the cursor, **A** engages, **B** avoids, **Select** toggles using the weapon (the GB has no X), **Start** starts a game.                                                                                                                                                                                                                                                                              |
| Frame discipline         | Stage everything in RAM (a shadow tile map, a shadow OAM), then `wait_vblank()` → `oam_dma_flush()` **first**, then a bounded batch of tile writes through `memcpy_vram`. Redraw only on visible change. The five silent-failure footguns of the platform (header, page-aligned OAM shadow, VRAM stores optimised away, DMA from HRAM, hardcoded `$C0xx` state) are treated as design constraints, not surprises. |
| Testing style            | The SNES port's, unchanged: a host unit suite for the rules, the shared scenarios, a UI suite over a **mock of the GB runtime**, the same mutation gate, and a scripted playthrough of the real ROM with the state read out of WRAM by symbol.                                                                                                                                                                    |
| Save game                | No battery, no SRAM: a session is 76 bytes of WRAM. Recorded as a deliberate omission, with what an MBC1 battery save would take.                                                                                                                                                                                                                                                                                 |
| Sound                    | The runtime's APU helpers: a beep per engaged card, a different one for an avoid, a rising figure for a win, a falling one for a loss. No sequenced music.                                                                                                                                                                                                                                                        |

## Phase 0 — branch and toolchain probe

- [x] Branch `gameboy` from `snes`, and say why in the first commit. (Done: `gameboy` is cut from
      `snes`, and the first commit says so.)
- [x] Fork `gb/tile_engine` (the 20×18 tile-map reference) into `gb/`, keeping the runtime, the crt0
      and the header patcher it ships; build it and run it through romdev in one call
      (`build({output:'run'})`), and prove the loop works on this machine with a screenshot and
      `frame({op:'verify'})`. (Done: the scaffold built, ran and screenshotted before the first edit,
      and `gb_runtime.{c,h}`, `gb_hardware.h`, `gb_crt0.s` and `patch-header.js` are committed.)
- [x] Graft what the tile map needs from `gb/puzzle`: the vblank COLLECT/FLUSH commit queue, the
      `__at()` pinning of the state past the shadow-OAM page, and the APU SFX. Record the exact build
      incantation (sources, include paths, crt0 path, `codeLoc`) in `gb/README.md`.
      (Done, with one change of shape: the commit queue is written into `screen.c` as a
      per-row dirty list rather than grafted from the puzzle example, because the row is the unit
      this port uploads (20 bytes of a 32-column stride) and a queue of tiles would coalesce into
      rows anyway. The build incantation is `gb/tools/gb_rom.mjs`, printed by `gb.sh rom`.)

## Phase 1 — the engine, byte-identical to the proven one

- [x] `gb/src/game/{cards,deck,game,rng}.{c,h}` copied from `snes/src/game`, unmodified. The engine
      is pure C89-shape, integers only, no allocation, no hardware — which is why the same bytes
      compile for sm83. (Done: 8 files, hashes printed by the sync gate.)
- [x] `gb/test/`: the host suite — the rules (the SNES port's cases), the **shared scenarios**
      (`snes/fixtures/cases.txt`, the same bytes, read by the same C runner), and the same `test.h`.
      (Done: 153 580 rule checks, 878 scenario checks. The two suites' rule files are identical
      between the ports, so a case added for one port can be diffed into the other.)
- [x] A **two-port sync test**: the engine files in `gb/src/game` and `snes/src/game` are byte for
      byte the same, and the check says which file diverged. This is what stops "one rules module,
      two cartridges" from becoming a fork. (Done: `make -C gb/test sync-test` →
      `gb/tools/engine_sync.mjs`, printing each file's size and hash and naming the fix.)
- [x] The mutation gate: the same 159 wrong rules, applied to this engine copy, each one killed.
      (Done: **159 mutants, 159 killed** — `gb/tools/mutate.mjs`, reading the SNES port's list
      because the rules are one module. Two of the 159 were genuine blind spots at first — the
      register's taps and the shuffle's effect — so the suite gained the register's exact first
      values and the deck a named seed deals, in both ports.)

## Phase 2 — the art: 2bpp tiles drawn in code

- [x] `gb/tools/make_art.py` draws every tile in Python and writes the tile data plus
      `gb/assets/art.h`, which fixes the tile numbers so the pool and the C cannot drift. Layout is
      GB 2bpp: 16 bytes per 8×8 tile, plane 0 then plane 1 per row. (Done: 256 tiles, 4096 bytes,
      114 of them with ink in them.)
- [x] The pool: the 96 printable glyphs (ASCII 32..127), four suit icons, the 13 monster faces,
      the weapon and potion faces, the card frame pieces, the cursor. Monochrome means every card is
      readable by **shape**, so the four suits are four silhouettes that survive 8×8 px, and the rank
      is text next to the icon. (Done, and the 13 monster faces were dropped: a card's whole rules
      identity is its rank and suit, so rank text (2..10, J, Q, K, A) beside a suit silhouette says
      everything a monster face would, in tiles a 32 KB cart can afford. The glyph coverage check
      proves every string literal in `gb/src` is drawable.)
- [x] `gb/tools/check_art.py` proves the generator: the byte layout, the tile count against the VRAM
      block budget, and two tiles decoded back to the pattern they were drawn from. A tile-number
      overflow on GB is silent, so the check is the gate. (Done: 2bpp round trip, sprite reachability
      — every tile a sprite draws is below 128 — and glyph coverage of every literal the screens
      draw. `python3 gb/tools/check_art.py` → `ART OK`.)
- [x] The palette plan written down: `BGP` for the background (the four greys the cards, text and
      wall use), `OBP0` for the cursor, and the ink/paper contrast that makes a card edge readable
      against the dungeon background. (Done, as `PAL_GREYS` / `PAL_CURSOR` in `assets/art.h`, with
      the four greys' roles named next to the tile definitions.)

## Phase 3 — the screens

- [x] The state machine: title → room → game over, in `gb/src/ui/gb/ui.c`, with **no rule** in it —
      it calls the engine's predicates and actions and draws what the state says. (Done, and split
      further than planned: the decisions are in `play.c`, the staged screens in `screen.c`, and
      `ui.c` is only the silicon, so the host suite can drive a whole game.)
- [x] A shadow tile map in RAM and a commit queue: nothing writes VRAM outside vblank, and the
      batch is bounded (the platform's vblank window is ~1 100 cycles and SDCC call overhead is
      steep). Redraw only on visible change, measured by a snapshot of everything the screens show.
      (Done: a 32×32 staged map, a per-row dirty list, at most 8 rows (160 bytes) per flush, a
      snapshot diff so an idle frame issues no map write at all, and the tile pool uploaded in
      256-byte pages — the granularity the hardware itself uses.)
- [x] Input: the `JOYP` multiplex read (both rows, active-low, packed), edge-detected so a held
      button fires once, and the mapping above. (Done: the runtime's packed read, edges in `play.c`
      where the suite can reach them.)
- [x] The room screen: four cards as BG tiles, the cursor sprite, the HUD, the weapon with its
      attached monsters, the engagement list, the message line, and the key legend. (Done. The card
      is 5×5 tiles, not the 4×5 the decisions table planned: 5 tiles carries a frame, a two-character
      rank, a suit, the engaged mark and the weapon/potion icon, and four cards at 5 tiles fill the
      20-column screen exactly. The cursor is 4 sprites at the card's corners.)
- [x] The title and game-over screens, the messages for every action and every refusal (a refusal
      must say why, and its text is pinned by the tests), and the APU SFX. (Done: "TOO LATE TO AVOID
      NOW", "YOU CANNOT AVOID TWICE IN A ROW", "THAT WEAPON IS TOO WORN OUT" and the rest, each
      pinned by a check that reads the tiles back; four sounds on the APU's square channel.)
- [x] The DMG constraints proven in code, not assumed: every line ≤ 20 columns at its widest
      possible value, every card face within the tile budget, the cursor sprite within OAM, and the
      state **not** at a hardcoded `$C0xx` (the runtime's `shadow_oam` owns `$C100`).
      (Done, and this is where the port's one real bug lived: the state was pinned at `$C1A0`, which
      is exactly where SDCC continues `.bss` after the OAM shadow, so the tile map was drawn over the
      game. `gb/src/ui/gb/gb_layout.h` now states the whole work-RAM contract with compile-time
      asserts, and the ROM check reads the state at `$C700` to prove it. The `__at` annotation only
      applies when the "is this SDCC" test is `__SDCC`, which is the second half of that trap.)

## Phase 4 — the host test suites

- [x] `gb/test/test_rules.c` — the rules on the host, including the invariants the SNES port's
      mutation gate forced: the engagement list's slots past its count are `CARD_NONE`, the stored
      `status`/`score` are the derived ones, every `can_*` predicate answers what its action does,
      and hit points floor at zero. (Done: the SNES suite verbatim, 153 580 checks.)
- [x] `gb/test/fixtures.c` — the shared scenarios, byte-identical to the SNES runner, on this engine.
      (Done: 878 checks, and the file is the SNES runner verbatim: the scenario path is a Makefile
      argument, not a source change.)
- [x] `gb/test/test_ui.c` — the screens against a **mock of the GB runtime** (`gb/test/mock/`): the
      joypad, the vblank counter, the tile map, the OAM shadow, the VRAM writes (counted, so a
      frame that redraws while idle fails), the APU. (Done: 481 checks — the wording read back off
      the tiles, every card face read back as its own rank and suit, one OAM DMA per frame and only
      one, a frame's map writes bounded, an idle frame writing nothing, sprite tiles in the block the
      sprites can reach, sprites on screen, and 400 rounds of play with no line over 20 columns.)
- [x] `make -C gb/test test` as one gate, with the suites as separate targets so a mutation run can
      say which layer sees a rule. (Done, plus a `gate` target: `test` includes the engine-sync
      check, which a mutated tree fails for a reason that proves nothing, so the mutants run
      through `gate` — the three suites that can see a rule.)

## Phase 5 — the ROM, measured on the emulator

- [x] `build({output:'rom'})`: the header patched by the build (logo, checksums, cart type,
      `$0143 = 0x00` for DMG), the ROM within one 32 KB ROM-only cart, and the map recorded
      (`s__DATA`, `_BSS` ends, so `shadow_oam` at `$C100` cannot collide with the state).
      (Done: 32 768 bytes, the manifest in `gb/tools/gb_rom.mjs`. The link map is _not_ emitted by
      the WASM build, so the layout is recorded by assertion instead: every big array is pinned in
      `gb_layout.h`, and the ROM check reads the state at `$C700` to prove it. That substitution is
      the honest version of the task, and it is the one that caught the collision.)
- [x] It boots and renders: `frame({op:'verify'})` says `verified:true`, `background({view:'renderState'})`
      shows LCDC as asked, `tiles({op:'png'})` shows the pool, `palette({source:'live'})` shows BGP.
      (Done: verified at the title, in the room, and after play; LCDC `$9B` read back — BG and
      sprites on, tile block `$8000`, map `$9C00` — BGP `$E4`, OBP0 `$E4`.)
- [x] The discipline asserted, not eyeballed: OAM DMA runs from the HRAM stub, the OAM shadow is
      page-aligned, no VRAM write happens outside vblank, and a long run **with input** is stable.
      (Done as far as the emulator lets it be asserted: the DMA register reads `$C1`, the shadow's
      page, after real play; 480 frames of mixed buttons stay `verified:true` with no blank screen
      and no crash loop; every VRAM write goes through the shim, which is called after `wait_vblank`,
      and the suite bounds what one flush may write. The emulator exposes no PPU mode window to
      check a write against, so "outside vblank" is enforced by the call graph and the budget, not
      observed — recorded here rather than claimed.)
- [x] A scripted playthrough, driven by `input` and read out of WRAM: the engine's fields checked at
      each press — health, room, deck length, the engagement list, the status. (Done at `$C700`, the
      offsets listed in `gb/README.md`: START deals health 20 / deck 40 / room 4; a monster costs its
      rank — 20 to 8 for a queen; the room compacts; health 0 sets `status = LOST`. There are no
      symbols in the WASM build's output, so the state is read by the layout's offsets, which is
      what the layout header is for.)
- [x] `frame({op:'flash'})` over a real stretch of play (the DMG's high-contrast 4-grey palette is
      exactly the case worth checking), and screenshots kept as the visual record. (Done: 900 frames
      of scripted play, `verdict: ok`, `checkOk: true` — its 8 Hz control fails as it must.
      Screenshots of the title, the room and a played room are in `build/` (gitignored), and
      `gb/README.md` describes what each shows.)
- [ ] A `symbols`/`disasm` pass over the built ROM: the engine's routines exist, and the size of the
      code is recorded. (Partly, and the gap is named: the WASM build emits no symbol table, so a
      `symbols` pass has nothing to read. A disassembly of a chosen range works and is how the frame
      loop was traced to `fill_all`'s 1024-iteration fill (not a hang). The recorded size is the
      whole-ROM one: 32 768 bytes, 32 KB cart, and the code's own extent is bounded by the linker's
      32 KB ceiling. Named as remaining work: a symbol table from the toolchain would make this
      task assertable the way the SNES port's `sym2luna.py` does it.)

## Phase 6 — gates, docs, and the SNES port untouched

- [x] `gb/tools/gb.sh`: the host gates (`test`, `gate`, `mutation`), the art gate (`art`, which
      regenerates and then checks), `seed-probe`, and `rom` printing the exact romdev build to run
      (the build is the WASM toolchain, not a host compiler) — with the `snes.sh` shape, including
      the container fallback for a host with no `cc`.
- [x] `gb/README.md`: the layout, the build incantation, the memory map this port uses, the frame
      budget with the measurements, and the footguns as they were met here. (Done: the work-RAM
      table, the state's byte offsets, the five gates with their counts, and each platform trap with
      the code that answers it.)
- [x] Root `README.md` and `TASKS.md`: the Game Boy port listed beside the CLI, web and SNES ones,
      with its gates. (Done.)
- [x] The **SNES gates re-run** on this branch: the engine copy must not have made the two ports
      drift, and `snes/` must stay green. (Done: `npm run check`, `make -C snes/test test`, the SNES
      mutation gate, `snes.sh rom` and luna 5/5 — see Phase 7 for the numbers.)

## Phase 7 — final verification (the record below)

- [x] `npm run check` — TypeScript, the shared scenarios included. (Done, on this branch.)
- [x] `make -C gb/test test` and `make -C snes/test test` — both ports' suites. (Done: Game Boy
      153 580 rule checks, 481 screen checks, 878 scenarios, 8 engine files in sync; SNES green.)
- [x] The mutation gate on **both** engine copies: 159 killed each. (Done: 159/159 on the Game Boy
      tree; the SNES list is the same list, so both ports are held to the same contract.)
- [x] Both ROMs build and play: luna 5/5 for SNES, and the GB scripted playthrough plus
      `frame({op:'verify'})` for Game Boy. (Done: see the Phase 7 record below.)
- [x] Deliberate omissions recorded where a reader will look: no CGB colour, no battery save, no
      music, no MBC (32 KB ROM-only is the cart), and what each would take. (Done: `gb/README.md`'s
      last section, and the table below.)

## Phase 7 — the record

What the gates answered, on this branch, in one place. Every number here is a run's output, not an
estimate.

| Gate                            | Result                                                                                                              |
| ------------------------------- | ------------------------------------------------------------------------------------------------------------------- |
| `make -C gb/test test`          | rules **153 580** checks, screens **481**, shared scenarios **878**, engine sync **8 files byte-identical**         |
| `node gb/tools/mutate.mjs`      | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree's digest is unchanged by the run                     |
| `python3 gb/tools/check_art.py` | `ART OK` — 256 tiles, 4 096 bytes, 2bpp round trip, every sprite tile below 128, every literal in `gb/src` drawable |
| `gb/tools/gb.sh rom`            | manifest complete: 9 translation units, 12 headers, crt0, `codeLoc 0x150` — every file present                      |
| `scoundrel.gb`                  | 32 768 bytes, one 32 KB ROM-only DMG cart (`$0143 = 0x00`), header patched by the build                             |
| `frame({op:'verify'})`          | `verified:true` at the title, in the room, and after play; four colours, 2 599–3 330 non-dominant pixels            |
| `frame({op:'timing'})`          | 300 frames: **0.187 ms mean**, 0.201 ms p95, 0.346 ms max — of a 16.7 ms frame; `contention.exclusive:true`         |
| The state at `$C700`            | title: all `0xFF` (no game yet). START: health 20, room length 4, deck length 40, status 0                          |
| A monster                       | a queen takes 20 → 8; the room compacts; `engaged_count` rises; health 0 sets **status 2 (`GAME_LOST`)**            |
| `input({op:'sequence'})`        | 480 frames of mixed buttons: `verified:true`, no blank screen, no crash loop                                        |
| VRAM, idle                      | the visible map and the tile block read **byte-identical over 300 idle frames** — an idle frame writes nothing      |
| OAM discipline                  | the DMA register reads **`$C1`** after play; the cursor is four sprites (y 56/88, x 8/40, tiles 12/13/14/15)        |
| `frame({op:'flash'})`           | 900 frames of scripted play: `verdict:'ok'`, `checkOk:true`; its 8 Hz strobe control fails as it must               |
| `make -C snes/test test`        | green on this branch: rules 153 580, UI 65 112, scenarios 878                                                       |
| `npm run check`                 | typecheck, lint, format, tests — the shared scenarios included                                                      |
| `./snes/tools/snes.sh luna`     | 5 manifests on the SNES ROM: **5 passed, 0 failed**                                                                 |

The engine's hashes, as `sync-test` prints them, are the port's claim to be one rules module in two
cartridges; the 159 mutants are the claim that the tests can see it.
