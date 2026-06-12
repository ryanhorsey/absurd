# Absurd — Development Log

Chronological record of how the engine came together, including what went
wrong. Dates are build order on day one (2026-06-10); the value is in the
sequence and the reasoning, not the timestamps.

## 1. Survey the machine; let the toolchain set the rules

Found: `clang++` (Apple clang 21, arm64) and `make`. Not found: CMake, SDL2,
any package-managed libraries. Decision point — install dependencies, or
build to what's there? Chose the latter and promoted it to the project's
identity: **zero dependencies, plain Makefile, and a native Cocoa backend
written by hand**. Every later decision (software rendering, bitmap font,
from-scratch PNG) follows from this one.

## 2. Foundations: types, log, math

* Fixed-width type aliases (`u8`…`f64`) everywhere; no raw `int` in engine
  code so buffer/file layouts are unambiguous.
* Logging: leveled printf to stderr. Deliberately boring.
* Math: `Vec2`/`Rect` as constexpr value types; f32 everywhere (Vec2 = 8
  bytes matters in component arrays); **xorshift64\*** RNG instead of
  `std::mt19937` — 8 bytes of state vs ~2.5 KB, and identical output on every
  platform, which headless determinism later depends on. No matrix type: in
  2D, `rotated()` + translation covers everything a matrix would, honestly.

## 3. Renderer

Order: color → framebuffer → raster → font → image.

* Color as four named bytes, not packed u32 (endianness). Straight alpha,
  integer src-over with round-not-truncate (`+127`).
* Framebuffer: y-down/top-left (matches pixel memory), bounds-check via
  unsigned-compare trick, blending at the single `set()` choke point.
* Raster: Bresenham lines, midpoint circle outlines, **span-fill** circle
  fills — midpoint-with-fills visits rows twice, which double-blends
  translucent colors; "each pixel exactly once" became a renderer rule.
  Triangles via edge functions (no special cases) rather than scanline.
* Font: drew 64 glyphs (5×7) by hand as hex rows. Tedious, ~450 bytes,
  removes an entire dependency class. Unknown glyphs render a box — visible
  failures beat silent ones.
* PNG writer with **stored deflate blocks** — the trick that lets a PNG be
  written with no zlib: RFC 1951 allows uncompressed blocks, so the writer is
  just chunk framing + CRC32 + Adler32 (~120 lines). Chosen over "PPM only"
  so screenshots open anywhere and embed in markdown.

## 4. ECS

Sparse sets, generational 64-bit IDs, lambda views. One real bug caught
during design review, before ever compiling:

> **Bug: shared view snapshot.** The first draft of `view()` copied candidate
> entities into a *member* scratch buffer (to avoid per-call allocation).
> But views nest — the demo's collision system iterates asteroids inside an
> iteration over bullets — and the inner view would clobber the outer's
> snapshot mid-walk. Fix: the snapshot is a local vector; one small
> allocation per view call is the documented price of safe nesting. A
> regression test (`pairs == 2` nested-view check) pins it.

Also decided: `view` re-checks liveness per entity so callbacks can destroy
entities (including the one being visited) — gameplay code shouldn't need a
deferred-destruction queue at this scale.

## 5. Platform layer

Interface frozen at three calls (`pump`/`present`/`now`) plus an input
snapshot. Headless backend written *first* — it's 20 lines and it makes
everything testable before any window exists. Its synthetic clock (1/60 per
pump) is the keystone of deterministic captures.

Cocoa backend: manual event pumping (`nextEventMatchingMask`) so the game
owns the loop; `CGImage` → `layer.contents` for present. Two subtleties worth
recording:

* `CATransaction setDisableActions:YES` is required around the contents
  assignment, or Core Animation *cross-fades* between frames.
* Key events are consumed rather than forwarded (kills the system beep), but
  Cmd-modified keys must still be forwarded or Cmd-Q dies.

## 6. Engine loop, build, tests

Fixed-timestep accumulator loop per Gaffer's classic "Fix Your Timestep",
with the 0.25 s clamp and an explicit headless carve-out in the pacing sleep
(the synthetic clock doesn't advance within a frame, so the sleep math would
otherwise stall headless runs — caught while writing it, documented in the
code).

First full build: **clean compile, 2152/2152 checks passed.** One warning in
the Cocoa backend (bitwise OR of `CGImageAlphaInfo` and `CGBitmapInfo` enums,
deprecated in modern SDKs) fixed with an explicit cast.

## 7. The demo

Asteroids, one file, every subsystem exercised. Notable choices:

* Systems are private methods called in explicit order — Absurd
  deliberately has no system scheduler.
* Collision is brute-force O(bullets × asteroids); with tens of entities a
  spatial structure is pure overhead. The nested-view safety from §4 is what
  makes the inner destroy-on-hit loop legal.
* Headless mode enables a deterministic autopilot (spin + burst thrust +
  constant fire) so captured frames show actual gameplay.
* Verified by reading the engine's own PNG output back: title screen, HUD
  ("SCORE 350"), asteroids splitting, exhaust particles — all correct on
  first capture. The windowed build was smoke-tested for 3 s (launch, run
  loop, terminate cleanly).

## Where it ended up

~1,600 lines of engine, ~480 of demo, ~230 of tests, zero dependencies,
deterministic headless captures, and a playable game. Known limitations are
catalogued with upgrade paths in [`extending.md`](extending.md); the most
load-bearing simplifications are single-threading, CPU fill rate, and
first-touch component type IDs (unstable across runs — relevant the day
save files exist).
