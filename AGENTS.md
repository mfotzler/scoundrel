# Instructions for agents working in this repo

Everything here is a rule, not a suggestion. Each one has a reason, and the reason is the part to
remember when the rule and the situation do not line up: ask, then follow the reason.

## Rule 0 - `main` is the user's branch

Never move `main`. Not in the working copy, not in `origin`. That means all of:

- `git push origin main`, `git push origin HEAD:main`, `git push . HEAD:main`
- a **bare** `git push` while `HEAD` is `main` (it pushes `main`)
- `git merge`, `git rebase`, `git reset`, `git checkout` + commit, or any cherry-pick whose effect is
  that `main` advances
- `git push --force` to `main`, and `git push origin --delete main`
- the same through a worktree, a script, a git GUI, or a tool that shells out to git

The user has to say, in the session, that they want `main` moved - "merge it", "push it" - and the
instruction covers that one operation. It does not carry forward. A task that needs `main` moved
ends with the work committed on a branch and a sentence telling the user what to run.

**Ask, do not infer.** There is no inference that produces this permission: not "the branch is
fast-forwardable", not "the user approved the plan", not "you asked and they said ok" from an earlier
round. If you are not sure whether a command moves `main`, it does not run: say what you want to run
and stop.

When `main` is moved on instruction, say what moved and to which commit, and check the branch hashes
afterwards: a remote branch is a floating ref, and a branch you pruned at the user's request can
move under you (`snes` did, on 2026-12-09, while `main` was being fast-forwarded into it).

## Day to day in git

- Branch per piece of work (`gb-seed-print`, `abi-header`), one subject per branch.
- One fix per commit, and its ROM moves: a fix that changes cartridge bytes goes in its own commit,
  so `sha256sum` per commit is a per-fix claim.
- Commit subject grammar: `<area>: <the claim, in lower case>`, `area` being `common`, `gb`,
  `gamegear`, `snes`, `docs`, `research`, `src`. Body says what was measured, in the tense of a
  measurement: "prints `SEED -575`, not `SEED 4055629249`", not "fixes the seed".
- Push the branch, never the result of a merge into `main`: `git push -u origin <branch>`.
- A change to a document that records a measurement is part of the commit that made the measurement,
  not a later commit.

## Nothing is installed on the host

No compiler, assembler, linker, emulator or SDK is installed, and no `apt`/`brew`/`npm i -g`
toolchain, no `node-gyp`, no download-and-build. Cartridges are built and run by **romdev**'s bundled
WASM toolchains and cores (`build`, `loadMedia`, `frame`, `memory`, `sprites`, `tiles`).

The sanctioned exception is this repo's own container: `snes/tools/Containerfile` is a toolchain
image (`./snes/tools/snes.sh toolchain`, built once, `podman`/`docker`), and it also runs the
handheld host suites on a host with no `cc` (`./gb/tools/gb.sh test`, `./gamegear/tools/gg.sh test`).
A container image built from a file in the repo is not a host install. Content tools (ImageMagick,
a text editor) are fine.

If a build you are running starts installing a toolchain, that is a defect: stop, and record it
(`romdev` `feedback({op:'record'})` if it is romdev's).

## The gates, and what each one proves

Run the gate the change touches. "It builds" is not a gate.

| Change                                                 | Gate                                                                                                                                                                                                                 |
| ------------------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| anything in the repo                                   | `npm run check` (typecheck, ESLint, Prettier, Vitest)                                                                                                                                                                |
| the TypeScript rules (`src/game`)                      | `npm run mutation` (Stryker, `src/game/**/*.ts`)                                                                                                                                                                     |
| the shared C engine (`common/src/game`, `common/test`) | `./gb/tools/gb.sh test` **and** `./gamegear/tools/gg.sh test` **and** `./snes/tools/snes.sh test`                                                                                                                    |
| a Game Boy source                                      | `./gb/tools/gb.sh test`, `./gb/tools/gb.sh mutation`, a real cart: the romdev manifest build, then the panel on screen                                                                                               |
| a Game Gear source                                     | `./gamegear/tools/gg.sh test`, `./gamegear/tools/gg.sh mutation`, a real cart: the manifest build, `gg.sh shot`                                                                                                      |
| a SNES source                                          | `./snes/tools/snes.sh test`, `./snes/tools/snes.sh fmt-check`, `./snes/tools/snes.sh mutation`, `./snes/tools/snes.sh rom`, then `luna`/romdev                                                                       |
| a layout in `common/src/game`                          | the three ABI gates: `snes/tools/abi_probe.sh`, `node gamegear/tools/gg_probe.mjs`, `make -C snes/test manifest-test`                                                                                                |
| art                                                    | `./gb/tools/gb.sh art` and `./gamegear/tools/gg.sh art` (regenerate, then the byte-level checker); the SNES checker runs inside `./snes/tools/snes.sh test`, and all three get `sprites`/`tiles` on the running cart |
| a rule about the engine being shared                   | `python3 common/tools/engine_sync.py`, run by every port's `test`                                                                                                                                                    |

Suites print their own counts. The counts as of 2026-12-09: rules `153 580` checks and the shared
scenarios `878`, on all three ports; the UI suites 65 112 (SNES), 3 221 (Game Gear), 629 (Game Boy);
`npm run check` 187 Vitest tests in 23 files. Current values live in each port's record file (see
"Where the truth lives") - quote those, do not quote this file, if a number has to be current.

## A gate needs teeth

A gate that cannot fail is a comment with an exit code.

- The mutation gate is the standard: every wrong rule in `snes/tools/mutants.tsv` (159 of them) has
  to fail the port's gate suites - `make -C gb/test gate`, `make -C gamegear/test gate`,
  `make -C snes/test test`, driven by `make -C <port>/test mutation` and
  `./snes/tools/snes.sh mutation`. A new rule needs a mutant that names it, and a new test needs a
  mutant that only it kills.
- When you add a gate for a fix, prove it by reversing the fix and running the gate. The Game Boy
  seed gate reports 2 of 629 checks failing against the old formatter; the ABI header's first
  spelling was chosen by making a false claim compile.
- Prove a "nothing changed" claim by hash, not by a passing test: a suite passes on a ROM that does
  not contain the fix.
- Fix the cause, not the symptom. A suite made tolerant of a bug is a symptom fix, and this repo has
  rejected that twice.

## Numbers in this repo are measurements

- Write a number with the date it was measured, the command that measured it, and the artifact it
  measured (a cart's `sha256`, a manifest's key count).
- Never copy a number from an older entry as the baseline for a new one. `snes/tools/mutants.tsv`
  says so on its own headstone: copying the 2026-12-05 baseline to 2026-12-08 turned 159 passes into
  65 passes and a spurious failure.
- State what you did **not** measure, in the sentence next to what you did.
- A claim that two cartridges agree has to say what is allowed to differ, and by how much, with the
  bound measured. The Game Boy draws its cursor with four hardware sprites, so two carts at the same
  inputs may differ inside the cursor's box: measured 2026-12-09, a forced 8-pixel cursor shift moves
  at most 256 pixels of a 48x48 box's 2 304. Say what was compared, and how much of it: the seed A/B
  read a 32x18 tile window, and the map check compared 12 of its columns, so it is 216 cells, not 576.
- A test whose assertion is a floor is not a measurement. Ask what the number is, then record it:
  `gb/tools/gb_rom.mjs`'s flash entry is the model - it gives the control's own numbers, and says the
  motion floor a still screen measures is the check's guard, not the game's.

## Cartridges: the record is the claim

- No cartridge is in git: `gb/*.gb`, `snes/*.sfc` and `gamegear/*.gg` (with the diagnostic cart) are
  build outputs, built fresh from source. So **`git diff` on a cartridge proves nothing** - an
  "unchanged vs HEAD" claim about those paths is vacuous. The claim is `sha256sum` against the hash in
  the port's record, and the build is the manifest `./<port>/tools/*.sh rom` prints plus the port's
  header step. An older phase's Game Gear ROM of record is still recoverable, because that cart was
  tracked until 2026-12-09: `git cat-file blob <rev>:gamegear/scoundrel.gg`.
- Handheld cartridges need the header step before they are comparable: `node gb/tools/patch_title.mjs`
  (no path argument; it patches `gb/scoundrel.gb` in place) and
  `node gamegear/tools/gg_header.mjs <rom>` (it writes the checksum and pads).
- A hash for a change has to be the hash of a build of that tree: rebuild the baseline in a
  `git worktree` at the baseline commit when the byte claim is "X moved by this commit". That is how
  the Game Boy seed A/B was made trustworthy.
- Record the length and the header checksum beside the hash, and check the length in code: the
  Game Gear cart was a 48 KB ROM with a 512-byte claim in the manifest for most of its life.

## The shared engine and its ABI

`common/src/game` is one copy compiled by 65816, sm83 and z80. Its published layout is
`common/src/game/scoundrel_abi.h`:

- Offsets and sizes are **published and proved by a `sizeof` chain**, never asserted with `offsetof`:
  SDCC 4.2.0 gives a 16-bit-valued enum one byte on sm83 and two on z80, so a literal offset is a
  claim, not a fact. A consumer that needs a literal offset says which platform's list it is from,
  and a consumer that computes at runtime says the list is a comment.
- `SC_ASSERT` is a **declaration**: file scope, the extern-array conflict plus a typedef array, with
  `_Static_assert` added under SDCC for the message. Never put an assertion statement in a function
  body: a `switch (0) { case 0: case (cond): }` form, compiled by SDCC 4.2.0, moved the Game Gear
  cartridge at byte 290. `common/src/game/` has no function bodies for a reason.
- Asserts exist only in a cartridge build: `__SDCC` for the handhelds, `SC_TARGET_CART` for SNES.
  The host build of the engine - the one every port's suite compiles - carries no layout claims, and
  the host `game_state_t` (80 bytes, 4-byte enum) is deliberately inert. The three guards that keep
  that true are named in `common/src/game/scoundrel_abi.h`; a fourth consumer gets a fourth guard.
- Widths differ per compiler, and the table is in `research/common-library/02-constraints.md` 2.1.
  816-tcc: state 76 bytes, enum 2, `long` 2, pointer 4. SDCC sm83: 75, 1, 4, 2. Do not document an
  invariant you have not compiled.
- The ABI gates measure all three compilers, and they are not equivalent: 22 of the header's 42
  asserts are compiled by the SNES build, 27 by each handheld, 0 by the host.
- A probe is a contract between two source files and, for the Game Gear, the manifest. Change a
  layout and you change every consumer in the same commit: `gamegear/src/ui/gg/play.c`,
  `gb/src/ui/gb/probe.c`, `gb/tools/gb_rom.mjs`, `gamegear/tools/gg_cram.mjs`,
  `gamegear/tools/gg_probe.mjs`, `snes/tools/abi_probe.sh`, `snes/tools/manifest_offsets.py`.
  Verify a probe by reading it, and decode bytes with the width the field has (`s16` for health,
  not `u8`).

## Emulator protocol

The cartridges are driven through **romdev** (Game Boy and Game Gear/SMS) and **luna** (SNES).

- Build with `build({output:'rom', platform:'gb'|'sms', sourceDir, manifestPath, outputPath,
postBuild:{command:'node', args:[...]}})`; `./gb/tools/gb.sh rom` and `./gamegear/tools/gg.sh rom`
  print the manifest the build takes. The linked ROM lands at `outputPath`: copy it onto
  `gb/scoundrel.gb` before running `patch_title.mjs`, which only knows the tree's path.
- `memory({..., inline: true})`. A 512-byte `system_ram` read that returns a path instead of bytes
  parses as all zeros, and all zeros reads as "the cartridge wedged". It does not.
- Input is port 0: `input({op:'press', button:'start', port:0, frames:2})`. The title's START is
  **port frame 7**, and the hand is dealt at frame 8; `seed_of(8)` is the seed to assert -
  `create_game` burns one round of the LCG.
- `frame({op:'verify'})` answers "is it rendering" without vision; `frame({op:'flash'})` is the gate
  for anything that changes what the screen does over time.
- A number on a panel has to be printed at a width that can show it. Seeds at or above 32 768 print
  as unsigned decimal, and below that they print as signed, so one screenshot at a small seed proves
  nothing: an A/B needs a seed above 32 768 and two cartridges.
- Do not put a probe inside a timing loop, and do not mix `cpu({op:'read'})` into a measurement
  loop: on 2026-12-09 it froze the Game Boy core.
- If a human is watching, `playtest({op:'open'})` after the first green build.

## Where the truth lives

| File                                                                 | What it is                                                                                                                  |
| -------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------- |
| `README.md`                                                          | the game, the modules, the current cartridge hashes                                                                         |
| `GAMEGEAR_TASKS.md`, `GAMEBOY_TASKS.md`, `SNES_TASKS.md`, `TASKS.md` | the phase record: what was done, measured, and refused                                                                      |
| `gb/tools/gb_rom.mjs`, `gamegear/tools/gg_rom.mjs`                   | the cartridge records: every check, with its measured value and date. Read them, update them; they are not standalone gates |
| `research/common-library/`                                           | the shared library: census, constraints, design, migration, open questions                                                  |
| `snes/README.md`, `gb/README.md`, `gamegear/README.md`               | each port: how to build, the constraints, the known-bad list                                                                |
| `snes/fixtures/cases.txt`                                            | the shared scenarios all four implementations read (its move to `common/fixtures` is open phase 3)                          |
| `<port>/tools/*.mjs`                                                 | the probes: screenshot, tile format, palette, header, ABI                                                                   |

Research questions get an answer by measurement, in `research/`, with the script that made it, and
the answer goes in the doc's open-questions list with the date.

## Before starting a phase

Read `GAMEGEAR_TASKS.md`'s last phases (the current shape), the port's README, and
`research/common-library/README.md`. Then: which gate proves this, which cartridge hashes move, which
record files have to change in the same commit. Say that, work on a branch, and leave `main` alone.
