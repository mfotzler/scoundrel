# Gate checklist (template)

Answers: **the exact command to run for a given change, what it proves, and what to write down when
it passes.** Copy this into your repo as `GATES.md`, fill the counts from your suites, and delete the
rows you do not enforce.

Rule: **"it builds" is not a gate.** A gate is a command that can fail, and a passing gate is a
sentence with a date, a command, and an artifact in it.

## 1. Pick the row, run the column

| You changed                                | Run                                                         | It proves                                                           |
| ------------------------------------------ | ----------------------------------------------------------- | ------------------------------------------------------------------- |
| anything at all                            | `npm run check`                                             | typecheck, ESLint, Prettier, every Vitest file                      |
| the TypeScript rules module                | `npm run mutation`                                          | every wrong rule in the mutant list fails a test                    |
| `common/src/game` (the shared C engine)    | every port's `test` (all of them, in one commit)            | one engine, three compilers, the same rules, the same fixtures      |
| a port's C source                          | `<port>.sh test`, `<port>.sh mutation`                      | the rules, the UI, the shared scenarios, as that compiler sees them |
| a port's C source                          | the manifest build + the panel on screen                    | the real cart, not a host simulation of it                          |
| a struct layout in the shared engine       | every port's ABI probe + the manifest-offset tool           | the published offsets are the compiler's offsets                    |
| art                                        | `<port>.sh art`, then `sprites`/`tiles` on the running cart | every tile number points at the bitmap you drew                     |
| the shared engine's copy policy            | the engine-sync digest check                                | nobody forked the engine into a second source of truth              |
| a cartridge's bytes (any of it)            | `sha256sum` + the header `--check` + the record's checks    | the cart is the build of this tree, and the header tells the truth  |
| anything that changes the screen over time | `frame({op:'flash'})` over a range                          | the screen does not photo-sensitively flash                         |

## 2. The gates that need teeth

Prove a gate by making it fail. Write the number that fails.

- [ ] Every wrong rule in `mutants.tsv` fails at least one suite. A new rule got a mutant that names
      it.
- [ ] A new test has a mutant **only it kills** — otherwise it is a test of a rule the suite already
      covered.
- [ ] The gate for the last fix was run **against the old code**, by reversing the fix, and the count
      of failures was recorded (e.g. "2 of 629 checks failed, and these two by name").
- [ ] A "nothing changed" claim was made by **hash**, not by a green suite: the baseline was rebuilt
      in a `git worktree` at the baseline commit, and both digests are in the commit body.
- [ ] The suite has no floor that was lowered to make a run pass. If a bound exists, the doc says what
      the bound is, and what the run measured.

## 3. The record, at the moment of a commit

- [ ] `sha256sum` of every cartridge that moved, with its **length** and its **header checksum**.
- [ ] Every count quoted from a suite was printed by the run I just did — not copied from an older
      entry.
- [ ] Every number in the docs carries: date + command + artifact.
- [ ] The sentence says what was **not** measured.
- [ ] The claim "these two carts agree" says what is allowed to differ, by how much, and how much of
      the screen was compared.
- [ ] The record file (`<port>/tools/<port>_rom.mjs`) changed in this commit if the cart did.
- [ ] The port's `README.md` and the phase record changed in this commit if a count, a hash, a
      known-bad item or an omission did.
- [ ] A fix that moves cartridge bytes is **its own commit**, so a digest per commit is a per-fix claim.

## 4. The emulator protocol, as commands

```js
// 1. build from the manifest the port's wrapper prints
build({
  output: 'rom',
  platform: 'gb',
  sourceDir,
  manifestPath,
  outputPath,
  postBuild: {
    command: 'node',
    args: ['gb/tools/patch_title.mjs'],
    verify: 'node',
    verifyArgs: ['gb/tools/patch_title.mjs', '--check'],
  },
});

// 2. run it
loadMedia({ platform: 'gb', path: 'gb/game.gb' });
frame({ op: 'verify' }); // "is it rendering" - NOT "is it correct"
input({ op: 'press', button: 'start', port: 0, frames: 2 });

// 3. read the probe - inline:true is not optional
memory({ op: 'read', region: 'system_ram', offset: 0x1100, length: 512, inline: true });

// 4. the picture gate: decode every cell, do not count pixels
//    node gb/tools/screen_text.mjs   ->  18 rows of 20 characters, 0 unmatched cells

// 5. timing, with no probe inside the loop
frame({ op: 'timing', frames: 300, warmup: 60 });
```

The three rules that come with those calls:

1. **A `system_ram` read that returns a path parses as all zeros**, and all zeros reads as "the
   cartridge wedged". It does not. Ask for `inline: true`.
2. **An input edge takes the core 7 to 10 frames** to deliver. Hold each press for 10 frames; a
   schedule that holds 3 measures a game that answers nothing.
3. **No probe, and no `cpu({op:'read'})`, inside a measurement loop.** It froze the Game Boy core on
   2026-12-09.

## 5. What a green run is worth

A green gate is a measurement of one artifact, on one day, with one toolchain version. Write all four
down, and the next agent can tell whether your sentence still holds. Everything this checklist does
not cover is a gate that does not exist: say so, out loud, in the doc.
