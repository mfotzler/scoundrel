# 52. The page's host

Answers: **what the page has to do to run a wasm cart correctly: the ABI handshake, the frame, the
clock, the audio, the DOM, input, and the numbers to show the player.**

The file to write first, and the one to keep small (Scoundrel's: `src/ui/emulator/host.ts`).

## 1. Load it, and refuse anything you do not implement

- `WebAssembly.compile(bytes)`, then a new `Instance` with an **empty import object** — the cart needs no
  host functions — and **refuse a cart that reports imports**.
- Take the memory off the **instance**, not off the info block: `wc_info.memory` reports **0 pages**
  while the wasm's `memory` section reserves 20 / 31 / 125 pages (Scoundrel, 2026-12-10,
  [`50-wasm-cart.md`](50-wasm-cart.md) §2).
- Do the **ABI handshake** and fail loudly: `version === 4`, the required export names present, and
  `flags`, `gpuApi`, `pointerPtr`, `keysPtr`, `wheelPtr` all **0**. A cart asking for a channel this host
  does not implement is a hard error, not a silent half-port.
- Instantiate **lazily**, when the player picks the port. A 42.7 MB core is not a page-load cost.

## 2. The frame

- The framebuffer is **`bgra8888` little-endian, one `u32` per pixel**, at the info block's `fbPtr`. An
  `ImageData` is RGBA bytes, so it is a **two-byte swap per pixel per frame**. Do it into a reused
  `Uint8ClampedArray` and one `putImageData`; do not allocate per frame.
- Take width and height from the **info block, not from `wc_render`**: `wc_render` reports the native
  buffer, and a game that letterboxes draws less than that.
- The `pixels()` string is **length 0** — a wasm ABI limitation — so the linear memory is the only channel
  to the picture.
- `frame({op:'screenshot'})` (romdev) is the ground truth for the same bytes: when the emulator's
  `framebuffer` region reads black while the screenshot renders, **trust the screenshot**
  ([`60-troubleshooting.md`](60-troubleshooting.md) §4).

## 3. Clock it yourself

- `requestAnimationFrame` plus an **accumulator**: run `step()` as many times as the wall clock says, call
  `wc_render()` **once**. A 50 fps console (Game Gear/PAL) on a 60 Hz panel needs the accumulator, not one
  step per frame.
- The audio clock is `sampleRate / 60` audio frames per video frame. `peakSample: 0` on all three
  Scoundrel carts means there is **nothing to schedule**, and `hasAudio: false` in the manifest is that
  measurement written down.
- Pause the loop when the tab is hidden (`document.hidden`): the accumulator will otherwise fire a burst
  of catch-up steps on return.
- Never put a probe inside the timing loop, and never mix a `cpu({op:'read'})`-style call into a
  measurement loop: measured 2026-12-09, it froze the Game Boy core (`AGENTS.md`).

## 4. Show the player the numbers

The host records `fetchMs`, `instantiateMs`, `firstFrameMs`, `msPerFrame`, and the page **displays them**.
A 42.7 MB core on a phone is a fact to display, not one to hide in a docs page. The budget statement that
came out of Scoundrel's measurements (2026-12-10, this machine): 1.119 / 1.766 / **8.593** ms per frame
for GB / GG / SNES against a 16.7 ms budget, after one 1.16 MB transfer and a 42.7 MB instantiation.
Re-measure on real devices; those numbers are not a baseline.

Also display: **`firstOutputFrame`** (the core's boot, not your title — the Game Gear's core shows a logo
for 20 frames), and the licence the cart states for its core
([`50-wasm-cart.md`](50-wasm-cart.md) §0).

## 5. Input

One key table per port, generated hints, promises, and a gate: see [`51-pad.md`](51-pad.md). The DOM half:

- `tabindex="0"` on the container, a visible focused state, and a "click to play" gate for the
  user-gesture rules that audio (and some gamepad events) depend on.
- `preventDefault` on the keys you own so the D-pad does not scroll the page; do not bind browser chrome
  (Ctrl+R, Ctrl+S, F5, F12).
- Keyboard events are edges. The core is polled per frame, so **hold the bit** for the number of frames the
  core needs: on the emulator, a press takes **7 to 10 frames to be delivered**, and a scripted press
  holds 12 frames and releases 14 (`gamegear/README.md:466-468`). On the SNES a press held for **one**
  frame is gone before the VBlank handler latches it, so **≥ 2 frames** (`snes/README.md:212-217`).
- Gamepads: poll `navigator.getGamepads()` per frame, translate buttons to your **key table**, and treat
  `gamepadconnected` as a user-gesture-gated event. Not measured in Scoundrel: any hardware gamepad run.
- Touch: a D-pad and two buttons in DOM, sized for thumbs, with the same key-table path as the keyboard, so
  there is one place where a bit is produced.

## 6. Scale, layout, and the aspects

- One canvas at the **native** resolution, scaled by CSS to an integer multiple where it fits; the aspect is
  per port (160×144, 256×192, 256×224). Scoundrel has a test for the CSS scale that measures the three
  known screens (`tests/web-scale.test.ts`) — a fourth aspect is **unmeasured**, and the pad row's CSS is
  per port.
- `image-rendering: pixelated` on the canvas; a fractional scale makes the art shimmer.
- The pad row's text is generated from the key table's promises, never typed.

## 7. Lifecycle and failure states

| State                                  | What the page does                                                                                            |
| -------------------------------------- | ------------------------------------------------------------------------------------------------------------- |
| manifest has no entry / not `served`   | the port is not offered (the menu is driven by `served`, so an unmeasured cart cannot be offered by accident) |
| fetch fails                            | name the URL and the size; keep the menu usable                                                               |
| compile fails / imports present        | hard error with the import list; **do not run half a port**                                                   |
| ABI version ≠ 4, or a pointer non-zero | hard error naming the field                                                                                   |
| `firstOutputFrame` not reached         | a "booting" state with the frame count, not a black box                                                       |
| frame time over budget, sustained      | show `msPerFrame`; drop to a lower scale, do not silently drop frames                                         |
| tab hidden                             | stop the loop; on return, do not run the accumulated burst                                                    |

## 8. The gate for the page

The page's host is gated by drawing the **reference core's pinned frame in the page's own host** and
comparing bytes (Scoundrel: `npm run emulators:check`, one gate, three carts). It catches: a wrong pixel
swap, a wrong framebuffer offset, a wrong width, a letterbox misread, and a pad that does nothing —
because a pad that does nothing is a frame that never changes.
