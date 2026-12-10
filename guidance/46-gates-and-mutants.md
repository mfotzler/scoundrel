# 46. Gates and mutants

Answers: **which gate proves which change, what each layer of the stack buys, and how to prove a gate can
fail.**

## 1. The gate table (fill it in on day 1)

| Change                                               | The gate that proves it                                                                                                         |
| ---------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------- |
| anything in the repo                                 | `npm run check` (typecheck, ESLint, Prettier, unit tests)                                                                       |
| the TypeScript rules                                 | `npm run mutation`                                                                                                              |
| the shared C engine                                  | **every** port's `test` — the engine is compiled by each of them                                                                |
| a port's sources                                     | that port's `test`, `mutation`, `fmt-check` where it has one, and **a real cart**: the manifest build, then the panel on screen |
| a layout in the shared engine                        | **all** the ABI probes, in the same commit as the layout                                                                        |
| art                                                  | the port's `art` gate (regenerate, then the byte-level checker), then `sprites` / `tiles` on the running cart                   |
| a rule about the engine being shared                 | the engine-sync guard, run by every port's `test`                                                                               |
| a pad table, a key binding, the on-screen hint       | the pad gate, against real carts ([`51-pad.md`](51-pad.md))                                                                     |
| cartridge bytes, the cart manifest, the page's host  | the cart gate: bytes against the pin, **and the page's own host drawing the reference core's pinned frame**                     |
| the cart against the reference core                  | `frame({op:'verifyRecompile', auto:true})` — pixels, regions, audio, must-fail controls                                         |
| anything that changes what the screen does over time | `frame({op:'flash'})`; `frame({op:'verify'})` for "is it rendering"                                                             |
| the whole gate stack, on a mutant list               | the port's `mutation` target, driven by the shared mutant file                                                                  |

Rules about the table:

- **CI runs these commands, not a bespoke script.** A gate CI invents is a gate nobody runs locally.
- A gate has to run on a machine with **no host compiler** (the container fallback,
  [`30-snes.md`](30-snes.md) §2) and on one with everything.
- One gate may be a **known-bad with a measured number** (a rolling container image's formatter: 4 055
  diagnostics over 17 files, exit 2, `snes/README.md:833-842`). Record it in the port README with its count
  and its version, and do not "fix" it by reformatting the tree — the reformat moves every ROM.

## 2. Mutation testing, and what the layers buy

You own the mutant list, because nothing generates 65816/sm83/z80 mutants. The mechanics that make it a
gate rather than a script are in [`20-shared-engine.md`](20-shared-engine.md) §7: literal find/replace,
five fields per entry, **refuses a mutant whose source text has moved**, **refuses an entry that edits both
sites when it names one**, the source tree digested before and after, per-layer attribution runs, and
uncloseable donor mutants kept **off** the list with the reason in the footer.

The number to report is not "all killed" — it is **how many are killed by exactly one layer**. Scoundrel:
159 mutants, 159 killed, **29 killed by exactly one layer**, with per-layer tallies 155/25, 109/2, 74/2
(rules / scenarios / UI; `SNES_TASKS.md:147-148`, `snes/README.md:79-88`). That is the proof the three
layers are not one layer written three times.

Two kinds of entry worth having from day one:

- a **bound the rules cannot reach** (Scoundrel: `MAX_ATTACHED` beyond what the rules can produce, "since an
  attach the cap drops would be silent", `SNES_TASKS.md:80-81`);
- a mutant for every **guard** you add (a floor assertion, a settle-frame count, a motion bound), so the
  guard cannot rot.

## 3. Teeth: proving a gate can fail

Do it for every new gate, and record the failure you saw. Scoundrel's, as a pattern library:

| Gate                         | Reversal                                                              | Measured failure                                                                                                                                                                                                                   |
| ---------------------------- | --------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| the pad gate                 | swap two key **promises**, bits untouched                             | 2 named problems, e.g. `snes z (1 << 1) promises "avoids" … health 17` — and **the old pixel-diff gate could not see the swap at all** (`SNES_TASKS.md:500-502`)                                                                   |
| the pad gate's bit table     | swap the SNES face bits in `src/ui/emulator/pads.ts`                  | `tests/emulator-pads.test.ts` fails, 1 of 24 (`SNES_TASKS.md:503-504`)                                                                                                                                                             |
| the pad gate's bounds        | one byte of a lie about the SNES weapon bit (13 684 → 13 683)         | exits 1, naming `snes y` (`SNES_TASKS.md:504-505`)                                                                                                                                                                                 |
| the pad gate's START frame   | `START_AT.snes` 7 → 12                                                | exits 1 with 8 problems; **7 → 8 passes**, because a control run holds START too and a table of differences cancels a shift both runs share — so the gate pins that count to a few frames and no further (`SNES_TASKS.md:505-506`) |
| the seed formatter gate      | put the old formatter back                                            | **2 of 629 checks fail** (`line_has(9u, "SEED 60000")`, `line_has(9u, "SEED 4294967295")`) (`AGENTS.md`)                                                                                                                           |
| the tile-format gate         | run it against the old nibble-encoded bytes                           | **31 checks fail** (`GAMEGEAR_TASKS.md:438-440`)                                                                                                                                                                                   |
| the art gate                 | run it against the pre-fix bytes                                      | the bytes-equal-the-generator check, the 96 glyph shapes, the silhouettes, the faces, the frame pieces, the wall, the slot, the ring (`gamegear/README.md:426`)                                                                    |
| the header gate              | run `--check` on the unpatched link                                   | fails on the marker: the link leaves `0xb4 0x24`, so the field reads `0x24b4` (`gamegear/README.md:245-247`)                                                                                                                       |
| the ABI gate                 | break one published offset                                            | the gate goes red (the probe's own claim lines, e.g. `defect: engaged: header 72, cartridge 71`, `GAMEGEAR_TASKS.md:182-185`)                                                                                                      |
| choosing a header's spelling | make a false layout claim **compile**                                 | it does not — that is how the form was chosen (`AGENTS.md`, "A gate needs teeth")                                                                                                                                                  |
| the flash check              | its own control: an 8 Hz full-screen strobe laid over the same frames | **must fail**; if the control passes, the verdict says the check proves nothing (romdev's `frame({op:'flash'})` contract)                                                                                                          |
| the mutant list              | a rule with no test behind it                                         | a surviving mutant, and the list names the rule it was meant to catch                                                                                                                                                              |

Three rules to keep:

- **Fix the cause, not the symptom.** A suite made tolerant of a bug is a symptom fix; Scoundrel rejected
  that twice, and the pad gate's first version was a 96-frame pixel diff that tolerated the worst bug in the
  project (`SNES_TASKS.md:468-474`).
- **A gate that agrees with itself is not a gate.** Encoder, decoder and checker built on one assumption
  scored 360/360 on bytes that drew garbage: the "full score" was **guaranteed for any bytes**
  ([`32-game-gear.md`](32-game-gear.md) §4).
- **A true gate can still miss the cause.** Scoundrel's Phase 13 file-name checklist was true and was not
  the explanation (`GAMEGEAR_TASKS.md:417`). When a green gate disagrees with the artifact, trust the
  artifact and go looking.

## 4. The third-party principle

Every picture claim needs a third party that is not the bytes the device is reading
(`gamegear/README.md:205-208`). In practice, in ascending cost:

1. **the generator**: the checker decodes the ROM bytes and compares to the canvas the generator drew;
2. **the emulator**: score the format against a real screenshot through the CRAM the core holds
   (`tools/gg_tile_format.mjs`: one layout 360/360 cells, the other four 151/360);
3. **a diagnostic cart**: 16 tiles, one per palette index — a smooth ramp on a core that reads the planes
   correctly, stripes on one that does not (`gamegear/README.md:551`);
4. **the reference core**: `frame({op:'verifyRecompile', auto:true})`, pixels, regions, audio, must-fail
   controls in one call;
5. **a human**: a report from a player beat a table of 36 measured bit runs
   ([`51-pad.md`](51-pad.md) §3).

A decode that is a string match on the picture "was true of a screen no human could read"
(`GAMEGEAR_TASKS.md:451-452`). A floor assertion is a guard, not a measurement: the flash check's own
`minMotion` default (0.0005) exceeded that run's measured motion (0.00030), so the run failed the check's
own guard; the bound went to 0.0002, with the control failing as it must (`GAMEGEAR_TASKS.md:453-459`).

## 5. Counts are measurements, and they drift

Every count in a gate table gets a date, the command, and the artifact it measured. Scoundrel's 2026-12-10
counts, from the logs of `./gb/tools/gb.sh test`, `./gamegear/tools/gg.sh test`, `./snes/tools/snes.sh
test`: rules `153 580` checks and shared scenarios `878`, on all three ports; UI 629 (Game Boy), 3 221
(Game Gear), 65 112 (SNES); `npm run check` 187–244 Vitest tests depending on the tree. **Your numbers are
yours**: run the suites, record the counts, and never copy these.

Drift Scoundrel found in its own docs, so you know what to look for:

- the same gate counted **18, 19 and 20** in one file, with 20 entries in the record;
- a sync gate at **8 files** in a dated entry and **9 files** after a migration;
- a rules count at **153 559** in two phase entries against **153 580** in the README;
- a claim with **no dated measurement anywhere** (the 48 KB / 512-byte story) surviving as prose;
- a mutant baseline copied forward: 159 passes became 65 passes and a spurious failure
  (`snes/tools/mutants.tsv`, 2026-12-08).

The fix for all five is the same: the number is printed by the gate that measures it, and prose quotes the
record file rather than a memory.
