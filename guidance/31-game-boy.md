# 31. Game Boy port

Answers: **what an SDCC sm83 port looks like, what the PPU's vblank window really buys, and the list of
silent ways this platform kills a game.** Source of truth for your port: romdev's `platform({op:'doc',
platform:'gb', name:'mental_model'})` and `name:'troubleshooting'`, plus [Pan Docs](links.md). Scoundrel
figures are labelled with their file:line and dated 2026-12-10; **none is a baseline**.

Legend: `GB` = `gb/README.md`, `GBT` = `GAMEBOY_TASKS.md`, `GBS` = `gb/tools/gb.sh`,
`GBR` = `gb/tools/gb_rom.mjs`, `GBR2` = `gb/gb_runtime.c`, `GBM` = `gb/test/Makefile`,
`MM`/`TRB` = romdev's GB mental model / troubleshooting docs.

## 1. Toolchain, build, header step

- Compiler: **SDCC's sm83** (the same SDCC that powers SMS/GG/MSX); `language:"asm"` routes through
  RGBDS instead (`MM:19`). **Nothing here installs a compiler**: the suites need `cc`, `make`, `node`,
  `python3`, and when `cc` is missing they run in the SNES port's container image; "the ROM itself is
  never built here: it is built by romdev's bundled SDCC" (`GBS:13-18`).
- **Version drift to fix in your own docs**: the mental model names SDCC **4.4.0**, `AGENTS.md` names
  **4.2.0** for the enum-width fact, and no document states the version this cart was built with. Pin it,
  in the record, per build.
- Wrapper subcommands (`gb/tools/gb.sh`): `test`, `gate`, `art`, `seed-probe`, `mutation`, `rom`,
  `shot SHOT`, `clean` (`GBS:4-11`); the usage text is generated from the header comment
  (`GBS:26`) — a pattern worth copying, so the help can't drift from the script.
- The build is a romdev **manifest** build: `output: 'rom'`, `platform: 'gb'`, `crt0Path`,
  `codeLoc: 0x150` (`GBR:74-90`). Why `0x150`: "past the header's entry point and the Nintendo logo the
  crt0 checks: the stock gb crt0 vectors end at `$0100` and the header table runs to `$0150`"
  (`GBR:88-89`). `output: "project"` **does not compile nested `.c` files** (`GB:252`).
- Every header is registered **twice** — as `<dir>/<name>` and bare `<name>` — because "a header named
  once fails the build with `Can't open include file`" (`GBR:287`).
- The **header step** is the build's `postBuild`: `node gb/tools/patch_title.mjs`, verified by the same
  with `--check` (`GBR:101-102`). `gb.sh rom` runs `--check` on the tree's ROM: "a ROM that has not had
  the step run fails here, which is the point: the header is what makes the image a cartridge"
  (`GBS:92-95`).
- What the step writes (`GBR:104-116`): title `GAME at $0134` (the 11-byte field `$0134..$013E`), the
  logo at `$0104`, `$0143 = 0x00` (DMG only), `$0147 = 0x00` (ROM only), `$0149 = 0x00` (no RAM),
  licensee `"33"` at `$0144/$0145`, the **header checksum at `$014D`** (sum of `$0134..$014C`, each as
  `-b-1`) and the **global checksum at `$014E/$014F`**, big-endian, over every byte except those two.
- The trap that step fixes, verbatim: the link's bundled rgbfix "fills the cart-size bytes with its
  defaults — `$0147 0x03` (MBC1 + RAM) and `$0149 0x02` (8 KB of cartridge RAM), **on a cart with no MBC,
  no RAM and no battery**" (`GB:253-255`), and `$0149` is "the one field that is not merely untidy,
  because a flash cart allocates a save the cart cannot keep" (`GBR:111-112`).
- The trio, recorded (`GBR:145`): `$0148 0x00` (32 KB), `$0149 0x00` (no RAM), licensee `0x33`, header
  checksum **`0x04`**. **The global checksum is a function of every byte, so it is a dated number, not a
  constant**: `0xb0e6` for the pre-fix cart, `0xcd3b` for the post-fix cart, while `$014D` did not move —
  it covers only `$0134..$014C`.
- Determinism measured: "the same sources, the same 32 768 bytes, from either output path (`41537161…`
  twice, unpatched, and the patched ROM in the tree `28a695bb…`)" (`GB:260-261`).
- Host-suite flags, verbatim: `CFLAGS ?= -std=c99 -Wall -Wextra -Werror -O1` (`GBM:25`). **There is no
  `--std=c11` anywhere in the Game Boy docs** (grep: zero hits) — copy the flags from the Makefile, not
  from another port's README.

## 2. The hardware numbers that bind

| Surface            | The rule                                                                                                                                                                                                                                                                                        |
| ------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| screen             | 160×144; the LCD is **154 scanlines** tall, visible 0-143, **vblank 144-153** (`MM:253`)                                                                                                                                                                                                        |
| tiles              | 2bpp, **16 bytes per 8×8 tile**, plane 0 then plane 1 per row (`GBT:63`); `$8000-$97FF` holds **384 tiles × 16 B** (CGB: 768, dual-banked) (`MM:163-164`)                                                                                                                                       |
| sprite tile reach  | **sprites read the lower 4 KB of the tile block only**: every sprite tile stays below tile **128**, and `tools/check_art.py` proves it (`GB:550-552`, `GB:180-181`)                                                                                                                             |
| BG map             | 32×32 at `$9800`; the window can use a second map (LCDC bit 6 → `$9C00`) (`TRB:215`, `MM:163-164`)                                                                                                                                                                                              |
| OAM                | **40 slots**, 160 bytes at `$FE00-$FE9F`, each `{ Y, X, tile, attr }`; **Y is offset by 16**, **X by 8**; `LCDC.1` must be set; **10 sprites per scanline**, and the hardware drops the 11th+ (`MM:230-239`)                                                                                    |
| this port's budget | cards are drawn on the **BG**, the cursor is a sprite (4 tiles, 16×16), so "no per-line sprite limit, no 40-sprite budget to fight" (`GBT:17`); "DMG allows 40 sprites and 10 per scanline, and this spends 4" (`gb/src/ui/gb/screen.c:6`)                                                      |
| window             | **WX is screen X plus 7** (`WX=7` is the left edge; WX 0-6 causes real pixel-pipeline glitches; WX ≥ 167 pushes it off-screen); **the window has no height register** — from WY it owns every line to the bottom; **sprites are not clipped by it** (`TRB:197-217`)                             |
| palettes           | DMG: `BGP` `$FF47` — 1 byte, 4 colours × 2 bits — plus `OBP0`/`OBP1`. CGB: **64 B BG + 64 B OBJ** = 8 palettes × 4 colours × 2 B (BGR555), and `BCPS` needs **bit 7 (auto-inc)** — without it every write to `BCPD` hits the same byte (`MM:196-211`)                                           |
| header byte        | `$0143`: `0x00` DMG-only, `0x80` CGB-aware, `0xC0` CGB-only (won't boot on DMG) (`MM:215-219`)                                                                                                                                                                                                  |
| WRAM               | **8 KB at `$C000-$DFFF`** on DMG (`GBR2:256-257`); VRAM is 8 KB; this cart is 32 KB, ROM-only, no battery (`GB:4`)                                                                                                                                                                              |
| serial / link      | `SB` `$FF01` and `SC` `$FF02` are declared in `gb_hardware.h:72-73`, and **no serial/link rule is written down anywhere in the port's docs** (grep: `serial` appears only in `gb_crt0.s:76`, `gb_hardware.h`, `MM:324`). If you ship link play, you are writing that documentation from scratch |

## 3. The silent-failure list

The port's own summary: "**Every one of these is silent: the game keeps running, and shows a wrong
screen**" (`GB:477`).

- **The #1 SDCC footgun** (`TRB:59-61`): a byte-copy loop that writes through an `__xdata` pointer.
  `for (uint8_t i = 0; i < 16; i++) dst[i] = src[i];` **miscompiles**: SDCC emits code that writes to the
  **return address**, the stack is corrupted, and the CPU crashes with **`PC` near `$002B`** and `SP`
  corrupt. "The build SUCCEEDS and the ROM boots, so it looks like a logic bug — but it's codegen"
  (`TRB:67-74`). The fix: the bundled **`memcpy_vram(dst, src, n)`**, never a raw loop to VRAM;
  `build({output:'rom'})` with `lint:"strict"` flags the raw pattern as a pre-flight error (`TRB:76-85`).
  Scoundrel met it exactly: adding a 75-byte state mirror to the probe "did exactly that: the frame loop
  stopped, input stopped registering, and the CPU sat near `$002B`", named by the pre-flight lint as
  `xdata-copy-miscompile` (`GB:490-493`).
- **The `uint8` loop-bound trap** (`TRB:87-97`): `for (i = 0; i < 32 * 32; i++)` — "255 < 1024 is ALWAYS
  true → infinite… SDCC does **not** warn. Use `uint16_t` for any loop whose bound can exceed 255."
- **Raw VRAM stores can be optimized away**: SDCC sm83 treats `*((uint8_t*)0x8000) = x;` as dead code;
  use `memcpy_vram` or a `volatile uint8_t *` (`MM:103-107`).
- **OAM DMA is page-quantised, and it is silent.** `DMA` (`$FF46`) takes **the high byte only**: the
  hardware copies 160 bytes from `source*0x100`. If `shadow_oam` lands at `$C017`, `oam_dma_copy(&shadow_oam)`
  latches `$C0` and the DMA runs over `$C000..$C09F` — "**silent garbage in OAM**, sprites never appear
  where you put them" (`GBR2:248-253`). Declare the shadow with `__at(0xCXYZ)` where `Y` is 0..F and
  `ZX = 0`: "the low byte MUST be `$00`" (`GBR2:260-263`).
- **The `$FF` fetch quirk** (`MM:121-133`): a spin that runs from ROM fetches `$FF` for every instruction
  (the bus-conflict default), which decodes as `rst $38` → stack corruption → intermittent `LCDC = $FF`,
  BG VRAM wiped, sprites jumping. The symptom, verbatim: "works clean for 3000 frames with no input,
  corrupts within 100 frames once a button is held". The DMA stub belongs in **HRAM** (`$FF80-$FFFE`) —
  during the copy, only HRAM is accessible (`MM:243-249`).
- **WRAM traps that look like miscompiles** (`MM:143-154`): poking a hardcoded `$C0xx` pointer for game
  state overlaps your statics; "symptom looks exactly like an SDCC codegen bug — e.g. a 32-bit xorshift
  PRNG that 'degenerates' so every roll is identical (it's not miscompiling; its seed is being clobbered)".
  Scoundrel's own version (`GB:486-489`): writing `(BASE + row * COLS) & 0xFF` and `>> 8` **as two
  statements** produced a destination of `$AA00` for row 0 — "a blank screen, a clean upload per the
  probe, no write to `$9C00`. One local, spelled once."
- **A pinned page inside `.bss` is zeroed at boot and scribbled after** — `.bss` reaches about `$C9FF`,
  which is why the pinned pages start at `$D000` (`GB:498-500`).
- **A pinned page is not zeroed**: "the fields the program _assigns_ were truthful and the fields it
  _increments_ accumulated from `0xFF` — `map_dropped` 32 767, `dma_illegal` 65 535, for a run that
  dropped nothing" (`GB:501-503`).
- **A plain cross-module data global is not resolved by this link**: every module that references it plays
  an object at `$0000` — the program bytes, where writes are ignored and every read is the same byte
  forever (`GB:504-509`).
- **`&symbol` folds to a literal zero in a module that only _declares_ an `__at` global** (`GB:510-515`):
  pass the pinned **constant**, never `&game`. The bytes: `11 00 00` in the consumer against `11 00 d8`
  in the module that defines it (`GB:53-54`).
- The `__at` family, all four (`GB:524-535`): a pinned global **is only pinned if the macro fires** (test
  `__SDCC`, which is what SDCC defines, not `SDCC`); the annotation **does nothing on a `static`** (the
  staged map landed on the state's page: "the screens drew tile numbers over the player's health, looked
  fine, and the page read tile numbers"); and the annotation has to be on **both halves** of a
  declaration — "the one trap of the four that reports itself".
- **SDCC is C89**: declarations at the top of a block. The shared engine is not, so the lint's C89
  warnings are **carried, not fixed**, and "the line numbers it prints are **off by one**" (`GB:568-570`).
- **Field offsets are the compiler's, and they differ between cart and host: sm83 packs, gcc pads** —
  "they part company at the first `uint16_t` after an odd number of bytes (`map_requeued`: 221 on the
  cartridge, 222 on the host)" (`GB:553-557`). SDCC folds only `sizeof` at compile time: its `offsetof`
  does not parse in a constant expression, and an address-of is "not a constant expression" in a
  `_Static_assert` (`GB:318-321`).
- **sdasgb is not z80-as you expect**: `ld de,(addr)` is not an instruction, `ld a,(sym + 1)` is "Invalid
  Addressing Mode", an immediate needs `#20`, and a naked function has no prologue to save what it
  clobbers (`GB:562-564`).
- **stdio is ~2 KB of a 32 KB cart**, so the screens build their own text (`GB:565-566`), and **a line of
  21 columns on a 20-column screen has no room to be wrong** — "the tail is silently lost, and a state
  whose numbers grow is how a line gets there" (`GB:558-561`).
- Two hardware footguns worth knowing before you write the loop: **when the LCD is off, `LY` is frozen at
  0**, so a blind `while (LY < 144)` deadlocks (`MM:255-258`, guarded at `GBR2:22`); and the **DMG HALT
  bug** — with `IME = 0` and `(IF & IE) != 0` when `HALT` executes, the CPU skips it and **duplicates the
  byte that follows**, which is why the ISR NOPs after `HALT` (`GBR2:29-35`).
- **The d-pad is in the high nybble** (`GBR2:57-58`), and romdev's GB core exposes **`gb_vram`, not
  `video_ram`** — "a `video_ram` read here returns nothing" (`MM:61-64`).

## 4. The vblank window, measured

This is the port's real constraint, and the numbers are worth copying as a method.

- The window: **~10 scanlines (~1 100 cycles)** "and SDCC call overhead is brutal" (`GBT:91`, `MM:109-119`).
- The measured accounting (`GB:384-387`): arriving at the flush — **LY 146**; the sprite DMA — **1 line**
  (HRAM stub + the 646-cycle burst); a 20-byte map row **in asm — 7 lines**; the same row **in C — 10
  lines**, "the whole window, for 20 bytes".
- So `ROWS_PER_FLUSH` is **one row**: 2 arriving + 1 DMA + 7 copy = 10. "Two rows do not fit" (`GB:389`).
- **SDCC's C byte loop into VRAM is 5× too slow**: 228 cycles a byte against the asm loop's 42
  (`GB:395`, `GBR2:141`). `vram_copy_row_asm` is "`__naked` because a prologue would spend the window it
  is trying to fit" (`GB:483-484`).
- **DMA goes first**: `wait_vblank()` → `oam_dma_flush()` **then** a bounded batch of tile writes
  (`GBT:20`). Pushing the DMA out of vblank "tears the sprites on one FIXED scanline every frame (the
  'horizontal line a third of the way down' glitch)" (`MM:109-119`).
- VRAM writes are **honoured in HBlank (STAT mode 0) and vblank (mode 1) and discarded in modes 2 and 3**:
  "a map upload that runs out of the window is not delayed: the bytes are gone, and the PPU keeps drawing
  what was there before" (`GB:375-378`, `TRB:176-195`). The sanctioned shape is **COLLECT → FLUSH (writes
  only, bounded) → Scrub**; writing outside it means turning the LCD off, "only acceptable during
  init/load screens — mid-game it flashes white".
- The port's worst defect, in numbers (`GB:540-544`): using the runtime's `$C100` shadow as the DMA source
  was wrong, because **SDCC allocates `.bss` across that page**, so the 160-byte sprite copy ran over the
  linker's variables every frame. "Nothing about the game looked wrong and the host suite passed." The
  cost: 150 paints in 150 passes, five emulated frames per pass, and "**the screenshots were perfect**"
  (`GB:439-441`).
- The copy loop forms matter: `while (n) { *d++ = *s++; n--; }` and the indexed `dst[i] = src[i]`, with a
  16-bit counter through a generic pointer, "emit a copy that writes two bytes and skips one"
  (`GBR2:150-152`) — the unrolled `CPY256`/`CPY8`/`CPY4`/`CPY2`/`CPY1` replaced it, and it had "**blanked
  every third tile**" (`GB:496-497`).
- Frame cost, measured (`GB:416-420`): `frame({op:'timing'})` over 300 frames — **0.150 ms** min, **0.158
  ms** mean, 0.155 ms p50, 0.168 ms p95, 0.203 ms p99, **0.449 ms** max, out of a 16.7 ms frame, with
  `contention.exclusive: true` and `noisy: false`; `gpuMs.available: false`, "this gb core renders on the
  CPU". A whole screen paints in eighteen frames, 300 ms (`GB:411-412`).
- Idle work, measured (`GB:430-437`): over 400 idle frames, `idle_frames` grew by 401, `paints` did not
  move, `map_flush_bytes` was **0**, and the DMA register kept reading `$D0`.
- The vblank wait: a busy-poll "spins through many WASM-time iterations per emulated LY tick, dropping the
  game loop to ~1/30 of intended speed"; the IRQ form (`IF_REG = 0; IE_REG = IE_VBLANK; __asm__("ei")`)
  makes the wait a `HALT` (`GBR2:10-19`).
- A budget that stops fitting **livelocks**: "measured: 400 dropped and 800 re-queued frames in a
  400-frame idle stretch, the frame painting, losing the bytes, painting again" (`GB:403-407`).

## 5. Art pipeline

```sh
./gb/tools/gb.sh art            # python3 gb/tools/make_art.py, then gb/tools/check_art.py
python3 gb/tools/check_art.py   # the gate alone  ->  ART OK
```

- Why a gate at all, from the script's own comment: "**a tile number that points at the wrong bitmap is
  silent on this platform**, so the check is the only thing that sees it" (`GBS:63-64`, `GBT:76-78`).
- Scoundrel's numbers, as a shape: `ART OK` — **256 tiles, 4 096 bytes**, 2bpp round trip, **every sprite
  tile below 128**, every literal in `gb/src` drawable (`GBT:249`); **140/256 tiles with ink** (up from 114) (`GBT:449`, `GB:181`).
- The census is worth keeping as a doc habit (`GB:168-184`): icons are 26 of the 256 tiles, 100-144 ink
  cells each with all four suits distinct; the centre icons live at BG tiles 20..43 "so they cost no glyph
  slot, and the cursor at 12..15 stays the only tile a sprite draws"; **116 of 256 tiles are free**.
- The picture gate, not a pixel count (`GBR:214-217`, `GBS:97-101`): `node gb/tools/screen_text.mjs`
  matches **every 8×8 cell of a frame against `assets/art.h`** and prints the screen as 18 rows of 20
  characters. Measured: title `SEED 12345`; room faces `3S`, `KC`, `6S`, `9H`; end `SCORE -186`,
  `SEED 4055629249`; **0 unmatched cells**. "This is the gate that sees a missing glyph, a number off the
  edge and a screen that kept the previous screen's rows: **`verified:true` is true of all three**."
- A screen state to watch: "**a screen that never repaints keeps whatever the screen before it left.**
  Every one of these is `verified:true` and a perfect staged map" (`GB:516-523`). And the LCDC bits and
  the writes have to name the **same** addresses — "a mismatch is a screen drawn into memory the PPU never
  reads" (`GB:545-547`).

## 6. Gates (this port's row)

"Five gates, each proving something the others cannot. Four run on the host with no Game Boy toolchain…
and the last runs the real ROM on an emulator" (`GB:211`).

| Gate                | Command                                 | Measured (Scoundrel, 2026-12-10)                                                                                                                          |
| ------------------- | --------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------- |
| rules               | `make -C gb/test test`                  | `test/test_rules.c` **153 580** checks (`GB:227`)                                                                                                         |
| UI                  | same                                    | `test/test_ui.c` **629** checks (`GB:228`)                                                                                                                |
| shared scenarios    | same                                    | `test/fixtures.c` **878**, checksum-pinned: "the oracle: the rules move to it, never the other way" (`GB:229`)                                            |
| layout asserts      | `../common/src/game/scoundrel_abi.h`    | **27 asserts** compiled by this port (`GB:230`)                                                                                                           |
| engine-sync ban     | `test/Makefile sync-test`               | **9 files, 817 lines** (`GB:231`), digest `848312bf…`                                                                                                     |
| mutant list         | `./gb/tools/gb.sh mutation`             | **159 mutants, 159 killed** (`GB:232`)                                                                                                                    |
| the seed probe      | `./gb/tools/gb.sh seed-probe`           | `cc -std=c99 -Wall -Wextra -Werror -O1` (`GBS:70`), the formula `frame * 2654435761 + 12345` (`GB:453-455`)                                               |
| the emulator gate   | romdev: manifest build, then the record | **20 checks** in the record — see the drift note below                                                                                                    |
| the picture         | `node gb/tools/screen_text.mjs`         | every 8×8 cell matched; 0 unmatched cells (`GB:234`)                                                                                                      |
| the disassembly     | `disasm` on the built ROM               | **112 functions, 10 179 bytes**, extent `$0038..$5B90`, largest 925 B at `$4676`, median complexity 2 — "no symbol table from the WASM build" (`GBT:254`) |
| the TypeScript side | `npm run check`                         | typecheck, lint, Prettier, Vitest                                                                                                                         |

- The mutation list **is the SNES port's, deliberately**: "one rules module, one list of wrong rules, two
  cartridges" (`GB:237-239`). `make mutation` (`GBM:10`); `MUTATE_GATE` names one layer "when the point is
  to find out which layer sees what" (`GBM:82-83`); it is not a container command, because the gate
  compiles the host suites with the host compiler (`GBS:81-84`).
- Two of the 159 were genuine blind spots at first — the register's taps and the shuffle's effect — "so
  the suite gained the register's exact first values and the deck a named seed deals, in both ports"
  (`GBT:57-59`).
- The seed gate's teeth, measured by reversing the fix: "**2 of 629 checks failed**",
  `line_has(9u, "SEED 60000")` and `line_has(9u, "SEED 4294967295")`, "and the build fails outright
  (`-Werror=unused-function`) when both sites go back, which is its own guard" (`GBT:606-609`).
- **The count drift, verbatim, in one repo**: `GB:21` says the emulator gate is **19 checks**, `GB:235`
  says **19**, `GB:206` says **18** "and three host suites", `GB:258` says **twenty** — and the record
  contains exactly **20** check objects (`GBR:142-256`). Derive the count from the array, and say so in the
  prose.
- The suite count's own history is a good doc habit: "624 checks, up from 539" (`GB:155`), then "**629
  checks, up from 624**" (`GB:117`) from pinning the seed digits and asserting a signed `SCORE -` next to
  a seed line with **no** `-`.
- The honest gap: "this port has no probe **decoder** script, so the probe's published offsets are recorded
  here and gated nowhere; `gamegear/tools/gg_probe.mjs` is the model" (`GB:230`).

## 7. The seed formatter, and the frame protocol

- The bug, in the docs' words: "`shown_seed` was a `uint16_t` and went through the screens' signed
  formatter, so a run dealt from **4 055 629 249** — the engine's `uint32_t` — said **`SEED -575`**", and
  "its suite's check was `line_has(9u, "SEED")` — **the label, which `-575` satisfies**" (`GB:107-111`).
- The fix: `shown_seed`, `seed_shown` and `screen_show`'s parameter become `uint32_t`, and **`sb_uint`**
  prints it — "the seed has no sign, so it gets the formatter that has no sign"; `sb_num` keeps the `-`
  where a number is a quantity (score, health, damage) (`GB:113-115`).
- The A/B, one script, two carts: before, `28a695bb…` → `SCORE -186` and **`SEED -575`**; after,
  `bd0f4c7b…` → `SCORE -186` and **`SEED 4055629249`** (`GB:121-124`).
- The method that makes it trustworthy: "the **pre-fix cart reproduces byte for byte** — the same manifest
  pointed at a **worktree of the commit before the fix** links and patches to `28a695bb…` — so the new hash
  is the fix and not the toolchain" (`GB:133-135`, `GBR:151`: "worktree at `71322c6` → `28a695bb`…, branch
  head → `bd0f4c7b`…", re-measured 2026-12-09).
- What the two carts agreed on: "three presses, health 17, 4, 0, room 3, 2, 1, engaged 1, 2, 3, `status` 2,
  `state_score` 65 350, deck_sum 4 493, room_sum 7, the killer `6S`, `verified:true` and the decoded panel
  with 0 unmatched cells — **and the score's sign was always right**" (`GB:126-128`).
- **The 32 768 rule**: "under 32 768 the two carts agree (`seed_of(0)` is 12 345, which is why the title
  never looked wrong), which is why the gate is the pair and not a screenshot" (`GB:129-131`).
- The protocol, verbatim (`GBR:221`): "step until the probe's `frames` reaches **7**, press START (12
  frames held, 12 released), tap A (12/12) until `status` moves, settle 200 frames, screenshot, decode with
  `tools/screen_text.mjs`". The deal is at **frame 8**: `seed_of(8)` is **4 055 629 249**, whose low 16 bits
  are **64 961** — the number the probe page publishes, **because its entries are 16-bit** (`GBR:223`);
  `create_game` burns one round of the LCG, so `seed_of(8)` is the seed to assert (`AGENTS.md`).
- Presses are edges and **the emulator takes 7 to 10 frames to deliver one**: a scripted run holds each
  press for 10 frames, "and a schedule that holds 3 measures a game that answers nothing" (`GB:457-458`).
- The probe, "because an address in a comment is a claim" (`GB:315`), publishes: state **75** bytes,
  `game_status_t` **1**, `sizeof(void *)` **2**, `probe_size` **313**, state offsets
  `0 1 2 15 16 20 21 65 66 67 69 70 71 74`, `probe` at `$D100`, `screen_map_tiles` at `$D300`,
  `staged_oam` at `$D000`, `game` at `$D800`, the calling-convention page at `$DC00`, the DMA register
  `$D0` — and "**the prose in `gb_layout.h` had claimed a 76-byte state and a 2-byte enum before the probe
  answered**" (`GB:327-331`).
- The offset table's own trap (`GB:333-340`): `off_probe[31]` sits at a fixed byte (offset 2, right after
  `magic`) **because sm83 packs and the host compiler pads**, and "the entries are 16-bit because the page
  passed 255 bytes: **an 8-bit table answered `11` for the offset 267**, so every field after it was read
  256 bytes away".
- The WRAM map, as a published layout (`GB:271-287`): `$C000-$C9FF` linker data (measured `$C171`..~`$C9FF`),
  `$C100-$C19F` `shadow_oam`, `$D000-$D09F` `staged_oam` ("the DMA register reads `$D0`"),
  `$D100-$D2FF` probe (512 B reserved, 313 of them the struct), `$D300-$D6FF` staged map, `$D800-$D84A`
  state, `$DC00-$DC0A` calltest, `$DFE0-$DFFF` stack ("SP reads `$DFE7` at a breakpoint").

## 8. The cartridge record, and the emulator traps

- `GBR:138`: `const checks = [...]` — **20 entries**, each `{ name, how, expect }`, and "every number in it
  was read off that cartridge" (`GBR:126`). Most of them read the **layout probe** at `$D100`: "it exists
  because the addresses in a comment are a claim" (`GBR:131-137`).
- The reads, as specified: `memory({op:'read', region:'system_ram', offset:0x1100, length:512})` for the
  probe (`GBR:155`), and the state at `offset:0x1800, length:96` (`GBR:167`).
- **`inline: true`, always.** "A 512-byte `system_ram` read that returns a path instead of bytes parses as
  all zeros, and all zeros reads as 'the cartridge **wedged**'. It does not." (`AGENTS.md`).
- **Do not put a probe inside a timing loop, and do not mix `cpu({op:'read'})` into a measurement loop: on
  2026-12-09 it froze the Game Boy core** (`AGENTS.md`).
- Why a cart run cannot be replayed on the host: "the seed on the cartridge is derived from the frame the
  START press lands on… the host suite re-deals from `seed_of(0)`… ten frames later the same script deals a
  five-press run" (`GBR:296`). And wedge detection, in numbers: "a ROM that stops answering its input
  stops its counter" (`GBR:241`).
- Four dated values, one gate (`GBT:251-252`): `patch_title.mjs --check` prints `SCOUNDREL` at `$0134`,
  logo true, `$0143 0x00`, `$0147 0x00`, `$0148 0x00`, `$0149 0x00`, licensee `0x33`, header checksum
  `0x04`, global `0x69b2`; the cart is 32 768 bytes, the link is deterministic (`f91f969f…` from two output
  paths), the patched ROM `de0268cd…`.

## 9. Known-bad, omissions, and the tool-shape traps

- Deliberate omissions, stated as omissions: CGB colour, battery-backed save, music and SFX beyond four
  short blips, an MBC (>32 KB), hardware sprites for the cards (`GB:24`, `GB:572-576`).
- Known-bad, named rather than hidden: "a seed prints as a signed number… cosmetic, and named rather than
  hidden" (`GBT:537-541`, closed 2026-12-09); **no symbol table** — `includeSymbols:true` returns the
  ASxxxx map as text (201 entries) "and its 'defined in module' column is not reliable; no check names a
  routine" (`GBT:542-545`).
- **A published field with a one-byte defect**: `GS->player.attached_count` reads a byte **above** the
  offset the same compiler publishes for that member, so "the numbers the emulator gate trusts are the
  offset ones" (`GBT:546-551`). Publish the defect, and say which spelling the gate trusts.
- **Two tool shapes read as defects** (`GBT:552-556`): a screenshot taken with `scale` above 1 decodes as
  nothing — "`scale: 3` makes every cell fail, 250 'no tile matches' on the same frame that decodes clean
  at scale 1. It is the tool's contract, not the PPU's" (`GB:196-202`); and a decoded cell "names the
  nearest tile, not the map byte: measured, a cell names tile 25 where the map says tile 39".
- **The core's readback has shapes the gate is written around** (`GBT:557-563`): a map-page read taken
  mid-stream shows the rows on their way (17 to 77 cells); an input edge takes the core 7 to 10 frames;
  and `frame({op:'verify'})` counts pixels, "so it is true of a screen with holes in it, a number off the
  edge, and a sprite from another screen on top".
- The anti-pattern, stated plainly, worth keeping in every port's doc: "**an earlier draft of this doc
  lowered the bound to 0.00005 to make the run pass; that measured a screen nobody was pressing buttons
  on**" (`GB:472-473`).
