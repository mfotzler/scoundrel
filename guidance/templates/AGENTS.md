# Instructions for agents working in this repo

<!--
  Template. Replace, everywhere:
    game       the lowercase game name (the npm package, the C prefix)
    Game       the same, capitalized (the prose)
    GAME       the same, upper case (the ROM title, the header)
    gb/ snes/ gamegear/   your port directories
    gb.sh snes.sh gg.sh   your port tool wrappers
  Delete every rule you do not enforce. A rule with no gate and no reason is a
  sentence the next agent reads once and ignores. Keep the "reason" sentences:
  when a rule and a situation do not line up, the reason is what to follow.
-->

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
afterwards: a remote branch is a floating ref, and a branch you pruned at the user's request can move
under you.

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
toolchain, no `node-gyp`, no download-and-build. Cartridges are built and run by the bundled WASM
toolchains and cores of your build tool (romdev: `build`, `loadMedia`, `frame`, `memory`, `sprites`,
`tiles`).

The sanctioned exception is this repo's own container: `<port>/tools/Containerfile` is a toolchain
image (built once, `podman`/`docker`), and it also runs the suites on a host with no `cc`
(`./gb/tools/gb.sh test`). A container image built from a file in the repo is not a host install.
Content tools (ImageMagick, a text editor) are fine.

If a build you are running starts installing a toolchain, that is a defect: stop, and record it.

## The gates, and what each one proves

Run the gate the change touches. "It builds" is not a gate. Fill this table from your repo, and keep
the right-hand column phrased as "what it proves", so a reader can tell which gate a change needs.

| Change                                  | Gate                                                                                                           |
| --------------------------------------- | -------------------------------------------------------------------------------------------------------------- |
| anything in the repo                    | `npm run check` (typecheck, ESLint, Prettier, Vitest)                                                          |
| the TypeScript rules (`src/game`)       | `npm run mutation` (Stryker, `src/game/**/*.ts`)                                                               |
| the shared C engine (`common/src/game`) | every port's `test` suite, run separately                                                                      |
| a `<port>` source                       | `<port>.sh test`, `<port>.sh mutation`, a real cart: the manifest build, then the panel on screen              |
| a layout in `common/src/game`           | every port's ABI probe, in the same commit                                                                     |
| art                                     | each port's `art` target (regenerate, then the byte-level checker), then `sprites`/`tiles` on the running cart |
| a rule about the engine being shared    | the engine-sync digest check, run by every port's `test`                                                       |

Suites print their own counts. Quote the count from the port's record file, with its date - do not
quote a count that lives in this file, because it goes stale the day it is written.

## A gate needs teeth

A gate that cannot fail is a comment with an exit code.

- The mutation gate is the standard: every wrong rule in the mutant list has to fail the port's gate
  suites. A new rule needs a mutant that names it, and a new test needs a mutant that only it kills.
- When you add a gate for a fix, prove it by reversing the fix and running the gate. Report the count
  that fails, and which checks.
- Prove a "nothing changed" claim by hash, not by a passing test: a suite passes on a ROM that does
  not contain the fix.
- Fix the cause, not the symptom. A suite made tolerant of a bug is a symptom fix.

## Numbers in this repo are measurements

- Write a number with the date it was measured, the command that measured it, and the artifact it
  measured (a cart's `sha256`, a manifest's key count).
- Never copy a number from an older entry as the baseline for a new one. A stale baseline turns
  passes into failures and manufactures a spurious one.
- State what you did **not** measure, in the sentence next to what you did.
- A claim that two cartridges agree has to say what is allowed to differ, and by how much, with the
  bound measured. Say what was compared, and how much of it, so a reader can size the claim.
- A test whose assertion is a floor is not a measurement. Ask what the number is, then record it.

## Cartridges: the record is the claim

- No cartridge is in git: `gb/*.gb`, `snes/*.sfc`, `gamegear/*.gg` are build outputs, built fresh
  from source. So **`git diff` on a cartridge proves nothing** - an "unchanged vs HEAD" claim about
  those paths is vacuous. The claim is `sha256sum` against the hash in the port's record, and the
  build is the manifest `<port>/tools/*.sh rom` prints plus the port's header step.
- Handheld cartridges need the header step before they are comparable: a step that fills the title,
  the platform byte, the cart-type byte, the RAM-size byte, the licensee and both checksums. The
  build's `postBuild` runs it, and `--check` fails a ROM that skipped it.
- A hash for a change has to be the hash of a build of that tree: rebuild the baseline in a
  `git worktree` at the baseline commit when the byte claim is "X moved by this commit".
- Record the length and the header checksum beside the hash, and check the length in code: a header
  that claims a size the image does not have is a cart that boots on an emulator and not on hardware.

## The shared engine and its ABI

`common/src/game` is one copy compiled by three very different compilers. Its published layout is
`common/src/game/<game>_abi.h`:

- Offsets and sizes are **published and proved by a `sizeof` chain**, never asserted with `offsetof`:
  a 16-bit-valued enum is one byte on sm83 and two on z80, so a literal offset is a claim, not a
  fact. A consumer that needs a literal offset says which platform's list it is from.
- `SC_ASSERT` is a **declaration**: file scope, the extern-array conflict plus a typedef array, with
  `_Static_assert` added under SDCC for the message. Never put an assertion statement in a function
  body: one `switch (0) { case 0: case (cond): }` spelling, compiled by SDCC 4.2.0, moved the
  cartridge at byte 290. `common/src/game/` has no function bodies for a reason.
- Asserts exist only in a cartridge build: `__SDCC` for the handhelds, a target macro for the SNES.
  The host build of the engine - the one every port's suite compiles - carries no layout claims, and
  the host state struct is deliberately inert. Name every guard that keeps that true; a fourth
  consumer gets a fourth guard.
- Widths differ per compiler, and the table belongs in `research/`. Do not document an invariant you
  have not compiled.
- The ABI gates measure all compilers, and they are not equivalent: report how many asserts each
  target compiles, and say that the host compiles zero.
- Change a layout and you change every consumer in the same commit: each port's probe `.c`, each
  port's probe decoder, each port's record `.mjs`, and the manifest-offset tool. Verify a probe by
  reading it, and decode bytes with the width the field has (`s16` for health, not `u8`).

## Emulator protocol

- Build through the tool's manifest path, with the header step as `postBuild`, and copy the linked
  ROM onto the tree's path before running the header checker.
- Read memory with `inline: true`. A `system_ram` read that returns a path instead of bytes parses as
  all zeros, and all zeros reads as "the cartridge wedged". It does not.
- Input is port 0: `input({op:'press', button:'start', port:0, frames:2})`. Know which **port frame**
  your title screen engages on, and which frame the first game state is dealt on - the deal burns a
  round of the LCG, so the seed to assert is the one for the deal frame, not the press frame.
- `frame({op:'verify'})` answers "is it rendering" without vision. It is not a statement about
  whether the screen says the right thing: that is the text-decode gate.
- A number on a panel has to be printed at a width that can show it. A formatter that prints signed
  below 32 768 and unsigned above it means one screenshot at a small seed proves nothing: an A/B
  needs a seed above 32 768 and two cartridges.
- Do not put a probe inside a timing loop, and do not mix `cpu({op:'read'})` into a measurement loop:
  on 2026-12-09 it froze the Game Boy core.
- If a human is watching, `playtest({op:'open'})` after the first green build.

## Where the truth lives

Keep this table, and keep it honest: the reader decides what to trust from it.

| File                          | What it is                                                                                                           |
| ----------------------------- | -------------------------------------------------------------------------------------------------------------------- |
| `README.md`                   | the game, the modules, the current cartridge hashes                                                                  |
| `<PORT>_TASKS.md`             | the phase record: what was done, measured, and refused                                                               |
| `<port>/tools/<port>_rom.mjs` | the cartridge record: every check, with its measured value and date. Read it, update it; it is not a standalone gate |
| `research/`                   | the shared library, the constraints, the answers by measurement                                                      |
| `<port>/README.md`            | the port: how to build, the constraints, the known-bad list                                                          |
| `<port>/tools/*.mjs`          | the probes: screenshot, tile format, palette, header, ABI                                                            |

Research questions get an answer by measurement, in `research/`, with the script that made it, and
the answer goes in the doc's open-questions list with the date.

## Before starting a phase

Read the phase record's last phases (the current shape), the port's README, and the shared-library
README. Then: which gate proves this, which cartridge hashes move, which record files have to change
in the same commit. Say that, work on a branch, and leave `main` alone.
