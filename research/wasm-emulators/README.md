# The emulator carts a browser would need

**Question:** the web frontend speaks to the engine in TypeScript. The three console
ports speak to their own silicon. Could the page run a port inside an emulator instead,
what would that emulator cost to ship, and what does the page have to do to drive it?

**Answer, as of this writing:** yes, for two of the three ports, and cheaply enough to
ship. A cart is one `.wasm` file with no dependencies at all — 1.9 MB for the Game Boy
and 4.6 MB for the Game Gear, 254 KB and 574 KB over the wire — and a page can drive it
in about forty lines. What the browser cannot do yet is make any sound. The SNES port is
declared in the manifest as a stub awaiting its first pin: its C compiles only under
816-tcc, the 65816 compiler inside PVSnesLib, which no container on this machine runs (the
measured reason is below), so the deploy workflow builds that ROM in the port's own
container and the gate measures the cart there.

Every number below came from `scripts/emulator-carts.mjs`, which is the re-runnable
measurement and the gate: `node scripts/emulator-carts.mjs --check`. The bytes themselves
are produced by `scripts/build-emulators.mjs`, so they live in no commit; the manifest
next to them (`web/emulators/manifest.json`) is what the page reads to learn which
carts exist.

---

## What a cart is

A cart is the output of romdev's **static recompilation**: `disasm({target:'recompile',
emit:'wasmcart', platform, path, outputPath})` turns a whole ROM into a wasmcart whose
hardware is the port's real emulator core, compiled to Web Assembly (gambatte for Game
Boy, Genesis Plus GX for Game Gear) and driven by a WAT-compiled 68000/Z80 interpreter.
Both port mental models already say this is the intended path
(`gb/MENTAL_MODEL.md:366`, `gamegear/MENTAL_MODEL.md:204`); this work is the first time
the project has actually done it.

What the page has to satisfy is wasmcart's ABI v4, measured off both carts:

|             | Game Boy | Game Gear |
| ----------- | -------- | --------- |
| exports     | 24       | 33        |
| **imports** | 0        | 0         |

Zero imports is the important row: the cart needs no JavaScript helper, so a page can
`fetch` it, `WebAssembly.instantiate` it with an empty import object, and be a complete
host. Both carts declare `flags: 0` and `gpu_api: 0` — a plain 2D RGBA framebuffer, no
WebGL/WebGPU pass, no pointer/wheel/keys channels.

The four things a host must do every frame, measured rather than assumed:

- **the clock**: `wc_get_info()` gives `time_ptr`; the host writes 20 bytes there
  (`time_ms` f64, `delta_ms` f64, `frame` u32) before each `wc_render()`. A cart seeded
  from the frame counter (both of ours are) reads it.
- **the pads**: 20 bytes per player at `input_ptr`, in the `WC_BTN_*` bitmask — not the
  port's own `GB_PAD_*` bits. The Game Boy port spells START as `0x08` in
  `gb_shim.h`; the ABI spells it `1 << 6`. Getting this wrong is silent.
- **the call**: `wc_render()`.
- **the pixels**: `width × height × 4` bytes at `fb_ptr`, top-down RGBA. Game Boy is
  160×144; Game Gear is 256×192 _including its border_ — measured: the drawn content
  starts at x=8 (`contentBox.minX`), so the 8-pixel black left border is the cart's,
  and cropping is a page choice, not the port's.

Both entries are in `web/emulators/manifest.json`, which is generated from the carts by
the same script that checks them.

## What it costs to ship

|                 | bytes     | over the wire (gzip -9) | first frame with picture | ms/frame on this machine |
| --------------- | --------- | ----------------------- | ------------------------ | ------------------------ |
| `gb.wasm`       | 1 867 995 | 253 679                 | 1                        | 1.08                     |
| `gamegear.wasm` | 4 614 274 | 574 150                 | 20                       | 1.68                     |

For comparison the whole web frontend is a few tens of kilobytes, so a cart is the
dominant download by two orders of magnitude. Both are served `Content-Type:
application/wasm` (see `scripts/serve-web.mjs`) and are cacheable forever by content
hash if the page asks. The Game Gear cart's first picture arrives at frame 20 — the core
boots the logo screen first — while the Game Boy cart draws at frame 1.

The container romdev actually returns is a `.wasc` (a ZIP of the wasm): 271 351 B and
593 583 B respectively. `build-emulators.mjs` unpacks it itself rather than asking for
the wasm inline — the ZIP's header puts the compressed and uncompressed sizes as u32 at
+18 and +22, the entry name length as u16 at +26 and the name from +30, and those offsets
read back as exactly the byte counts the recompile reports on both carts. Serving the
`.wasc` and inflating in JS would be ~1 MB smaller over the wire for Game Gear than the
raw wasm with gzip; not worth it for these sizes, recorded in case it is one day.

## The cart bytes are reproducible, and pinned

`build-emulators.mjs` runs the recompile in a fresh process with a fresh server, and
the bytes come back identical — twice for the Game Boy (`2eb27581…` both times), and
matching the cart this session produced by hand for the Game Gear (`473295b3…`, 20.6 s
for the whole cart). So `cartSha256` is a real pin, not a tripwire: CI must produce
those bytes. The frame hash is pinned beside it as the behavioural one. Reading a drift
is then mechanical:

| drift                           | meaning                                                                |
| ------------------------------- | ---------------------------------------------------------------------- |
| `romSha256`                     | a port was rebuilt: the ROM of record moved                            |
| `cartSha256`, not `frameSha256` | the toolchain or the recompile's options changed                       |
| `frameSha256`                   | behaviour changed — the game the browser would run is a different game |

The GB and GG cart hashes below are therefore both the ones CI will reproduce
(`node scripts/emulator-carts.mjs --check` is what says so).

## Proof the emulated port is the port

Verified against the reference core with `frame({op:'verifyRecompile', auto:true})`:

- **Game Boy**: `VERIFIED`, 600 frames, **every frame identical**
  (`perFrameStats.exactPct: 100`), and the cart's own debug state — `roomLength 9`,
  `status 0`, `seed = frame*2654435761 + 12345` — matches the reference core's
  (`stateIdentical: true`). The alignment the tool had to find: the reference core
  settles at frame 5, the cart at frame 1 (`alignment.offsetFrames: 4`) — the port
  waits five frames for the player on the core, and the recompiled cart is one frame
  offset inside the first frame of the first mode. The tool's own note is that this is
  a _timing_ offset of the game, not an emulation difference.
- **Game Gear**: 540 frames, `framePct: 100.00` — every frame pixel-identical. The
  Game Gear core exposes no debug fields (`state: null`, `stateIdentical: null`), so
  the picture is the whole evidence there; the ROM hash in the manifest closes the
  loop back to `GAMEGEAR_TASKS.md`'s pinned `1af2676e…`.

The manifest carries those hashes as pins, and `--check` is the acceptance test: it
fails when a cart no longer matches them, when it needs an import, when it asks for a
GPU, or when it draws nothing in 600 frames.

## One page, two different pads

A mask is 12 bits and the same 12 bits go into both carts, so the tempting design is one
key table. Measured, it is wrong: **the two face bits are the opposite way round on the
two cores**, and one bit the Game Boy answers is one the Game Gear does not have.

`scripts/pad_probe.mjs` is the measurement. It drives the two carts through the page's own
host (`openCart` in `src/ui/emulator/host.ts`, so `npm run build` first), never through a
core romdev loads, because the question is what a player of this page does. Each run presses
START at the title, plays to frame 120, and holds one bit for three frames at frame 90;
the control is the identical run with no bit held. Both runs re-instantiate the cart, so
they are at the same frame of the same room — the only comparison that can work, since
the screen animates itself (the cursor blinks, the cards deal over several frames). What is
read is the count of RGBA bytes that differ, grouped by screen row. On 2026-12-09, against
`web/emulators/gb.wasm` `734bfb59…` (1 866 015 B) and `web/emulators/gamegear.wasm`
`473295b3…` (4 614 274 B):

| bit          | Game Boy                                                                                                         | Game Gear                                                                                                                                 |
| ------------ | ---------------------------------------------------------------------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------- |
| `1 << 0`     | its B: avoids. 829 bytes at rows 16..22, 48..54, 56..71, 96..102, 104..110; the card prints `THE ROOM WINS FAST` | its B1: engages. 1 496 bytes at rows 24..30, 64..103, 112..118, 120..126, 128..134; `ENGAGED: 5H 7S HITS YOU FOR 3`, health 20/20 → 17/20 |
| `1 << 1`     | its A: engages. 1 272 bytes at rows 0..6, 40..79, 88..94, 96..102, 104..110                                      | its B2: avoids. 1 061 bytes at rows 40..46, 72..78, 80..95, 120..126, 128..134                                                            |
| `1 << 6`     | START: deals a game at the title; held mid-room it moves 0 bytes                                                 | same                                                                                                                                      |
| `1 << 7`     | its SELECT: 230 bytes at rows 80..86, printing `FIGHT WITH WEAPON`                                               | **0 bytes** — no row of the frame moves                                                                                                   |
| `1 << 8`     | the cursor box: 224 bytes at rows 40..47 and 72..79                                                              | its weapon switch: 228 bytes at rows 104..110                                                                                             |
| `1 << 9`     | the cursor box: 224 bytes, as `1 << 8`                                                                           | **0 bytes**                                                                                                                               |
| `1 << 10/11` | the cursor box: 224 bytes                                                                                        | the cursor box: 224 bytes at rows 65..72 and 97..104                                                                                      |

The Game Boy's four arrows are byte-for-byte the same because its `handle_input` reads
UP with LEFT and DOWN with RIGHT; the Game Gear reads only LEFT and RIGHT, so only
those two move its cursor, UP is its weapon switch (`gamegear/src/ui/gg/play.c` reads
`PAD_UP`) and DOWN is dead. The Game Gear's rows sit about 24 px lower because its
layout does. Nothing in a header predicts any of this — `wasmcart.h` names bit 0
`WC_BTN_A`, `gb/gb_shim.h` names A `0x01`, and `gamegear/src/ui/gg/gg_shim.h` names
B1 `0x10` — each core re-maps the mask into its own device's button order, and those
orders differ. So `src/ui/emulator/pads.ts` holds one table per port, and the key hint
the page shows is per-port too: `z` engages on one cartridge and avoids on the other,
and a line promising SELECT to a Game Gear player promises a button that hardware has
not got. The wording comes from the cartridges' own help rows (`gb/src/ui/gb/screen.c:575`
`A ENGAGE  B AVOID`, `SEL WEAPON`; `gamegear/src/ui/gg/screen.c:631` `B1 ENGAGE  B2
AVOID`, `UP WEAPON`), the only names for those actions both the screen and the page
use.

The Game Boy's SELECT has no key beside the letter row that a real keyboard has free,
so it is bound to **right Shift** and the hint says "right Shift" rather than "Shift":
`KeyboardEvent.key` spells both Shifts `Shift`, so `padKey` takes the side from
`code`/`location` and answers a left Shift as a name no port binds. A Shift the browser
will not say the side of (a phone's on-screen keyboard has one) is accepted, since
refusing it would make the weapon toggle unreachable on the devices with no other way
to reach it.

What this did **not** measure: any sound (see the section below), the SNES port (no
cart pinned, so nothing about its face buttons is asserted — `bitFor('snes', …)` falls
back to the unmeasured table), and the browser's own key events, which are unit-tested
against `padKey` rather than driven in a browser. `node scripts/pad_probe.mjs --check` is the gate: it fails when a bit moves a different part
of the screen than the record in that file says, when a served cart has no record at all, or
when the cart on disk is not the bytes `web/emulators/manifest.json` pins — so the table cannot
drift away from the artifact it measured quietly. The frame counts (`START_AT`, `HOLD_AT`,
`TOTAL`) are part of the measurement, not tuning: the seed is the LCG's state at the frame
START lands on, so a different count is a different room and different numbers.

## What the browser cannot do yet: sound

Measured on both carts with a scripted playthrough that _does_ reach the ports'
`sfx_play()` (START, then card moves): the audio ring is filled every frame — 136 176
and 182 515 stereo frames across 248 frames of the script — and every sample in it is
zero (`peakSample: 0`). The page can read a cursor that moves and a buffer that is
silent; the honest reading is silent.

The two ports get there by different routes, and only one of them is the recompile:

- **Game Gear**: the ROM's own sound works. Driven through the reference core,
  `audioDebug({op:'inspect', chip:'psg'})` traces real tones — 152, 111, 218.5 Hz
  with attenuations, 12 transitions across a scripted sequence of moves. So the
  silence is inside the recompiled cart's audio path, not in the port. Worth a
  follow-up; see the PSG/sound-test contract in romdev's recompile guide.
- **Game Boy**: measured, and the first guess was wrong. `sound_init()`'s writes do
  land: after a driven run, `audioDebug({op:'inspect', chip:'gb'})` reads back
  `masterVolume {left: 7, right: 7}` and `panning: 0xff`, which are exactly the `NR50=0x77`
  and `NR51=0xFF` that `gb/gb_runtime.c:286` writes, so `$FF1E`/`$FF1F`/`$FF26` are the
  right registers and this port is not talking to the wrong silicon. What does not happen
  is the note: a 120-frame record with `right`/`left` pressed (which the UI answers with
  `sfx_play(SFX_MOVE)` → `sound_play_tone(2, 2041, 2)`) and the same 120 frames with no
  input at all come back byte-identical — `peak: 15`, `rms: 1` in both, which is the APU's
  idle buzz, and `audioDebug` shows every channel at `volume: 0` with `lengthEnable: false`
  before and after. No per-byte write lands on `$FF10`-`$FF19` in 600 driven frames either.
  So `sfx_play()` is either not reached in the ROM or its writes go somewhere the core does
  not read; the mock suite counts the calls (`mock_sfx_count()`) and so cannot see it. Unresolved
  on purpose: see the follow-up, which names the measurement that would settle it.

Per the decision this work follows, **the UI says nothing about audio**: the menu
offers the emulated port, and it happens to be silent. This section is where that
gap is recorded, and the follow-up is a port-side task (Game Boy) and a
recompile-side one (Game Gear), not a web-side one.

## The SNES ROM comes from a container, and CI has one

`snes/` has no ROM of record on disk: `snes/.gitignore` ignores `*.sfc`, and the port's
C compiles only under **816-tcc**, the 65816 compiler that ships inside PVSnesLib. romdev
has no 65816 C compiler at all — `platform({op:'toolchains'})` lists `asar` for SNES, an
assembler, and that is the whole of it. So the question is only: where do the ROM bytes
come from? The answer is the deploy workflow, which now does what `snes/README.md:362-364`
tells a person to do:

```sh
curl -sSL -o pvsneslib.zip .../pvsneslib_480_64b_linux_release.zip
echo '2ff760177c05fb1cf9f7eb33f5d430ff…  pvsneslib.zip' | sha256sum -c -   # the recorded hash
unzip -q pvsneslib.zip -d "$HOME/pvsneslib"
./snes/tools/snes.sh toolchain   # the port's own Containerfile (Arch + make + gcc)
./snes/tools/snes.sh rom         # scoundrel.sfc, in that image
```

GitHub's runner is a modern x86-64, which is what the SDK's bundled 816-tcc needs. Measured
here, in a container, so this is not a missing image (`localhost/scoundrel-toolchain` is
built locally):

```console
$ podman run --rm -v ~/pvsneslib/pvsneslib:/opt/pvsneslib:Z archlinux \
    /opt/pvsneslib/devkitsnes/bin/816-tcc --version
/opt/pvsneslib/devkitsnes/bin/816-tcc: CPU ISA level is lower than required
```

The host CPU is an i7-3615QM — `sse4_2` and `avx`, no `avx2`, i.e. the x86-64-v2 baseline —
and that binary is built for a higher ISA level, so no container on this machine runs it.
Nothing here has built a `.sfc`; a GitHub runner has the CPU for it.

`build-emulators.mjs` has the SNES target and **skips it with a line saying so** wherever
the ROM is missing — a target whose ROM is absent is not an error, because this is the
normal case for a machine that has not run the container. The manifest carries a SNES entry
today, authored by hand: `port`, `label`, `rom`, the `romSha256`/`romBytes` recorded in
`research/common-library/04-migration.md:10` (`ae5cb00a…`, 262 144 B from a clean container
build), and no measured fields. `--manifest` fills in the measured fields on the run that
builds the cart, and that commit is what makes the menu offer the port.

The gate therefore distinguishes four states, and only two of them are failures. Checked
locally by staging a stub (a 38-byte `snes/scoundrel.sfc`, a cart copied to
`web/emulators/snes.wasm`, `--only=snes` at each step):

| state                                              | `--check` says                                      | exit |
| -------------------------------------------------- | --------------------------------------------------- | ---- |
| pinned cart, matches                               | `CHECK OK: 2 cart(s) match their pin, …`            | 0    |
| declared port, ROM not on disk                     | `NOT BUILT ON THIS MACHINE: snes: no ROM of record` | 0    |
| authored stub, ROM here, its hash matches, no pin  | `AWAITING ITS FIRST PIN: snes: …`                   | 0    |
| stub's authored `romSha256` does not match the ROM | `PIN DRIFT: snes.romSha256 (pinned "ae5cb00a…", …)` | 1    |
| cart on disk, no manifest entry at all             | `CARTS NOT HOSTABLE: … the page cannot offer it`    | 1    |

So the first CI run that builds a SNES cart deploys the site unchanged (the port is
reported as awaiting a pin, and `served` keeps only measured carts) and the human commits
the pin from that run's manifest. A stub is a promise about a ROM, never a promise to the
page: `web-page.test.ts` asserts that `served` is exactly the declared ports with a
`cartSha256`, and that a stub is not in it.

What has not been measured here is whether this port's cart is hostable at all. The
recompile of a SNES ROM runs snes9x, and `snes/src/engine/*.s` is hand-written 65816,
which would run through the cart's interpreter rather than as compiled ARM. `snes/MENTAL_MODEL.md:205`
quotes 814 464 bytes of wasm / 140 356 bytes of `.wasc` for this port, verified against
snes9x — that is the port's number, not a measurement made here, and the gate is what
would turn it into one.

## How this runs in CI

`.github/workflows/deploy-pages.yaml` builds the SNES ROM in the port's container
(above), then runs `node scripts/build-emulators.mjs` before assembling `_site`, so Pages
gets `web/emulators/*.wasm` built from the same ROM of record the ports test, using the
`romdevtools` the root `package.json` devDependencies pin — no `npx` and no network toolchain
in the runner beyond the npm install it already does. `npm run emulators:check` (which is
`node scripts/emulator-carts.mjs --check`) is the gate that says what CI produced matches what
this document measured, and `node scripts/pad_probe.mjs --check` runs after it in the same
workflow: the cart pins above are bytes, the pad table is behaviour, and each has its own
check. Neither is part of `npm run check`, which is the TypeScript suite: both need built
carts, which that suite does not build. Nothing in the repo carries an emulator: the carts
are generated, gitignored, and the manifest is the only committed artifact.

The gate distinguishes the states the table above lists, because a machine that has not
built every port is normal: the pass line is `CHECK OK: 2 cart(s) …`, and a cart with no
manifest entry at all (`CARTS NOT HOSTABLE: … the manifest has no entry for it`) prints its
measured fields as one line to paste into `manifest.json` — a first pin comes from a
measurement, never from a guess.

The last link of the chain is the site itself, and it is checkable without a browser:

```console
$ npm run web          # serves web/ + dist/ on :4173
$ node --input-type=module -e '
  import { createHash } from "node:crypto";
  const { openCart } = await import("./dist/ui/emulator/host.js");
  const { bitFor } = await import("./dist/ui/emulator/pads.js");
  const m = await (await fetch("http://localhost:4173/emulators/manifest.json")).json();
  for (const e of m.served) {
    const buf = await (await fetch(`http://localhost:4173/${e.url}`)).arrayBuffer();
    const ok = createHash("sha256").update(new Uint8Array(buf)).digest("hex") === e.sha256;
    const cart = await openCart(buf);
    cart.init();
    for (let f = 0; f < 300; f++) {          // START, then move the cursor
      cart.press(f < 3 ? bitFor(e.port, "enter") : f > 40 && f % 3 ? bitFor(e.port, "arrowright") : 0);
      cart.writeTime(f, f * 16.67, 16.67);
      cart.render();
    }
    const px = cart.pixels();
    let lit = 0;
    for (let i = 0; i < px.length; i += 4) if (px[i] | px[i + 1] | px[i + 2]) lit++;
    console.log(e.port, e.url, buf.byteLength + "B", "sha256match=" + ok,
      `${cart.width}x${cart.height}`, "litPixels=" + lit);
  }'
gb emulators/gb.wasm 1866015B sha256match=true 160x144 litPixels=19711
gamegear emulators/gamegear.wasm 4614274B sha256match=true 256x192 litPixels=41119
```

That is the URL the page fetches, the bytes the page gets, the host the page ships, and the
frame count `--check` measures — the same numbers, so nothing about this feature is taken on
trust. The snippet takes the port id from the manifest itself (`bitFor(e.port, …)`), the
same per-port lookup the page now does. Re-run on 2026-12-09 after that change: both
`litPixels` counts and both `sha256match=true` reproduce exactly, and the byte counts are
those of the carts now on disk — the Game Boy's is 1 980 B smaller than this block first
pasted (1 867 995 B, an earlier build); why it shrank is not measured here. One thing the
served layout does need: the server has to name the bytes WebAssembly.
Measured on the development server:

```console
$ curl -sI http://localhost:4173/emulators/gb.wasm | grep -i content-type
content-type: application/wasm
```

GitHub Pages is a different server, so `web/_headers` carries the same content type for
`/emulators/*.wasm`; the deployed header itself is a follow-up to confirm, since this
sandbox has no egress to check Pages with.

One thing that costs a build if you get it wrong: the recompile's `platform` argument
is the port's own id (`gb`, `gg`, as the port mental models write it), not the core
family the verification tools use (`loadMedia` wants `genesis` for the Game Gear).
`build-emulators.mjs` carries that comment on its target table.

## Follow-ups

- [ ] Game Boy sound: `sound_init()` reaches the core, `sfx_play()` does not. Find out
      why the note writes (`sound_play_tone(2, …)` → `NR10`-`NR14`) never land: no per-byte
      write hits `$FF10`-`$FF19` in 600 driven frames, and a 120-frame record with `right`/`left`
      pressed is byte-identical to one with no input. `audioDebug({op:'record'})` on the
      reference core is the instrument; the mock suite cannot see this.
- [ ] Game Gear sound in a cart: the ROM drives the PSG and the cart emits silence —
      find whether the recompiled Z80 path calls the sound test at all.
- [ ] SNES cart: the manifest declares the port as a stub and CI builds its ROM, so the
      first `deploy-pages` after this lands should deploy the site with two carts and say
      `AWAITING ITS FIRST PIN: snes`. Read what that run measured (a hostable cart, or the
      reason it is not), run `node scripts/emulator-carts.mjs --manifest` against its
      `web/emulators/`, and commit the entry — that is the commit that makes the menu offer
      the port. If the container step costs too much on every deploy, build the ROM in a
      scheduled job and cache it rather than dropping the port.
- [ ] The deployed cart headers: `web/_headers` asks Pages for `application/wasm` on
      `/emulators/*.wasm`, which is what `scripts/serve-web.mjs` is measured to send. Once
      a deploy ships a cart, `curl -sI <page url>/emulators/gb.wasm` settles it.
- [ ] If the download ever matters more than the honesty: serve the `.wasc` and inflate
      it in JS, or ship one port's cart behind the menu entry that chooses it.
- [ ] The 8-pixel Game Gear border and the 152×120 safe area: decide once whether the
      page crops to the playable window or draws the frame as the hardware would.
