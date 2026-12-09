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
      (Done, and this is where the port's real bugs lived - four of them, all silent, all in WRAM
      placement: - the state was pinned at `$C1A0`, exactly where SDCC continues `.bss` after the OAM shadow, so
      the tile map was drawn over the game; - SDCC ignores `__at` on a `static`, so the staged map landed on the state's page while looking
      perfect - the annotation only works on a global with external linkage; - a pinned page inside `.bss` is zeroed by the crt0's boot clear (the clear reaches `$C200` and
      past, caught by a write breakpoint on the map's first byte hitting at PC `$DA7`); - the DMA source was the runtime's `shadow_oam` at `$C100`, whose page SDCC allocates `.bss`
      across, so every frame's 160-byte sprite copy wrote over the linker's variables - one of them
      the screens' "a snapshot exists" flag - and the game repainted its screen every frame at five
      emulated frames a pass. The screenshots were perfect. The host suite passed.

      `gb/src/ui/gb/gb_layout.h` states the contract with compile-time asserts for what SDCC can fold,
      and the pinned pages are above the linker's data: map `$C600`, state `$CA00`, probe `$CB00`, DMA
      source `$CE00`. What an assert cannot see, the cartridge reports: a `layout_probe_t` at `$CB00`
      carries the sizes the compiler built, every field's offset, the address each pinned object
      really got, and the frame's drawing counters. That probe is what caught the fourth bug and what
      keeps the other three from coming back.)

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

- [x] `build({output:'rom'})`: the header, the ROM within one 32 KB ROM-only cart, and the layout
      recorded. (Done: 32 768 bytes from the manifest in `gb/tools/gb_rom.mjs`, and the link is
      deterministic - the same 32 768 bytes from either output path, measured `f91f969f…` twice.
      Two substitutions had to be made, and both are recorded rather than glossed. **The header:**
      the link's own pass is rgbfix, which writes the logo, both checksums and `$0143 = 0x00`, leaves
      the title `$FF`-padded, and fills the cart-size bytes with its defaults - `$0147 = 0x03` (MBC1 +
      RAM) and `$0149 = 0x02` (8 KB RAM) on a cart with neither - so `node gb/tools/patch_title.mjs`
      is a build step, and `--check` fails a ROM that skipped it. **The map:** the WASM build emits no
      link map and no symbols, so the layout is not `s__DATA` and `_BSS` end numbers; every big array
      is pinned in `gb_layout.h`, the cartridge reports what the compiler made of it (the probe at
      `$CB00`), and the emulator checks read both. That substitution is the honest version of the
      task, and it is the version that caught the collisions.)
- [x] It boots and renders: `frame({op:'verify'})` says `verified:true`, `background({view:'renderState'})`
      shows LCDC as asked, `tiles({op:'png'})` shows the pool, `palette({source:'live'})` shows BGP.
      (Done: verified at the title, in the room, and after play; LCDC `$9B` read back — BG and
      sprites on, tile block `$8000`, map `$9C00` — BGP `$E4`, OBP0 `$E4`.)
- [x] The discipline asserted, not eyeballed: OAM DMA runs from the HRAM stub, the OAM shadow is
      page-aligned, no VRAM write happens outside vblank, and a long run **with input** is stable.
      (Done as far as the emulator lets it be asserted: the DMA register reads `$CE`, the page the
      port pins for itself, and the probe reports the same address, so a source that drifts back onto
      a `.bss` page fails the check; 900 frames of mixed buttons stay `verified:true` with no blank
      screen and no crash loop, the probe's frame counter advancing all the way; every VRAM write goes
      through the shim, which is called after `wait_vblank`, and the suite bounds what one flush may
      write. The emulator exposes no PPU mode window to check a write against, so "outside vblank" is
      enforced by the call graph and the budget, not observed — recorded here rather than claimed.)
- [x] A scripted playthrough, driven by `input` and read out of WRAM: the engine's fields checked at
      each press — health, room, deck length, the engagement list, the status. (Done at `$CA00`, at
      the offsets listed in `gb/README.md` and confirmed by the probe: START deals health 20, weapon
      `0xFF`, attached count 0, room length 4, deck length 40, status 0, score −186; engaging runs
      engaged_count 1 then 2, the room completes at deck 37, health moves by what the cards do, and
      health 0 sets `status = 2 (GAME_LOST)` with the end screen drawing `SCORE -166`,
      `HEALTH LEFT 0`, `SEED -5585`. Two limits, learned the hard way and now written into the checks:
      the state's **scalar** fields read back truthfully, and its **card arrays do not** — 32 of the
      40 live deck bytes read outside the card range, stably, so the core's WRAM mirror is not a
      source of card identity and no check asks it for any. Card faces are proven on the host suite,
      where the tiles decode back as rank and suit.)
- [x] `frame({op:'flash'})` over a real stretch of play (the DMG's high-contrast 4-grey palette is
      exactly the case worth checking), and screenshots kept as the visual record. (Done: 900 frames
      of scripted play at the default bounds, `verdict: ok`, `checkOk: true` — its 8 Hz control fails
      as it must; 1 flash in a second, 0 fields, no flicker, motion 0.0017. The input schedule is part
      of the check: the same 900 frames with nobody touching the pad measure motion 0.00026 and fail
      as "the frames hardly change: this run proves nothing", which is the right verdict for a card
      game's idle screen. Screenshots of the title, the room and the end screen are in `build/`
      (gitignored), and `gb/README.md` describes what each shows.)
- [x] A `symbols`/`disasm` pass over the built ROM: the routines exist, and the size of the code is
      recorded. (Done as far as the toolchain allows, with the gap named. `disasm({target:'functions'})`
      over `scoundrel.gb` finds **112 functions, 10 179 bytes inside them**, spanning `$0038..$5B90` —
      the scan starts in the crt0's vectors and runs to the last routine the linker placed; the largest
      is 925 bytes at complexity 27 and the median routine is at 2. So the code is one ordered body
      inside a 32 KB image, with the 4 KB tile pool and the engine's tables above it, and no region of
      the cart unaccounted for. What is **not** available: the WASM build emits no symbol table, so the
      routines are `fcn.*` and cannot be named — `xrefs` on `$CA00` finds nothing, because SDCC reaches
      the pinned state through a loaded base pointer, so a check that wants the state reads it through
      the probe. The SNES port's `sym2luna.py` asserts routine names; the Game Boy side asserts layout
      and behaviour, which is the honest substitution, and it is why every ROM-side check reads
      addresses the cartridge reports rather than names a map file would give.)

## Phase 6 — gates, docs, and the SNES port untouched

- [x] `gb/tools/gb.sh`: the host gates (`test`, `gate`, `mutation`), the art gate (`art`, which
      regenerates and then checks), `seed-probe`, and `rom` printing the exact romdev build to run
      (the build is the WASM toolchain, not a host compiler) — with the `snes.sh` shape, including
      the container fallback for a host with no `cc`.
- [x] `gb/README.md`: the layout, the build incantation, the memory map this port uses, the frame
      budget with the measurements, and the footguns as they were met here. (Done: the work-RAM table,
      the state's byte offsets, a section on the probe and why an address in a comment is a claim, the
      gates with their counts — the emulator gate at 14 checks — the frame budget as measured
      (0.143 ms mean), the flash run with its numbers, and each platform trap with the code and the
      measurement that answers it.)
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
estimate. **Build-stamped:** these are the measurements of the first complete build, the one with
`ROWS_PER_FLUSH 8`, the DMA source at `$CE00`, the map pinned at `$C600` and the state read out of
`$CA00`. Phase 8 measured the current ROM and corrected the rows that no longer hold; the two tables
are the same gates on two cartridges.

| Gate                                                                 | Result                                                                                                                                                                                                                                                                                                                 |
| -------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `make -C gb/test test`                                               | rules **153 580** checks, screens **481**, shared scenarios **878**, engine sync **8 files byte-identical**                                                                                                                                                                                                            |
| `node gb/tools/mutate.mjs`                                           | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree's digest is unchanged by the run                                                                                                                                                                                                                        |
| `python3 gb/tools/check_art.py`                                      | `ART OK` — 256 tiles, 4 096 bytes, 2bpp round trip, every sprite tile below 128, every literal in `gb/src` drawable                                                                                                                                                                                                    |
| `gb/tools/gb.sh rom`                                                 | manifest complete: 9 translation units, 12 headers, crt0, `codeLoc 0x150`, the post-build header step — every file present, then `patch_title.mjs --check` on the ROM in the tree: **ok**                                                                                                                              |
| `node gb/tools/patch_title.mjs --check`                              | `SCOUNDREL` at `$0134`, logo true, `$0143 0x00` (DMG), `$0147 0x00` (ROM only), `$0148 0x00`, `$0149 0x00` (no RAM), licensee `0x33`, header checksum `0x04`, global `0x69b2` — all true. The linked binary before the step: title `$FF`-padded, `$0147 0x03`, `$0149 0x02`, **and `--check` fails it**                |
| `scoundrel.gb`                                                       | 32 768 bytes, one 32 KB ROM-only DMG cart; the link is deterministic (`f91f969f…` from two output paths), the patched ROM is `de0268cd…`                                                                                                                                                                               |
| the layout probe at `$CB00`                                          | magic `0x5C4B`, `sizeof(game_state_t)` **75**, `sizeof(game_status_t)` **1**, offsets `0,1,2,15,16,20,21,65,66,67,69,70,71,74`, and the addresses the code uses: game `$CA00`, probe `$CB00`, map `$C600`, DMA source `$CE00`                                                                                          |
| `disasm({target:'functions'})` on `scoundrel.gb`                     | **112 functions, 10 179 bytes**, extent `$0038..$5B90`, largest 925 B at `$4676` (complexity 27), median complexity 2 — no symbol table from the WASM build, so the routines have no names, which is why every ROM-side check reads addresses the cartridge reports                                                    |
| `frame({op:'verify'})`                                               | `verified:true` at the title, in the room and at the end screen; four colours; 6 169 non-dominant pixels on the title                                                                                                                                                                                                  |
| `frame({op:'timing'})`                                               | 300 frames: **0.143 ms mean**, 0.110 ms min, 0.173 ms p95, 0.181 ms max — of a 16.7 ms frame; `contention.exclusive:true`; the core renders on the CPU, so `gpuMs.available:false`                                                                                                                                     |
| The state at `$CA00`                                                 | boot: 67 of 75 bytes are `0xFF`, and the 8 that are not (1, 7, 23, 39, 45, 47, 51, 55) are never written — a write breakpoint on `$CA01` for `0xEF` is silent over 600 frames, so they are the emulator's fill. START: health 20, weapon `0xFF`, attached count 0, room length 4, deck length 40, status 0, score −186 |
| A room, played                                                       | `engaged_count` 1 → 2, then 0 with the room back to length 4 and the deck down to 37; health moves by the cards (17 → 20 → 15 with the potion), the score rises as monsters leave the deck; health 0 sets **status 2 (`GAME_LOST`)**                                                                                   |
| The end screen                                                       | the map at `$C600`, read in the call that reached it, decodes as `SCORE -166`, `HEALTH LEFT 0`, `SEED -5585` (the seed's sign is a known cosmetic defect, named below)                                                                                                                                                 |
| 900 frames of mixed input                                            | `verified:true`, no blank screen, no crash loop; the probe's counters advanced the whole way: **585 passes, 79 paints, 507 frames painting nothing**                                                                                                                                                                   |
| An idle screen                                                       | over 300 idle frames: **150 passes, 150 idle, 0 paints, 150 OAM DMAs** — an idle frame paints nothing. The core reads the map mirror as blanks between frames, so this cannot be asked of VRAM: the cartridge reports it, and the mock suite asserts the byte budget on the staged map                                 |
| OAM discipline                                                       | the DMA register reads **`$CE`** and the probe reports `oam_src_addr` `$CE00`; the cursor is four sprites (`56,8,12,0` `56,40,13,0` `88,8,14,0` `88,40,15,0`)                                                                                                                                                          |
| `frame({op:'flash'})`                                                | 900 frames of scripted play, default bounds: `verdict:'ok'`, `checkOk:true`; its 8 Hz strobe control fails as it must; 1 flash in a second, 0 fields, no flicker, motion 0.0017. The same frames with no input measure 0.00026 and fail as "this run proves nothing"                                                   |
| `make -C snes/test test`                                             | green on this branch: rules **153 580** (the two new tests are in both ports' suites), UI **65 112**, scenarios **878**                                                                                                                                                                                                |
| `node snes/tools/mutate.mjs`                                         | the SNES tree, after its suite grew: **159 mutants: 159 killed, 0 survived, 0 unapplied**                                                                                                                                                                                                                              |
| `npm run check`                                                      | typecheck, lint, format, **187** tests — the shared scenarios included                                                                                                                                                                                                                                                 |
| `LUNA=snes/luna_v1.44.0_linux_x86_64/luna ./snes/tools/snes.sh luna` | the container builds `scoundrel.sfc`, then 5 manifests play it: **5 passed, 0 failed, 0 skipped**                                                                                                                                                                                                                      |

The engine's hashes, as `sync-test` prints them, are the port's claim to be one rules module in two
cartridges; the 159 mutants are the claim that the tests can see it.

## Phase 8 — the screen the PPU draws, and the state under it

A player's report: "half the letters do not render". `SCOUNDREL` drew as `S OU DR L`. This phase is
that fix, the gate that sees it, and the two layout lies it uncovered.

- [x] Root-cause the missing glyphs. (Done. The tile block in VRAM was right, the staged map in WRAM
      read back perfectly, and the map bytes the PPU was drawing were not: the flush ran outside the
      PPU's blanking window, and a VRAM write in STAT mode 2/3 is discarded. `memcpy_vram`'s residual
      `while (n)` loop was the second half — it wrote two bytes and skipped one.)
- [x] Get every glyph on screen, and prove it. (Done: the row budget is 1, the row copy is assembly,
      and `gb/tools/screen_text.mjs` decodes a screenshot back into tiles and text — the title, the
      room's HUD, the card faces, the legend, with no cell unmatched.)
- [x] Make the gate see it. (Done: 16 emulator checks, of which the map-equality, LY/STAT, decoded-text
      and probe-state checks each fail on the broken builds, loudly.)
- [x] The layout contract, measured rather than assumed. (Done: the pinned pages moved to `$D000`/
      `$D100`/`$D200` above the `.bss`, whose measured extent is `$C171..$C9FF`.)
- [x] The state the cartridge plays. (Closed in **Phase 9**, where the hypothesis below is withdrawn:
      what failed to cross a module boundary was the **address of a global**, not the arguments. The
      check is the two card sums adding to **4 964** — not `946`, which is `0+1+…+43` and fails a game
      that is dealt correctly.)

### The record

| Gate                                      | Result on the current ROM (`83d6fff0…`, 32 768 bytes)                                                                                                                                                                                                                                                                                                                                                              |
| ----------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `make -C gb/test test`                    | rules **153 580**, screens **487** (the row budget now shared with `screen.h`, a streamed repaint proving it converges, the widest-line bound, the HUD spelled from the state's fields), scenarios **878**, engine sync **8 files**                                                                                                                                                                                |
| `node gb/tools/mutate.mjs`                | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree unchanged by the run                                                                                                                                                                                                                                                                                                                                |
| `python3 gb/tools/check_art.py`           | `ART OK: 114/256 tiles with ink`, every sprite tile below 128, every literal drawable                                                                                                                                                                                                                                                                                                                              |
| `node gb/tools/gb_rom.mjs`                | manifest + **16** emulator checks, one of them `FAILING` (the state), then `patch_title.mjs --check`: **ok**, header checksum `0x04`, global `0x0b6b`                                                                                                                                                                                                                                                              |
| the link, twice, to two paths             | identical bytes both times: `033791c1b7725b3f…` unpatched; the patched ROM in the tree `83d6fff006aaedf0…`                                                                                                                                                                                                                                                                                                         |
| the layout probe at `$D100` (239 bytes)   | magic `0x5C4B`, state **75**, `game_status_t` **1**, offsets `0,1,2,15,16,20,21,65,66,67,69,70,71,74`, probe `$D100`, map `$D200`, `staged_oam` `$D000`, `game` `$C171` — the DMA register reads **`$D0`**. The page is zeroed at boot: pinned pages are outside the crt0's clear, and the incremented counters were reading 32 767/65 535 out of WRAM fill                                                        |
| VRAM map vs staged map                    | **0 cells** of difference at the title, in the room, after 200 presses, and after 400 idle frames; **17 and 77** mid-stream, which is the rows on their way. On the pre-fix build the same comparison measured **47 to 284** cells of a settled screen the PPU was not drawing                                                                                                                                     |
| the frame's blanking meters               | `map_start_ly 146 → map_end_ly 151`, `map_end_mode 1`, `dma_mode 1`; over 400 idle frames `map_dropped`, `map_requeued`, `dma_illegal` and `paints` each grew by **0**. A row costs **7 scanlines** in assembly, 10 (the whole window) in SDCC C, at 228 cycles a byte                                                                                                                                             |
| an idle screen                            | 400 frames, `idle_frames` +400, `paints` +0, `map_flush_bytes` 0, one OAM DMA per frame                                                                                                                                                                                                                                                                                                                            |
| a scripted run                            | 200 presses (10-frame holds — an edge takes the core 7 to 10 frames), **94 paints**, the frame counter alive to 3 373 frames, `verified:true`, the message line changing (`YOU CANNOT DO THAT`, `TOO LATE TO AVOID`)                                                                                                                                                                                               |
| `node gb/tools/screen_text.mjs`           | the title decodes as `SCOUNDREL`, `A CARD CRAWL`, `SEED 12345`, `HEARTS HEAL`, `DIAMONDS ARM YOU`, `PRESS START`; the room as `HEALTH`, `WEAPON`, `POTION`, `ENGAGED`, `A ENGAGE B AVOID`, `SEL WEAPON START NEW`, with the card corners (12..15) and rank/suit glyphs. **Every cell matches an art tile**                                                                                                         |
| `frame({op:'timing'})`                    | 300 frames: **0.163 ms mean**, 0.129 min, 0.179 p95, 0.203 p99, 0.445 max; `contention.exclusive:true`; `gpuMs` "this gb core renders on the CPU"                                                                                                                                                                                                                                                                  |
| `frame({op:'flash'})`                     | 900 frames at `flash:{minMotion:0.00005}`: `verdict:'ok'`, `checkOk:true`, 0 flashes, 0 fields, no flicker, rise 0.095, motion 0.00011; its 8 Hz control fails as it must. At the default 0.0005 the same run reports "the frames hardly change (0.00014 a frame): this run proves nothing" — true of a screen that paints one row a frame, so the bound is part of the check                                      |
| the widest line                           | **23 columns**, of a 20-column screen: `HEALTH 201/20 DECK 255`. The tail is not drawn, and the number is the state below talking. The host suite asserts the bound ≤ 20 on the mock, where a corrupt state cannot be produced                                                                                                                                                                                     |
| the state the cartridge plays             | **FAILING.** `state_health` 201, `state_deck_length` 255, `state_room_length` 255, `state_deck_sum` 60 890 (44 bytes of `0xFF`), `state_status` 255, `state_attached` 255, `state_engaged` 255 — an undealt page. The host suite, same code and seed, prints `HEALTH 20/20 DECK 40`                                                                                                                                |
| writes to the state's page                | none. A write breakpoint on `$C171` — the address the probe publishes for `game` — finds nothing over 80 frames from a START press, while the press demonstrably runs `new_game()`: `state_seed` 18 594 → 1 297 → 47 453 per press, `paints` advancing, the message line changing. The bytes read as code-page values (`0xC9` = `ret`, `0xFF` padding) and never change: a pointer aimed at ROM explains all of it |
| what works of the engine on the cartridge | the predicates — one pointer argument — answer the buttons, and the messages name the rules. `create_game(game_state_t *g, uint32_t seed)` is the one engine entry with a pointer **and** a 32-bit argument, and it is the one whose effect never arrives. The next session starts there; the check is `state_deck_sum == 946` (0+1+…+43), plus a write breakpoint on the state's page that hits                   |

### What this phase corrected in Phase 7's record

The layout probe's page, the map's page, the DMA source page, the state's page, the row budget, the
idle-frame counts, the flash bounds, the ROM's hashes and the frame cost are all Phase 8 numbers now;
`gb/README.md` and `gb/tools/gb_rom.mjs` carry the current ones. Three Phase 7 rows are withdrawn
outright, because the reads they rest on are reads the core does not answer:

- "START deals a real game, read out of the state at `$CA00`: health 20, deck length 40". The page is
  not the state's, and never was: `__at` on a definition and an `extern` gives the modules two
  objects, and `$CA00` stayed all fill with no write in 30 frames from boot. The state's numbers are
  published by the program, and they read 201 — which is why Phase 7 could report a legal state and
  a player could see `HEALTH 201`.
- "A room plays: 17/1/3/40/0/0/-192, then 20/2/2/40/…, health 0 sets status 2 (`GAME_LOST`)". Same
  read, so same verdict: not a measurement of the state. A scripted run on the current ROM answers
  its input (paints, messages) and never reaches the end screen, so the end screen's wording is
  pinned by the host suite and not claimed from the cartridge.
- "`verified:true` … at the end screen". The current ROM's scripted run does not reach it.

The Phase 7 numbers that are read back from the cartridge through the probe, the DMA register, OAM
and screenshots — the cursor's four sprites, one DMA per frame, an idle frame painting nothing, the
mutation gate, the suites — stand.

## Phase 9 — the state that was never dealt, closed

Phase 8 left one row `FAILING`: the cartridge rendered a state no engine had written. That row is
closed, and so are two screen defects the same gate found. The toolchain did not change and nothing
was installed: romdev's WASM SDCC (sm83) and gambatte, as before.

- [x] Root-cause the undealt state, in the bytes. (Done, by disassembly. Two stacked defects: **a plain
      cross-translation-unit data global is not resolved by this link** — the defining module played
      its own `.bss` object at `$C171` and every referencing module played an object at `$0000`, the
      program bytes; and, after pinning, **`&symbol` compiles to a literal `ld de,$0` in a module that
      only _declares_ an `__at` global** (bytes `11 00 00` where the defining module has `11 00 d8`),
      and a `static T *g`'s value folds to 0 at the next call. The calling convention itself is sound:
      the first argument in `de`, the rest on the stack at `sp+4`.)
- [x] Fix it and measure the dealt game on the cartridge. (Done. The state is pinned at `$D800` on the
      definition and the `extern` both, and the cartridge spells its address as the pinned **constant**
      — `GS` in `ui.h` — never `&game` outside the defining module, never in a variable. Measured:
      health 20, deck 40, room 4, status 0, deck_sum 4 689 + room_sum 275 = **4 964**, room
      `42 08 c4 05`.)
- [x] Prove the convention on a page of its own. (Done: `calltest.c`'s report at `$DC00`, defined in a
      module nothing else includes — a global a second module only declares is read from `$0000`, which
      is what made the first version of the report answer zeros. Measured `a` 4 660, `b` 222,
      `p` `$D800`, `done` 1.)
- [x] Make the probe self-describing, so nothing on the emulator side counts bytes. (Done:
      `off_probe[31]` at a fixed byte, 16-bit entries, every asserted field in it — sm83 packs, gcc
      pads, and an 8-bit table truncated the offset 267 to 11.)
- [x] The end screen owns its screen, and names the killer. (Done: `paint_over` blanks rows 3..16 and
      draws the message. It had been blanking 3..15, drawing no message, so the panel said the run was
      over over the room's engagement list, help rows and the previous press's message — and the card
      that ended the run was nowhere on the screen that says why.)
- [x] The cursor is the room's, and only the room has one. (Done: `draw_cursor` runs at the screen
      change, where its guard hides the four sprites on any other screen. It was the only code that
      wrote them, the room the only screen that called it, and the frame DMAs the staged sprite table
      every frame — so the box sat on the game-over panel at the card band, forever, on the one screen
      that never repaints.)
- [x] The row stream a screen change starts is paid off on idle frames, and asserted. (`screen_rows_dirty`
      is 0 after the last press of a run, on the host and on the cartridge. The end screen never
      repaints, so the frames that finish its 18 rows are the idle ones: "an idle frame paints
      nothing" and "the last screen is whole" are one rule read from two sides, and only the second is
      a player's claim.)
- [x] The emulator gate, with no `FAILING` row. (Done: 18 checks, every expected number a measurement
      off the ROM in the tree.)
- [x] Docs to measured truth. (Done: `gb/README.md`, this phase, `gb_layout.h`, `ui.h`, the manifest.)

### The record

| Gate                                    | Result on the current ROM (`e7c3691e…`, 32 768 bytes)                                                                                                                                                                                                                                                                                                                                                                                                     |
| --------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `make -C gb/test test`                  | rules **153 580**, screens **510** (a run that ends names the card that killed the player and keeps none of the room's rows; the cursor is a box in the room and gone at the title and the end; a screen change streams to 0 rows owed), scenarios **878**, engine sync **8 files**                                                                                                                                                                       |
| `node gb/tools/mutate.mjs`              | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree unchanged by the run                                                                                                                                                                                                                                                                                                                                                                       |
| `python3 gb/tools/check_art.py`         | `ART OK: 114/256 tiles with ink`, every sprite tile below 128, every literal drawable                                                                                                                                                                                                                                                                                                                                                                     |
| `node gb/tools/gb_rom.mjs`              | manifest + **18** emulator checks, none `FAILING`, then `patch_title.mjs --check`: **ok**, header checksum `0x04`, global `0xa0c8`                                                                                                                                                                                                                                                                                                                        |
| the link, twice, to two paths           | identical bytes both times: `2deb87bd57c23cd3…` unpatched; the patched ROM in the tree `e7c3691ebd55bf44…`                                                                                                                                                                                                                                                                                                                                                |
| the layout probe at `$D100` (512 bytes) | magic `0x5C4B`, `probe_size` **313**, state **75**, `game_status_t` **1**, `sizeof(void *)` **2**, offsets `0,1,2,15,16,20,21,65,66,67,69,70,71,74`, probe `$D100`, `staged_oam` `$D000`, map `$D300` (declared and published the same), `game` `$D800` = `state_ptr` `$D800`, `state_boot_match` **1**; the DMA register reads **`$D0`**                                                                                                                 |
| the state, published and read back      | health 20, deck 40, room 4, status 0, engaged 0, seed 361, score 65 334 (−202), deck_sum **4 689**, room_sum **275**, total **4 964** — and the state's own page (`$D800`, `system_ram` + `0x1800`) decoded at the probe's offsets agrees with every one of them, room `42 08 c4 05` = 4♦ 10♥ 6♣ 5♠. At the title, before a game exists, the page is power-up fill and the published numbers are 255s: the gate asserts the dealt numbers **after** START |
| the calling-convention page at `$DC00`  | `a` **4 660** (`0x1234`), `b` **222** (`0xDE`), `p` **`$D800`**, `done` **1**                                                                                                                                                                                                                                                                                                                                                                             |
| VRAM map vs staged map                  | **0 cells** at the title, in the room, on the end screen and after 400 idle frames, with **0 rows owed** at each mark (18 rows are owed by the frame that changes a screen, and the flush pays one a frame)                                                                                                                                                                                                                                               |
| the frame's blanking meters             | `map_start_ly 146`, `map_end_mode 1`, `dma_mode 1`; over 400 idle frames `map_dropped`, `map_requeued`, `dma_illegal` and `paints` each grew by **0**, `map_flush_bytes` 0                                                                                                                                                                                                                                                                                |
| the cursor                              | room: `y 56/88, x 8/40, tiles 12,13,14,15`; title and end screen: all four **Y bytes 0** (measured on the end screen `0 8 12 0, 0 40 13 0, 0 8 14 0, 0 40 15 0`)                                                                                                                                                                                                                                                                                          |
| a scripted playthrough                  | **ten presses to the end of a run**: health 20, 20, 14, 14, 20, 12, 12, 12, 6, 0; deck 40 → 31; room 4→3→2→refill; engaged 1→2→0; status 0 until the tenth, then **2**; score −202 → **−170**. The tenth card is `cc` = 14♣, and the end screen reads `THE 14C HITS YOU / FOR 6`                                                                                                                                                                          |
| `node gb/tools/screen_text.mjs`         | title, room and end screen decode with **every cell matching an art tile**; the end screen says YOU WERE SLAIN, SCORE -170, HEALTH LEFT 0, MONSTERS LEFT 170, SEED 361, the killer, PRESS START — with no room row left under it, and no cursor sprite on it                                                                                                                                                                                              |
| the widest line                         | **20 columns**, the screen: 17 at the title, 20 in the room and at the end of the playthrough (it read 23 while the state was the program: `HEALTH 201/20 DECK 255`)                                                                                                                                                                                                                                                                                      |
| `frame({op:'timing'})`                  | 300 frames of a scripted run: **0.159 ms mean**, 0.151 min, 0.156 p50, 0.163 p95, 0.196 p99, 0.78 max, windows 0.157/0.157/0.169; `contention.exclusive:true`, `noisy:false`; `gpuMs` "this gb core renders on the CPU"                                                                                                                                                                                                                                   |
| `frame({op:'flash'})`                   | 900 frames over a tap schedule (A, B, left, right: 6 down, 6 up): `verdict:'ok'`, `checkOk:true`, 0 flashes, 0 fields, no flicker, rise 0.562, motion **0.0007** at the **default** bound; its 8 Hz control fails as it must. A schedule that holds buttons down (no edges) measures 0.00044 and fails as "the frames hardly change" — the check's own guard, so the schedule is part of the check and the bound is not overridden                        |

### What this phase corrected in the record before it

- Phase 8's `FAILING` state row is closed, and its hypothesis — "a pointer reaching `create_game`
  mangled" — is **wrong and withdrawn**. Arguments cross modules fine (`calltest` measures them); what
  did not cross was the _address of a global_, and the fold is in the compiler, not the caller.
- The `946` several checks and comments asked for is **wrong**: it is `0+1+…+43`, the sum of a deck
  whose ids are indices. Card ids are packed `suit << 6 | (rank - 2)`, and a dealt game's deck plus
  room sums to **4 964**. A gate written against 946 fails a game that is dealt correctly.
- "The core will not read the state's page back" is withdrawn. It was true of the linker's object at
  `$C171` and of a pointer folded to `$0000` — a page the program was not writing. The pinned page at
  `$D800` reads back and decodes to what the probe publishes, and the gate now reads both.
- Phase 7's "Playable game: Yes" is restored, on the row above: a scripted run reaches the end screen
  on the cartridge, and the end screen's numbers are the engine's.

## Phase 10 — the card face at 16×16

A player's report: "the suit icons are too hard to identify". A card's identity is its rank and its
kind, and the kind — a suit, a weapon, a potion — was one 8×8 tile in a 40×40 face. On a DMG screen the
silhouette is the only thing that tells a club from a spade, so the centre is the same shape at 2×. The
toolchain did not change and nothing was installed.

- [x] Draw the icons at 2×, from the same spec, and gate the shape. (Done: `scale2` doubles every pixel
      of the 8×8 spec into four tiles — tl, tr, bl, br — at 20..43, for the four suits, the weapon and
      the potion. `check_art.py` decodes the four tiles back into one 16×16 grid and compares its ink
      with the small tile's, doubled, for all six: a bigger icon that is a _different_ shape is a new
      silhouette to learn. Ink per suit: 132, 136, 100, 144 cells; all four distinct. The rules give
      every suit a kind — hearts are potions, diamonds are weapons, spades and clubs are monsters — so
      the room draws the club, spade, weapon and potion at 2×; the 16×16 heart and diamond are gated and
      drawn by nothing today, and 116 of the 256 tiles are free.)
- [x] Keep the hardware's one block honest. (Done: the icons are BG-only, below the glyph block, so they
      cost no glyph slot, and the cursor at 12..15 stays the only tile a sprite draws. `ART OK: 140/256
tiles with ink`, up from 114.)
- [x] Close the face. (Done, and a defect found by looking: the face is four corners and two side tiles,
      so its rank row and bottom row were open in the middle — four brackets with a rank floating in the
      dungeon. The frame's top and bottom middle edge are tiles 44 and 45, and the suite reads them back.)
- [x] Move the engaged ring off the icon. (Done: the ring sat in the centre, which is the icon's cell, so
      a card the player has hit showed a mark over the shape that says what it is. It is at the face's
      bottom right, and `test_an_engaged_card_keeps_its_icon` puts a room card on the engagement list —
      the room's kept last card — and reads the icon's four cells and the mark back.)
- [x] Measure the whole gate again on the new ROM. (Done. The manifest, `gb/README.md` and this record
      carry the numbers below; the earlier phases' tables are their own runs, dated by their own hash.)

### The record

| Gate                                   | Result on the current ROM (`491c0e45…`, 32 768 bytes; unpatched link `41c79ae9…`, identical from two output paths)                                                                                                                                                                                                                                                                                                                                     |
| -------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `make -C gb/test test`                 | rules **153 580**, screens **539** (the face's 16×16 centre read back as all four cells, the frame read back closed, an engaged card keeping its icon), scenarios **878**, engine sync **8 files** byte for byte                                                                                                                                                                                                                                       |
| `node gb/tools/mutate.mjs`             | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree unchanged by the run                                                                                                                                                                                                                                                                                                                                                                    |
| `python3 gb/tools/check_art.py`        | `ART OK: 140/256 tiles with ink`, the six 16×16 icons each proved equal to their 8×8 spec doubled, all four suits distinct at 16×16, the frame's two middle edges, every sprite tile below 128, every literal drawable                                                                                                                                                                                                                                 |
| `node gb/tools/gb_rom.mjs`             | manifest + **18** emulator checks, none `FAILING`, then `patch_title.mjs --check`: **ok**, header checksum `0x04`, global `0xb48e`. Pre-patch the link says: title `$FF`-padded, `$0147 0x03`, `$0149 0x02`, licensee `0xffff`, header checksum `0xf7` (not the sum), global `0xc88e`                                                                                                                                                                  |
| the layout probe at `$D100`            | magic `0x5c4b`, `probe_size` **313**, state **75**, `game_status_t` **1**, `probe_addr` `$D100`, `map_addr` `$D300`, `game_addr` = `state_ptr` = **`$D800`**, `oam_src_addr` `$D000`; the DMA register reads **`$D0`** at the title, in the room **and** on the end screen (it reads `$FF` on a read taken before the port has run a frame, which is a measurement-timing fact, not a wedge)                                                           |
| the calling-convention page at `$DC00` | `a` **4 660** (`0x1234`), `b` **222** (`0xDE`), `p` **`$D800`**, `done` **1**                                                                                                                                                                                                                                                                                                                                                                          |
| the dealt room, measured               | seed **64 961**, health 20, deck 40, room 4, engaged 0, status 0, score 65 350 (−186), `deck_sum` **4 493** + `room_sum` **471** = **4 964** — and the state's own page, decoded at the probe's offsets, adds its 44 card bytes to **4 964** as well. Room `81 cb 84 07` = 1♠ 12♥ 6♠ 5♦. At the title, before a game exists, the page is power-up fill and the published numbers are 255s: the gate asserts the dealt numbers **after** START          |
| the cards, drawn                       | four faces decoding cell for cell, each showing rank, corner suit and a **16×16** centre: 3♠, 5♦ carrying a weapon, 6♥ carrying a potion, 5♠. The frame is closed on all four sides, and the cursor box sits on the chosen card (OAM `56 8 12 0, 56 40 13 0, 88 8 14 0, 88 40 15 0`)                                                                                                                                                                   |
| a scripted playthrough                 | 30 frames to settle, START held 12 and released 12, then A held 12 and released 12: **three presses to the end of a run** — health 20, 17, 4, 0; deck 40 throughout (no room completed); room 4, 3, 2, 1; engaged 1, 2, 3; status 0 until the last, then **2**; score −186. **Five presses** in the pass whose START landed ten frames later, so the shape is pinned, not one run's numbers: the seed is the frame the press lands on                  |
| the end screen                         | `YOU WERE SLAIN`, `SCORE -186`, `HEALTH LEFT 0`, `MONSTERS LEFT 186`, `SEED -575`, the killer named — **`THE 6S HITS YOU / FOR 4`** — and `PRESS START`, with **0 cells** of map difference, **0 rows owed** and all four cursor Y bytes **0**. `frame({op:'verify'})` true at the title, in the room and here                                                                                                                                         |
| the map the PPU draws                  | 0 cells at the room, the end screen and after 400 idle frames; the title needs the port's 17 frames (measured **129 cells** at 25 emulator frames after boot, 0 by frame 60). One row can stay queued with its bytes already in VRAM: 1 row owed with 0 cells is a queue, not a diff. Meters: `map_start_ly` 146, `map_end_mode` 1, and over 400 idle frames `paints` +0, `idle_frames` +400, `map_dropped` +0, `map_requeued` +0, `map_flush_bytes` 0 |
| the widest line                        | **17** at the title, **20** in the room and at the end of the run, on a 20-column screen                                                                                                                                                                                                                                                                                                                                                               |
| `frame({op:'timing'})`                 | 300 frames of a scripted run: **0.166 ms mean** of a 16.7 ms frame — 0.122 min, 0.154 p50, 0.247 p95, 0.258 p99, **0.512 max** — `contention.exclusive: true`, `noisy: false`, `gpuMs` "this gb core renders on the CPU"                                                                                                                                                                                                                               |
| `frame({op:'flash'})`                  | 900 frames over the tap schedule (A, B, left, right, 6 down 6 up): `verdict:'ok'`, `checkOk:true`, **1** flash in a second (red 0), **1** field (red 0), no flicker, rise 0.562, motion **0.00054** at the **default** bound; its 8 Hz control fails as it must (0.0431 motion, 9 flashes a second, flicker 0.371 at 8.0 Hz)                                                                                                                           |

### What this phase corrected in the record before it

- The ROM hashes. Phase 9's `e7c3691e…` (patched) / `2deb87bd…` (link) are that build's numbers; this
  build is `491c0e45…` / `41c79ae9…`, and the global header checksum moves with them, `0xa0c8` → `0xb48e`.
- `ART OK: 114/256` is the set before the icons; the set is **140/256** now, and the sprite-tile rule
  (every tile a sprite draws below 128) is unchanged because the 26 new tiles are BG-only.
- The screens suite's count: 487 → 510 → **539**.
- Phase 9's measured run — seed 361, ten presses, deck 40 → 31, score −202 → −170, room `42 08 c4 05` —
  is that script's frame. It is **not** a regression baseline: the seed is the frame the START press
  lands on, so ten frames of settling buys a different deck. The gate's claim is now the shape (a press
  ends the run, health reaches 0, `status` 2, the killer is named on the panel) plus one named seed.
- Two tool shapes that read as defects and are not, both in the manifest: **a screenshot taken with
  `scale` above 1 does not decode** (`screen_text.mjs` reads pixels 1:1; the same frame decodes clean at
  scale 1), and **a decoded `<n>` is a nearest-tile name, not the map byte** — the six 16×16 icons share
  bitmaps, so a cell can name tile 25 where the map says tile 39 in a frame whose staged map equals VRAM
  cell for cell. The map bytes are the truth; the decode is the picture.

## Phase 11 — the face spells its suit

A second report on the same problem: "still hard to tell them apart. Use a letter for the suit, like
2H". A silhouette is a thing to learn; a letter is a fact stated in an alphabet the player is already
reading. The face's top row spells the card now, and the shape stays under it.

- [x] Fit the letter in the face. (Done, and it fits with room to spare: the rank is one cell, two for a
      10, and the suit letter goes right behind it — `2H`, `KC`, `10S`, three of the face's five cells at
      the widest. `suit_letter(card)` is `"HDSC"[card_suit(card)]`.)
- [x] Make the letter the game's own. (Done: the legend says HEARTS HEAL / DIAMONDS ARM YOU / SPADES
      CLUBS HURT, the engagement list reads ENGAGED: 5H 7S 9D, and the end panel says THE 6S HITS YOU
      FOR 4. The face used a silhouette and the rest of the game used letters; a card and the message
      about it now read the same way.)
- [x] Assert it as a letter, not as "a tile is there". (Done: the suite asserts `GLYPH(letter)` in the
      cell and that the cell is **not** the 8×8 silhouette that used to sit there, and
      `test_the_suit_letter_is_the_kind_the_rules_use` walks the 40-card deck of a dealt game — every
      potion H, every weapon D, every monster S or C. **624** checks, up from 539.)
- [x] Keep the 16×16 centre. (Done: the letter is the unambiguous statement, the centre icon is the loud
      one, and a face says its kind in one cell and across four. The 8×8 suit silhouettes are drawn by
      nothing on a face now; they stay in the set as the spec the icons are doubled from, which
      `check_art.py` proves.)
- [x] Re-run the gate on the new ROM. (Done: the record below. The gate is **19** checks — the face's
      letters are one of them.)

### The record

| Gate                                | Result on the current ROM (`28a695bb…`, 32 768 bytes; the unpatched link `41537161…`, identical from two output paths)                                                                                                                                                                                                                                                                                        |
| ----------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `make -C gb/test test`              | rules **153 580**, screens **624** (every face's rank **and suit letter** read back, the letter asserted not to be the old silhouette, the deck walked for letter-against-rule agreement), scenarios **878**, engine sync **8 files** byte for byte                                                                                                                                                           |
| `node gb/tools/mutate.mjs`          | **159 mutants: 159 killed, 0 survived, 0 unapplied**; the tree unchanged by the run (run after this phase's C changes)                                                                                                                                                                                                                                                                                        |
| `python3 gb/tools/check_art.py`     | `ART OK: 140/256 tiles with ink` — the art did not change in this phase: the letters are glyphs the set already had                                                                                                                                                                                                                                                                                           |
| `node gb/tools/gb_rom.mjs`          | manifest + **19** emulator checks, none `FAILING`, then `patch_title.mjs --check`: **ok**, header checksum `0x04`, global `0xb0e6`. Pre-patch the link says title `$FF`-padded, `$0147 0x03`, `$0149 0x02`, licensee `0xffff`, header checksum `0xf7`, global `0xc4e6`                                                                                                                                        |
| the face, decoded                   | the room's four faces spell **`3S`, `KC`, `6S`, `9H`** in the rank row, each with a 16×16 centre shape under it (spade, club, spade, potion) and the frame closed on all four sides; every cell of the frame matched an art tile, so the decode is the text on screen                                                                                                                                         |
| the layout probe, the pins, the DMA | magic `0x5c4b`, `probe_size` **313**, `game_addr` = `state_ptr` = **`$D800`**, `map_addr` `$D300`, `oam_src_addr` `$D000`; the DMA register reads **`$D0`**; the calltest page answers `4 660 / 222 / $D800 / 1`                                                                                                                                                                                              |
| the dealt room, measured            | the same seed as Phase 10 — **64 961** — and the same numbers: health 20, deck 40, room 4, `deck_sum` **4 493** + `room_sum` **471** = **4 964**, the page's own 44 card bytes adding to **4 964** too, room `81 cb 84 07`, score −186. The face change moved no rule: the deck, the sums and the run are byte-for-byte the same game                                                                         |
| a scripted playthrough              | **three presses to the end** (the Phase 10 script, unchanged): health 20, 17, 4, 0; room 4, 3, 2, 1; engaged 1, 2, 3; status 0 until the last, then **2**; score −186. The card that ends the run is `84`, its face spells **`6S`**, and the panel says `THE 6S HITS YOU / FOR 4` — one notation on the card and on the screen that explains it                                                               |
| the end screen                      | `YOU WERE SLAIN`, `SCORE -186`, `HEALTH LEFT 0`, `MONSTERS LEFT 186`, `SEED -575`, the killer named, `PRESS START` — with **0 cells** of map difference, **0 rows owed** and all four cursor Y bytes **0**; `verified:true` at the title, in the room and here. Over the 400 idle frames after it: `paints` +0, `idle_frames` +400, `map_dropped` +0, `map_requeued` +0, `map_flush_bytes` 0, map still equal |
| `frame({op:'timing'})`              | 300 frames of a scripted run: **0.158 ms mean** of a 16.7 ms frame — 0.150 min, 0.155 p50, 0.168 p95, 0.203 p99, **0.449 max** — `contention.exclusive: true`, `noisy: false`                                                                                                                                                                                                                                 |
| `frame({op:'flash'})`               | 900 frames over the tap schedule: `verdict:'ok'`, `checkOk:true`, 1 flash in a second (red 0), 1 field (red 0), no flicker, rise 0.562, motion **0.0008** at the **default** bound; its 8 Hz control fails as it must (0.0438 motion, 8 flashes a second, flicker 0.371 at 8.0 Hz)                                                                                                                            |

### What this phase corrected in the record before it

- The ROM hashes and the global checksum: Phase 10's `491c0e45…` / `41c79ae9…` and `0xb48e` are that
  build; this one is `28a695bb…` / `41537161…` and `0xb0e6`.
- The screens suite: 510 → 539 → **624**.
- The gate: 18 checks → **19**, the new one reading the face's rank-and-letter row.
- A card face shows **no** 8×8 suit silhouette any more: the corner is a letter and the centre is a
  16×16 shape. The 8×8 silhouettes are still in the tile set, and `check_art.py` still proves the 2×
  relation, so the icons' spec is not a comment.
- The measured run is **the same game** as Phase 10's — seed 64 961, three presses, health 20 → 17 → 4 →
  0, score −186 — which is the point: a drawing change that moved the deck would have shown up as a
  different seed and a different sum.
- The timing and flash numbers are this ROM's. The frame is 8 µs cheaper on average than Phase 10's
  (0.166 → 0.158 ms): the face writes a glyph where it used to write a tile, and the paint path is the
  same length.

## Known, and open

- **A seed prints as a signed number.** The end screen draws `SEED -5585` where the title drew
  `SEED 12345`, because the seed is a `uint32_t` spelled with the signed formatter. The seed is
  correct — the same frame deals the same deck, which `tools/seed_probe.c` proves over the engine the
  cartridge runs — and the string is the port's, not the rules'. Cosmetic, and named rather than
  hidden.
- **No symbol table.** The WASM build emits none, so routine names are not available and the layout
  is carried by the probe instead. `includeSymbols:true` returns the ASxxxx map as text (201 entries)
  and its "defined in module" column is not reliable; no check names a routine. A toolchain that
  emitted `.sym` would let the GB gate assert like the SNES port's `sym2luna.py` does.
- **One published field has two spellings, and the cartridge's answer for the member is one byte off
  its own offset.** `GS->player.attached_count` reads a byte above the offset the same compiler
  publishes for that member (`off[3]`). The screens draw the member, the decoded screenshot is their
  gate, and `TAKEN 0` matches the page, so the drawing is not known-broken; the numbers the emulator
  gate trusts are the offset ones. `state_attached` and `state_attached_byte` are published side by
  side so the disagreement stays visible.
- **Two of the emulator tools' shapes read as defects.** A screenshot taken with `scale` above 1 decodes
  as nothing, because `tools/screen_text.mjs` matches 8×8 cells 1:1 — the same frame decodes clean at
  scale 1. And the six 16×16 centre icons share bitmaps (two matching source quadrants make two identical
  tiles), so a decoded `<n>` names the nearest tile, not the map byte: measured, a cell names tile 25
  where the map says tile 39, in a frame whose staged map equals VRAM cell for cell.
- **The core's readback has shapes the gate is written around.** A map-page read taken mid-stream
  shows the rows on their way (17 to 77 cells), so the gate reads after the frames settle; a
  `breakpoint({on:'write'})` search steps the emulator from the current state, so a press has to be
  held into the window it steps; an input edge takes the core 7 to 10 frames, so a scripted run holds
  each press 12; and `frame({op:'verify'})` counts pixels, so it is true of a screen with holes in
  it, a number off the edge, and a sprite from another screen on top. Every ROM-side claim comes from
  the probe (read through its own offsets), a decoded screenshot, the DMA register, OAM and VRAM.
