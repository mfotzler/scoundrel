# 40. The cartridge of record

Answers: **how a ROM gets built, hashed, and turned into a claim; what the record file looks like; and how
to build an A/B that is worth the word.**

## 1. The cartridge is an output, so it is not evidence

No cartridge is in git: `<port>/game.gb`, `snes/game.sfc`, `gamegear/game.gg` are build outputs, built
fresh from source. Consequences:

- **`git diff` on a cartridge proves nothing.** An "unchanged vs HEAD" claim about a gitignored path is
  vacuous.
- The claim is `sha256sum` **against the hash in the port's record file**, from a build of _this_ tree, and
  the build is the manifest your build command prints plus the port's header step.
- If a historical cart was once tracked, it is recoverable: `git cat-file blob <rev>:<port>/game.<ext>`.
  Scoundrel's Game Gear cart was tracked until 2026-12-09, and untracking was proved lossless first: the
  working file and the blob hashed to the same `1af2676e08ea9b13…`, 32 768 B (`GAMEGEAR_TASKS.md:650-652`).

## 2. The build, and the header step

A handheld cartridge is not comparable until the **header step** has run. Make it part of the build, and
make the checker fail the unpatched link — Scoundrel's Game Gear `--check` fails on the marker, which is
what proves the step is not decoration (`gamegear/README.md:504`).

```sh
./gb/tools/gb.sh rom           # prints the manifest the build takes, then the record
node gb/tools/patch_title.mjs  # no path argument: patches gb/game.gb in place
node gamegear/tools/gg_header.mjs <rom>   # writes the checksum and pads
./snes/tools/snes.sh rom       # container build; the banner prints the SDK reason + hashes
```

The manifest build (romdev) is
`build({output:'rom', platform, sourceDir, manifestPath, outputPath, postBuild:{command, args}})`, and
`./<port>/tools/*.sh rom` prints the manifest it takes. The linked ROM lands at `outputPath`: **copy it
onto the tree's path** before running a patcher that only knows the tree's path.

Every ROM build prints, in this order: the SDK path **with the reason it was chosen**, the compiler
binary's `sha256sum`, the tool's own ISA/property claim (an x86-64 baseline claim is a machine
requirement, [`30-snes.md`](30-snes.md) §2), `ls -l` of the ROM, and its `sha256sum`. A build that does not
print its identity cannot be audited later.

## 3. Record the trio, and check the length in code

Beside the hash, record:

- the **byte length**;
- the **header checksum** — and for a Sega image, every sum window with its value: Scoundrel prints
  `$0000..$7FF0` `0x2508`, whole image `0x2763`, sprite table `0x90e9`, second bank `0x85a3`, first bank
  `0xa1c0` (`gamegear/README.md:245-247`);
- the **date and the command** that produced it;
- the **linked** hash _and_ the **post-header** hash, plus the fact that the gate's own header step
  reproduces the second one (`gamegear/README.md:9`, `GAMEGEAR_TASKS.md:167,676-681`).

**Check the length in code, not in prose.** Scoundrel's header tool refuses anything that is not 32 768 B,
once before the fill and once before the pad (`gg_header.mjs:134-135,171-176`), because the cart was once
a 48 KB ROM carrying a 512-byte claim in its manifest for most of its life. That story is undated
(`AGENTS.md`), which is itself the lesson: **a claim with no measurement attached is a rumour**.

## 4. A hash for a change must be a hash of a build of _that_ tree

When the claim is "X moved by this commit", rebuild the baseline in a `git worktree` at the baseline commit
and compare the two hashes (`AGENTS.md`, "Cartridges"). That is how Scoundrel made the Game Boy seed A/B
trustworthy: worktree at the pre-fix commit → `28a695bb…`; branch head → `bd0f4c7b…`; and the **unpatched
link** of the fixed tree → `9844a555…`, so the record can say the new hash is the fix and not the toolchain
(`gb/tools/gb_rom.mjs:151`).

Two more claims of that shape, worth copying:

- **behaviour-neutrality of a header step**: 132 frames, four memory pages byte-identical, and the two
  screenshots hashed to the same file (`gamegear/README.md:252-255`);
- **determinism of the toolchain**: the same hash from two builds, from two paths
  (`gb/tools/gb_rom.mjs:151`) — which is what licenses CI to treat the hash as a pin.

And the negative rule from `AGENTS.md`: **prove a "nothing changed" claim by hash, not by a passing test** —
a suite passes happily on a ROM that does not contain the fix.

## 5. The record file

One per port: `<port>/tools/<port>_record.mjs`; start from [`templates/port-record.mjs`](templates/port-record.mjs).
The shape that works (Scoundrel's `gb/tools/gb_rom.mjs`, `gamegear/tools/gg_rom.mjs`):

1. a header comment saying **the record is the claim**, and naming the hash every number below comes from;
2. the **build manifest** it is claiming — sources, start address, the post-build header step, the checks —
   printed, so a human and an agent run the same thing;
3. an array of **checks**, each carrying: `name`, the claim, `how` (the exact tool call that reads it, e.g.
   `memory({op:'read', region:'system_ram', offset:0x1100, length:512})`), the **measured value**, the
   **date**, and the not-measured list;
4. a summary that prints the counts and exits non-zero on any problem.

Read it, and update it **in the same commit as the measurement**. It is not a standalone gate — the port's
`test` and `rom` commands run it. And **the count of checks is a fact you keep honest**: Scoundrel has one
gate described as 18, 19 and "twenty" checks in one file, with 20 entries in the record
(`gb/README.md:21,206,235,258`). Derive the count from the array.

One trap specific to record files that print a manifest: **a stale manifest names sources that no longer
exist** (Scoundrel's named `gamegear/src/game/*.c` after the engine moved, on 2026-12-09, `gg.sh:82-84`),
and a build from that stale manifest "would have reproduced the recorded hash and proved nothing — **a gate
that cannot pass a bug cannot catch one**" (`GAMEGEAR_TASKS.md:688-690`). A stale manifest is a gate that
silently tests the past.

## 6. Emulator protocol: reading a running cart

- `memory({..., inline: true})`, always, for small reads. A 512-byte `system_ram` read that returns a
  **path** instead of bytes parses as all zeros, and all zeros reads as "the cartridge wedged". It does not
  (`AGENTS.md`, "Emulator protocol").
- Decode bytes at the width the field has: `s16` for a health/score field, not `u8`. Scores that print
  negative arrive as two's complement — Scoundrel read `score` 65 530 as the bits of −6, and the pre-fix
  cart's 65 350 as −186 (`gamegear/README.md:368`, `GAMEGEAR_TASKS.md:563`).
- **Every field the emulator reads is read through the probe's own entry**, because z80 packs a struct the
  host compiler pads, and a table written in prose is stale the day a field is added
  (`gamegear/README.md:371-374`). The sharper version of the same lesson: an 8-bit offset table answered
  `11` for offset 267 on the Game Boy (`gb/README.md:230`).
- **Do not put a probe inside a timing loop, and do not mix `cpu({op:'read'})` into a measurement loop**:
  measured 2026-12-09, it froze the Game Boy core (`AGENTS.md`).
- Input is port 0: `input({op:'press', button:'start', port:0, frames:2})`, and **the frame you press on**
  is a measured property per port ([`51-pad.md`](51-pad.md) §4).
- `frame({op:'verify'})` answers "is it rendering" without vision; `frame({op:'flash'})` is the gate for
  anything that changes what the screen does over time; `frame({op:'screenshot'})` takes `crop` and `scale`
  so a HUD strip costs a fraction of the tokens.
- Settle frames: a streamed frame is not a VDP frame, and the gate settles 60 frames first
  ([`32-game-gear.md`](32-game-gear.md) §5).
- If a human is watching, `playtest({op:'open'})` after the first green build.

## 7. Making a pixel A/B honest

A "these two carts agree" claim must state the allowed difference, the bound, and the compared area, all
measured. The Scoundrel worked example (2026-12-09, `gb/README.md:150-155`):

- the mechanism named: the Game Boy draws its cursor with **four hardware sprites**, so two carts at the
  same inputs may differ inside the cursor's box;
- the bound measured: a forced 8-pixel cursor shift moves at most **256 pixels** of a 48×48 box's
  **2 304**;
- the compared area stated: the seed A/B read a **32×18 tile window**, and the map check compared **12 of
  its columns**, so it is **216 cells, not 576**.

And the printing rule that goes with it: a number on a panel has to be printable at the width you gave it,
and an A/B needs a value that exercises both branches. Scoundrel's seed formatter prints values
≥ 32 768 unsigned and below that signed, so **one screenshot at a small seed proves nothing** — the A/B
needs a seed above 32 768 and two cartridges (`AGENTS.md`, "Emulator protocol").
