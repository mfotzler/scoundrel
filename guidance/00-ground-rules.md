# 00. Ground rules

Answers: **what discipline makes a repo like this trustworthy, and what does a claim have to carry?**
Read this before phase 0 and re-read it when a document and a measurement disagree.

## 1. Nothing is installed on the host

No compiler, assembler, linker, emulator or SDK goes on the machine: no `apt`/`brew`/`npm i -g`
toolchain, no `node-gyp`, no download-and-build. The toolchain is declared in a file in the repo and
built once into a container image, or it is bundled as wasm by the driver you use
([`10-repo-scaffold.md`](10-repo-scaffold.md)).

**Why:** the build has to be reproducible by the next person, on an immutable OS, in CI, and by an
agent at 3 a.m. A host install is a machine-specific dependency with no record.

**The one sanctioned exception:** a container image built from a `Containerfile` that lives in the
repo. That is a declared toolchain, not an install.

**Consequences you will hit:** no host `cc` means your C test suites need a route (the container, or
the wasm compiler); no host `clang-format` means the formatter ships in the image; a container image
that is Arch-rolling means **its formatter version moves under you** and a `fmt-check` can go red
with no change of yours ([`30-snes.md`](30-snes.md) §7, [`60-troubleshooting.md`](60-troubleshooting.md)).

## 2. A gate needs teeth

A gate that cannot fail is a comment with an exit code.

- Every rule you add gets a **mutant that names it**; every test you add gets a mutant **only it**
  kills. See [`46-gates-and-mutants.md`](46-gates-and-mutants.md).
- When you add a gate for a fix, **prove it by reversing the fix** and running the gate on the
  reversed tree. Record the failure count you saw.
- Prove a "nothing changed" claim **by hash**, never by a passing suite: a suite passes happily on a
  ROM that does not contain the fix.
- A gate whose assertion is a **floor** (`at least 5 000 bytes`, `>= 1 sprite`) is a guard, not a
  measurement. Write down what the real number was, and say the floor is the guard.
- A suite made tolerant of a bug is a symptom fix. Fix the cause; keep the suite strict.

## 3. Numbers are measurements, and they carry their evidence

Write beside every number:

1. the **date** it was measured,
2. the **command** that measured it,
3. the **artifact** it measured (a cart's `sha256`, a manifest's key count, a file:line).

Do not state a range you did not measure, and **state what you did not measure, in the sentence next
to what you did.** "The fade holds 8 frames per step; not measured: what a CRT does with it" is a
complete claim. "The fade holds 8 frames per step" invites the next person to over-read it.

**Never copy a number from an older entry as the baseline for a new one.** This is not a style rule:
in Scoundrel, a baseline copied forward across a toolchain change turned 159 real results into 65
passes and a spurious failure (source: Scoundrel `snes/tools/mutants.tsv` headstone, 2026-12-08).
Re-measure, then compare.

Three columns that must stay separate, because they are not the same measurement:

- `measured on my machine, today, by <command>`
- `measured in Scoundrel on 2026-12-10, by <command>` (an example of a claim's shape)
- `stated by <upstream doc>, not measured here` ([`links.md`](links.md) exists to keep this column honest)

## 4. A claim about two artifacts agreeing must bound its own tolerance

Any "these two carts are the same at the same inputs" claim has to say **what is allowed to differ,
by how much, and what part of the screen was compared** — with the bound measured.

Worked shape (Scoundrel, measured 2026-12-09, `gb/README.md:150-155`): the Game Boy draws its cursor
with four hardware sprites, so two carts at the same inputs may differ inside the cursor's box; a
forced 8-pixel cursor shift moves at most 256 pixels of a 48×48 box's 2 304. The seed A/B read a
32×18 tile window, and the map check compared 12 of its columns — so it is 216 cells, not 576.

Copy the **shape**, not the numbers: name the box, name the mechanism (hardware sprites, vblank
timing, a blinking cursor), measure the bound.

## 5. `git` is not evidence about build outputs

A cartridge, a `.wasm`, a generated tile sheet — if it is a build output, it is gitignored, and
`git diff` on it proves nothing. An "unchanged vs HEAD" claim about a gitignored path is vacuous.

The claim is: `sha256sum` of the built artifact **against the hash recorded in the port's record
file**, from a build of this tree. When the byte claim is "X moved by this commit", rebuild the
baseline in a `git worktree` at the baseline commit and compare hashes
([`40-cartridge-of-record.md`](40-cartridge-of-record.md) §4).

## 6. Git hygiene, stated as a rule with a reason

- **Never move the branch other people push from** (in Scoundrel: `main`). Not by merge, rebase,
  reset, a bare `push`, a worktree, or a tool that shells out to git. Only an explicit, in-session
  instruction for that one operation — and it does not carry forward to the next task.
  **Why:** a shared branch is a shared promise; the cost of getting it wrong is someone's work.
- Branch per piece of work, one subject per branch: `gb-seed-print`, `abi-header`.
- One fix per commit, **and its artifact moves**: a fix that changes cartridge bytes gets its own
  commit, so a per-commit hash is a per-fix claim.
- Commit subject grammar, chosen once and kept: `<area>: <the claim, in lower case>`, where `area`
  is a real directory (`common`, `gb`, `gamegear`, `snes`, `docs`, `research`, `src`).
- The body states what was **measured**, in the tense of a measurement: "prints `SEED -575`, not
  `SEED 4055629249`" — not "fixes the seed".
- A document that records a measurement belongs **in the same commit as the measurement**.

## 7. Research questions get answered by measurement, in the repo

A question that blocks a decision gets: a script, a run, a number, a date, and the answer written
into a doc's open-questions list. Not a paragraph of reasoning. The script lives in
`research/<topic>/`, so the number can be re-measured a year later by whoever doubts it — that is
the whole point.

## 8. Docs must survive the formatter

Markdown gets formatted (`npx prettier --write`), and Prettier rewrites tables. So:

- one line per inline code span in a table cell,
- no raw `|` inside a cell (use `\|` or prose),
- after writing docs: `--write`, then `--check`, **twice** — the second `--check` proves idempotence,
  and a doc that only Prettier is happy with will drift.
- Prettier reads **the root ignore file only**, so a vendored emulator's README and generated JSON
  get formatted by your `npm run check` unless the root `.prettierignore` names them (Scoundrel hit
  exactly this: `GAMEGEAR_TASKS.md:281-284`).

## 9. Read the port's record before you trust a port's prose

Every port keeps a record file with its measured checks ([`templates/port-record.mjs`](templates/port-record.mjs)),
and every phase appends to a task log. If prose and record disagree, **the record is the claim**, and
fixing the prose is part of the fix.
