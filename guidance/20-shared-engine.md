# 20. The shared engine, and the ABI header

Answers: **how does one C engine survive four compilers, and what publishes its memory layout so a
debugger, a manifest and a page can all read it?**

## 1. One copy, four builds

The rules engine is plain C with no port code in it. It gets compiled four ways: by the host compiler
(the test suites and the mutation gate), and by each port's compiler — 65816 (SNES), sm83 (Game Boy),
z80 (Game Gear / SMS). The page also needs the rules, in TypeScript, and that mirror has to agree
with the C.

Rules that keep four builds honest:

- **The engine is one copy.** A guard script runs inside every port's `test` and fails if a second
  copy of the engine exists anywhere (Scoundrel: `common/tools/engine_sync.py`). Two consequences that
  are not obvious: the guard must be written in a language the **container** has (Scoundrel's SNES
  container has no node, so the gate is Python and `Error 127` was the first hint), and it must
  compare content, not existence — a stale copy reappeared mid-session from a file-sync tool and an
  existence check printed `identical` (`GAMEGEAR_TASKS.md:513-516`).
- **One shared fixture file, read by every implementation.** Put it where the shared engine lives —
  `common/fixtures/cases.txt` — and read it from the C suites on every port and from the TypeScript
  suite. The file carries a checksum line at the end so a reader can prove all implementations read the
  same bytes. **The rules move to the fixtures, never the other way** — that sentence is the point of
  the whole arrangement. (Scoundrel's copy is at `snes/fixtures/cases.txt` — **240 lines, 14 cases**,
  its own last line `checksum bafe995f4e1683de`, `sha256 9b59f43f…` measured 2026-12-10 — and each
  port's C suite reports **878 checks** from it (`gb/README.md:229`, run 2026-12-10). Its move to
  `common/fixtures/` is that repo's open phase 3: a fixture file that lives in one port's tree is a
  port owning the shared oracle.)
- **Integers only.** No `float`, no `double`, no division the rules do not need. Three 8-bit/16-bit
  targets and a JS mirror is four rounding rules you do not want to reconcile.
- **State is handed in, never returned.** A returned struct is a silent `memcpy` past the caller's
  object on 816-tcc, whose stack frame is addressed through one label with 8-bit displacements
  (Scoundrel `snes/README.md:319-323`). Take `state *` parameters; return small scalars.
- **Declarations at the top of a block, C89 shape** — the dialect of every compiler in the chain.
  SDCC platforms are strictly C89: no `for (int i = 0; ...)`, no designated initializers, no compound
  literals.

## 2. The ABI header: publish the layout, and prove it with `sizeof`

Somewhere in the engine directory: `<game>_abi.h`. It publishes the layout of the state struct — sizes
and offsets — so that **external readers** (an emulator manifest, a probe, a page, a debugger) can
name a field.

The rule, with its reason:

> Offsets and sizes are **published and proved by a `sizeof` chain**, never asserted with `offsetof`.

**Why:** SDCC gives a 16-bit-valued enum **one byte on sm83 and two bytes on z80**. A literal offset
in a comment is therefore a claim about one compiler, not a fact about the struct. The `sizeof` chain
compiles, so it is a fact about the compiler that is building.

Three rules follow from that:

1. A consumer that needs a **literal** offset says which platform's list it is from ("the 816 list").
2. A consumer that **computes** at runtime says the list in the header is a comment, not a table.
3. **New fields are appended.** Offsets a manifest already asserts stay the manifest's own, and a
   reader written against the old layout keeps working.

The Scoundrel numbers, as an example of the shape (measured 2026-12-10, `snes/README.md:51`,
`gamegear/README.md:500`, `research/common-library/02-constraints.md` 2.1): the state is **76 bytes on
the SNES**, **75 on both handhelds**, **80 on the host**, and `score` sits at +68 on the SNES against
+67 on the handhelds — because `game_status_t` is 2 bytes on the 65816, 1 byte on SDCC, and 4 on the
host. Do not use those numbers. **Do** expect your three compilers to disagree about the same struct.

## 3. `SC_ASSERT`: a declaration, never a statement

The layout claims compile. So the assert must be a **file-scope declaration**:

```c
/* the shape that works on 816-tcc, SDCC sm83 and SDCC z80, with a message under SDCC */
typedef char sc_size_state__[1 + (int) (GAME_STATE_SIZE - sizeof(game_state_t))];
```

- File scope. The extern-array conflict is handled by making it a **typedef array**, and `_Static_assert`
  is added under `__SDCC` for the message.
- **Never an assertion statement in a function body.** The usual `switch (0) { case 0: case (cond): }`
  form, compiled by SDCC 4.2.0, fails as `error 56: Duplicate label 'case'`, and the variant that did
  compile **moved the Game Gear cartridge at byte 290**, because SDCC emits an unused `static`
  function. A layout assertion that changes the bytes it is asserting about is a machine that lies
  (Scoundrel: `research/common-library/02-constraints.md:217,223`).

**Asserts exist only in a cartridge build**: `#ifdef __SDCC` for the handhelds, and a
port-defined macro (`<GAME>_TARGET_CART`) for the SNES. The host build of the engine — the one every
port's suite compiles — carries **no layout claims at all**, and the host's padded struct is
deliberately inert. Each port that compiles the asserts is a guard, and a new consumer of the layout
gets a new guard. Expect the count of compiled asserts to differ per compiler (Scoundrel: 22 of 42 on
the SNES, 27 on each handheld, 0 on the host, measured 2026-12-10) — that difference is the honest
state of affairs, not a bug to equalise.

## 4. A layout change touches every consumer, in the same commit

Write the consumer list in the header's own comment block, and treat it as the change checklist. For
Scoundrel it is: the port's UI C file that reads the state, the Game Boy probe C file, the Game Boy
record's decoder, the Game Gear CRAM/probe scripts, the SNES ABI shell probe, the SNES manifest-offset
script. Verify a probe **by reading it**, and decode bytes at the width the field has: `s16` for a
score, not `u8`.

The gates that prove the layout are **not equivalent** (three compilers, three widths), so you need
all of them, and each names the compiler it measured.

## 5. Reading the state from outside the C code

Three routes, in increasing order of fragility:

1. **A probe in the port's own C** (a page of RAM the port fills with its own offsets). The probe
   writes what the port's compiler believes, so it cannot lie about that compiler. Decode it with the
   widths the fields have, and decode **through the probe's own table** — z80 packs a struct the host
   compiler pads, so a table written in prose is stale the day a field is added.
2. **An emulator manifest that reads by offset** (`[asserts.values]` keys like `"ui_game+65" = 40`).
   Cheap and strong, but a manifest is a file no C compiler opens, so it needs its own gate that
   parses the header and fails on an offset outside the struct.
3. **A raw peek at an address.** Fine for a diagnosis, never for a claim.

If a toolchain gives you a symbol table, prefer symbols (a ROM build with debug info, a symbol
converter for the emulator). If it does not — and some wasm build paths crash on the debug-info
output — your gate reads **pages**, and says so.

## 6. The RNG is part of the engine, and its bounds are measured

A seed formula shared by all ports (`frame * 2654435761 + 12345` in Scoundrel) is what makes "a frame
number names the same deck on all three cartridges" true, which is what makes a cross-port A/B
meaningful. Then measure the distribution, do not assume it:

- **Bounds measured, not copied.** A donor game's bound is a bound for that game's generator; a
  32-bit xorshift and a 16-bit LFSR are not the same distribution.
- **Modulo bias is real and measurable**: a 32-bit draw reduced `mod 44` favours the low residues,
  because 44 does not divide 2³². Scoundrel measured index spread at 10.7% of mean against a
  `< 10%` band and widened the band to 15% **with the measurement written down**
  (`SNES_TASKS.md:75-76`) — the honest move is to measure, state the number, and adjust the band
  explicitly, not to quiet the test.
- Print seeds at a width that can show them. Scoundrel's formatter prints values ≥ 32 768 unsigned
  and below that signed, so one screenshot at a small seed proves nothing: an A/B needs a seed above
  32 768 **and two cartridges** (`AGENTS.md`, "Emulator protocol").

## 7. Mutation testing the shared engine

The mutant list is one file, shared by every port, five tab fields per mutant: the name, the text the
rule says, the text the wrong rule says, the file, and the number of sites that text sits at. The
mechanics that make it trustworthy (all of these are Scoundrel's, `snes/tools/mutants.tsv` +
`snes/tools/mutate.mjs`, measured 2026-12-10):

- **Find and replace are literal text**, not a `sed` program: what is written is what lands.
- The gate **refuses to run a mutant whose source text has moved** (so a stale entry cannot masquerade
  as a passing mutant), and **refuses an entry that quietly edits both sites when it names one**.
- The source tree is digested before and after: **a mutant applied to `src/` would be a mutated
  specification**.
- Run a **per-layer attribution** pass, and report how many mutants are killed by exactly one layer.
  Scoundrel: 159 mutants, 159 killed, 29 killed by exactly one layer — that last number is the proof
  the three layers are not one layer written three times.
- Some donor mutants are **impossible to kill** (unreachable by construction, or an equivalent mutant).
  Keep them off the list and write the reason in the footer, so a future reader knows the list is
  curated, not lucky.

Nothing generates 65816 mutants (Mull targets LLVM), so you own the list. That is less automated than
Stryker and more honest: every entry names a rule.
