# Absurd — Architecture

This document is the map. Each subsystem has its own deep-dive doc; this one
explains how the pieces fit and why the seams are where they are.

## The shape of the engine

```
                 ┌────────────────────────────────────────┐
                 │              GAME (demo/)              │
                 │   components · systems · rendering     │
                 └───────▲────────────────────▲───────────┘
                         │ implements         │ calls
                 ┌───────┴────────┐    ┌──────┴────────────┐
                 │ Game interface │    │ ECS · gfx · math  │
                 │ init/update/   │    │ font · image      │
                 │ render         │    │ (pure C++, no OS) │
                 └───────▲────────┘    └───────────────────┘
                         │ drives
                 ┌───────┴─────────────────────────────────┐
                 │            ENGINE (engine.cpp)          │
                 │  fixed-timestep loop · framebuffer ·    │
                 │  input snapshot · frame pacing          │
                 └───────▲─────────────────────────────────┘
                         │ three virtual calls: pump/present/now
                 ┌───────┴─────────────────────────────────┐
                 │        PLATFORM (one per OS)            │
                 │ macOS/Cocoa · SDL3 · headless/synthetic │
                 └─────────────────────────────────────────┘
```

Key property: **everything between the Game and the Platform is pure,
portable, OS-free C++**. The renderer never talks to a GPU API; the ECS never
talks to the OS; the engine loop talks to the OS only through three virtual
functions. This is what makes the engine testable headlessly and portable by
writing one ~200-line file per OS.

## Life of a frame

1. `Platform::pump(input)` — drain OS events into the `Input` snapshot
   (held/pressed/released per key, plus `quit_requested`).
2. Accumulate elapsed wall time, clamped to 0.25 s.
3. `game.update(engine, 1/60)` — zero or more times, until the accumulator is
   drained. **Always exactly 1/60 s per call**, never a variable dt.
4. `game.render(engine, framebuffer, alpha)` — exactly once. The game draws
   into the CPU-side RGBA framebuffer using `raster::*` and `font::*`.
5. `Platform::present(framebuffer)` — the backend gets those pixels on screen
   (Cocoa: wrap in a `CGImage`, assign to the window's layer).
6. Sleep off the remainder of the 16.6 ms budget (windowed mode only).

See [`platform-and-loop.md`](platform-and-loop.md) for why steps 2–4 are
shaped exactly this way.

## The decisions, and why

### Zero required dependencies
The reference machine had `clang++` and `make` and nothing else — no CMake, no
SDL. Rather than treating that as an obstacle, it became the design rule:
*if the engine does it, the repository explains it.* Consequences ripple
everywhere: software rendering (no OpenGL), a hand-drawn bitmap font (no
FreeType), a stored-block PNG writer (no zlib), a plain Makefile (no CMake).

The rule was later amended — deliberately, not eroded. An **SDL3 backend**
exists as the portability path, but it is *detected, never required*: the
Makefile compiles it only if `pkg-config` finds SDL3, and without it the
build is byte-for-byte the zero-dependency build. The amendment is honest
about what the original rule was for: "from scratch" was a teaching
constraint, and it did its job — the Cocoa backend proves the seam can be
implemented by hand. What it should not do is force re-deriving window code
per OS forever. So the dependency is opt-in, sits entirely below the
platform seam, and changes nothing the repository explains: every line above
`Platform` is still ours.

### Software rendering
The renderer is a CPU loop writing RGBA bytes into a `std::vector`. Chosen
because (a) every pixel is debuggable, (b) it needs no OS or driver, so the
whole renderer runs headlessly, and (c) it is deterministic — frame N of a
headless run is bit-identical across runs, so tests can assert on images.
The cost is fill rate. At 640×360 this is nothing (a full-screen clear plus a
game's worth of shapes is well under a millisecond); it would become the
bottleneck around full-HD with heavy overdraw, and that is the point at which
a real project would swap the `present` path for a GPU texture upload — which
the platform seam already isolates.

### Sparse-set ECS (not OOP scene graph, not archetypes)
Game objects are integer IDs; data lives in per-component packed arrays;
behavior lives in systems iterating those arrays. Sparse sets were chosen
over archetype tables because they're a fraction of the implementation
complexity for the same O(1) add/remove and linear iteration. Generational
IDs make stale handles detectably dead instead of dangling. Full reasoning
and internals: [`ecs.md`](ecs.md).

### Fixed timestep
`update()` always receives 1/60 s. Variable timesteps make physics behavior a
function of frame rate (and make replays/tests impossible); fixed timesteps
make the simulation a pure function of its inputs. The render interpolation
parameter `alpha` is provided but optional. Full reasoning:
[`platform-and-loop.md`](platform-and-loop.md).

### Runtime backend selection
`--headless` picks the headless platform at runtime; there is no separate
build. One binary plays in a window and runs in CI. The headless clock is
synthetic (advances exactly one frame per pump), which is what makes headless
runs deterministic *and* fast — 300 frames simulate in milliseconds.

### Engine does not own the game's data
The `Registry` (ECS) is instantiated by the game, not the engine. The engine
owns only what it must: the framebuffer, the input snapshot, the clock, the
loop. This keeps the Game/Engine interface to three callbacks and means the
engine never needs to know what a "component" is.

## Engine-wide contracts

These are rules the compiler can't enforce; the engine assumes them:

* **`update()` mutates simulation state; `render()` mutates only pixels.**
  `render` may run any number of times per simulated step (or be skipped under
  load); anything it mutates desynchronizes the simulation.
* **Never rely on ECS iteration order.** Component pools reorder on removal
  (swap-with-last).
* **Coordinates are y-down, origin top-left**, matching pixel memory. Angles
  therefore grow clockwise on screen.
* **`Color` is straight (non-premultiplied) alpha, R,G,B,A byte order.**
* **All randomness goes through seeded `Rng` instances** — never `rand()` —
  or determinism is lost.

## Code size

The entire engine is ~1,600 lines including comments; the demo is ~480; the
tests ~230. That smallness is a feature with a maintenance cost attached:
features were left out on purpose (audio, sprites/textures, scenes). The
roadmap for adding them without breaking the architecture is in
[`extending.md`](extending.md).
