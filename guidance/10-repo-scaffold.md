# 10. Repo scaffold

Answers: **what does the tree look like, what goes in `AGENTS.md`, and how does everything build with
nothing installed on the host?**

## 1. The layout

```text
common/src/engine/        the shared rules engine: plain C, no port code, no function bodies
common/src/engine/engine_abi.h   the engine's published layout (see 20-shared-engine.md)
common/test/              the engine's C suites, built by the host compiler
common/fixtures/cases.txt the shared scenarios every implementation reads (all of them)
common/tools/engine_sync.py      the "the engine is one copy" guard
src/                      the page: UI, the emulator host, the pad table
scripts/                  build + gate scripts the page and CI share
web/                      the page's assets; web/emulators/manifest.json is the cart pin
gb/  snes/  gamegear/     one directory per port, flat sources at the root
<port>/tools/             the port's wrapper, generators, checkers, probes, record file, Containerfile
<port>/assets/            generated art + the header that pins its numbers
<port>/tests/             the emulator manifests (declarations, not scripts)
research/<topic>/         research: the question, the script, the measured answer, the date
GAMEBOY_TASKS.md  SNES_TASKS.md  GAMEGEAR_TASKS.md  README.md   the phase record
guidance/                 this bundle
AGENTS.md                 the rules for whoever works in this tree
```

Two layout facts that save pain:

- **Port sources sit flat at the port's root** (`main.c`, `ui.c`, crt0, linker config, generated
  headers). A wasm build tool that compiles a directory **flattens sources into one directory and
  cannot follow `../`**, so nested includes break the browser build while working in the container.
  Name engine headers from the project root, not relatively. (Scoundrel learned this on a SNES probe:
  `SNES_TASKS.md:231-233`.)
- **A flat tree also makes "one translation unit" builds survivable**, because header name collisions
  are visible at a glance (see [`32-game-gear.md`](32-game-gear.md) §3).

## 2. `AGENTS.md`

Write it on day 1: it is the cheapest place to encode "don't move `main`", "nothing gets installed",
"run this gate for this change". Start from
[`templates/AGENTS.md`](templates/AGENTS.md) — it is the shape Scoundrel uses, with placeholders.
Fill the placeholders in prose once, then keep it short: rules, each with its reason, no history.

Every rule needs a reason. When the rule and the situation do not line up, the reason is what lets
the next person (or agent) decide. A rule with no reason becomes a rule that gets deleted.

## 3. The toolchain, declared in the repo

One `Containerfile` per toolchain family, and one wrapper script per port:

```text
snes/tools/Containerfile     the image that carries make, gcc, clang-format, the SDK's build tools
snes/tools/snes.sh           toolchain | test | rom | sdk | luna | mutation | fmt | fmt-check | clean
gb/tools/gb.sh               test | mutation | art | rom | shot | probe
gamegear/tools/gg.sh         test | gate | art | mutation | rom | shot | format | diag | probe | cram | clean
```

The wrapper's job: pick the SDK path with a printed **reason**, run the container, print the artifact's
size and `sha256sum`, and exit non-zero on any failed step. Print the reason **because a silently
chosen toolchain is the root of at least three classes of "the ROM changed and nothing did"**: a
stale manifest, an SDK picked up from `$HOME`, a container image whose formatter moved.

`gb.sh test` and `gg.sh test` must run the C suites **on a host with no `cc`** too: the wrapper falls
back to the container image. Write that fallback in, not in a README, or the gate is unrunnable on a
locked-down machine and gets skipped.

## 4. The SDK: pin it, hash it, and say which one built this

Download the SDK release you want, record the URL and its `sha256sum`, and put the SDK **outside the
repo tree** (`$HOME/pvsneslib/pvsneslib`) with an env override (`PVSNESLIB_HOME`, `SNES_SDK=`). The
port prints, on every ROM build:

```text
sdk: <path> (reason: PVSNESLIB_HOME | SNES_SDK=v2 | $HOME default)
sha256sum <the compiler binary>            # the compiler is part of the artifact's identity
<the tool's own ISA/property claim>        # readelf -nW, see 30-snes.md §1
ls -l <the rom> ; sha256sum <the rom>
```

Why the compiler's hash: a shipped ROM is a function of the compiler as much as the source. A build
that runs on an x86-64-v3 binary dies on an older CPU with `CPU ISA level is lower than required`, and
the second tool in the chain dies by **signal** (exit 132) — a `readelf -nW` line in the banner is the
cheap pre-flight (worked example: Scoundrel `snes/README.md:356-371`, measured 2026-12-10).

If you build the SDK from source: **serialise the step that races** (Scoundrel's `make -j8` raced on
one shared `../libbase.a` and on one generated `.asm`, and the failure mode was **exit 0** with the
four ROM modes sharing one crt0 object — `snes/README.md:396-408`). A build that reports success while
linking the wrong driver is the most expensive kind of bug: it costs a shipped artifact.

## 5. The host-side gate stack

One command, layered, that runs on any machine:

```sh
npm run check     # typecheck, lint, formatter, unit tests
npm run mutation  # mutation testing over the TypeScript rules mirror
./gb/tools/gb.sh test        # and ./gamegear, ./snes
./gb/tools/gb.sh mutation    # per-port mutant lists
node scripts/pad_probe.mjs   # the pad gate, against real carts (51-pad.md)
```

Rules that make this stack worth having:

- **CI runs the gates, not a bespoke script.** A gate CI invents is a gate no one runs locally, and
  the divergence is discovered by a human at the worst moment.
- `npm run check` is the whole TypeScript surface. Do not add a second lint path.
- **`.prettierignore` lives at the root and names generated/vendored trees** (§00 §8).
- A dev server holding the test port makes `npm run web` fail `EADDRINUSE`: note it in the port README
  so nobody "fixes" the script.

## 6. The record files, from day 1

Create these before the first cart builds, even if empty:

- `<port>/tools/<port>_record.mjs` — the port's record of measured checks
  ([`templates/port-record.mjs`](templates/port-record.mjs)).
- `<PORT>_TASKS.md` — the phase log: what was done, measured, refused.
- `<port>/README.md` — how to build, the constraints, the **known-bad list** (see
  [`templates/port-readme.md`](templates/port-readme.md)).

The known-bad list is not a complaint list: it is the list of things a newcomer will otherwise spend
a day on, and the list of things the gates deliberately do not cover (no sound, no SRAM, no link
cable). Write "this port has no sound driver, so the emulator's audio channel is silent" as a
sentence, not an implication.
