# Absurd

A 2D game engine written from scratch in C++20 — and the documentation of how
and why. The name is a nod to Unreal: where Unreal is a million lines you'll
never read, Absurd is a few thousand you can read in an afternoon.

**Zero required dependencies.** No GLFW, no OpenGL, no stb, no zlib, no
CMake. The build needs `clang++` and `make`; the engine needs the OS's window
system (Cocoa on macOS) and nothing else. Even the PNG screenshots are
encoded by hand. This is a deliberate constraint, not an accident: every
behavior of the engine is explained by code in this repository.

The one amendment: an **optional SDL3 backend** exists as the portability
path. If `pkg-config` finds SDL3 it's compiled in (run with `--sdl`);
if not, the build is byte-for-byte the zero-dependency build. Why both
backends exist — and why from-scratch came first — is in
[`docs/platform-and-loop.md`](docs/platform-and-loop.md).

![title screen](build/title.png)

## Quick start

```sh
make          # build engine + demo + tests
make run      # play Asteroids in a window
make test     # run the unit tests
make shots    # headless run: dumps gameplay PNGs into build/

# optional: the SDL3 backend (auto-detected at build time)
brew install sdl3 pkgconf && make && build/asteroids --sdl
```

Demo controls: **arrows/WASD** to steer and thrust, **Space** to fire,
**Enter** to start, **Esc** to quit.

## What's inside

| Subsystem | Where | What it is |
|---|---|---|
| Core | `engine/core/` | fixed-width types, leveled logging |
| Math | `engine/math/` | `Vec2`, `Rect`, deterministic xorshift RNG |
| Renderer | `engine/gfx/` | CPU rasterizer: lines, circles, triangles, polygons, alpha blending, embedded 5×7 bitmap font, from-scratch PNG writer |
| ECS | `engine/ecs/` | sparse-set entity-component registry with generational handles |
| Platform | `engine/platform/` | keyboard input + window/present/clock; Cocoa backend, optional SDL3 backend, and a deterministic headless backend |
| Loop | `engine/engine.cpp` | fixed-timestep update, variable render, frame pacing |
| Demo | `demo/asteroids.cpp` | complete Asteroids game in one file |

## The documentation

The docs are written for someone who wants to understand the engine's
internals — or build their own:

* [`docs/architecture.md`](docs/architecture.md) — the big picture: layers,
  the life of a frame, and the reasoning behind every major decision.
* [`docs/renderer.md`](docs/renderer.md) — software rasterization: the
  algorithms (Bresenham, midpoint circle, edge-function triangles), blending,
  the bitmap font, and how to write a PNG with no compression library.
* [`docs/ecs.md`](docs/ecs.md) — entities, components, systems; how sparse
  sets work, why generational IDs kill dangling-handle bugs, and the
  trade-offs vs. archetype ECS designs.
* [`docs/platform-and-loop.md`](docs/platform-and-loop.md) — the three-call
  platform seam, the Cocoa and SDL backends, headless determinism, and the
  fixed timestep explained from first principles.
* [`docs/devlog.md`](docs/devlog.md) — chronological build log, including the
  bugs found and the decisions that changed along the way.
* [`docs/extending.md`](docs/extending.md) — recipes: add a component/system,
  a key, a platform backend; what to build next (sprites, audio, tilemaps).

## Philosophy

1. **Understandable beats optimal.** Every algorithm chosen is the one that's
   easiest to verify by reading, unless that choice is wrong by an order of
   magnitude.
2. **Deterministic beats fast.** Fixed timestep, seeded RNG, synthetic
   headless clock — the same run produces the same frames, so the renderer
   and gameplay are testable by screenshot.
3. **The platform is a seam, not a layer cake.** Exactly three calls separate
   the engine from the OS: `pump`, `present`, `now`.
4. **Data in components, behavior in systems, IDs instead of pointers.**

## Layout

```
engine/         the engine (lib: build/libabsurd.a)
  core/  math/  gfx/  ecs/  platform/
  absurd.h      umbrella header — games include only this
  engine.{h,cpp}  the main loop
demo/           Asteroids
tests/          unit tests (micro-harness, no framework)
docs/           the real deliverable
build/          all artifacts (gitignore-able, `make clean` removes)
```
