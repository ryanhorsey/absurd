# Absurd — Platform Layer and the Game Loop

## The three-call seam

The entire OS dependency of the engine is this interface
(`platform/platform.h`):

```cpp
virtual void pump(Input&) = 0;          // drain OS events → input snapshot
virtual void present(const Framebuffer&) = 0;  // pixels → screen
virtual f64  now() = 0;                 // monotonic seconds
```

Everything above it — renderer, ECS, font, game loop, screenshots — is
portable C++ with no OS includes. Porting Absurd means implementing these
three calls; the macOS backend does it in ~200 lines, the SDL backend in
fewer, and Win32 or X11+shm ports would be similar. Backend choice is
**runtime** (`--headless` and `--sdl` flags), not a build flavor: one binary
plays windowed and runs in CI.

## Input: snapshot, not events

Games want "is thrust held?" (level) and "did fire just go down?" (edge), not
an event queue to drain. The platform translates OS events into three
parallel bool arrays per key — `down`, `pressed`, `released` — where the edge
arrays are cleared at the top of every pump. `Input::on_key` ignores OS
key-repeat (a repeat arrives as down→down, which doesn't re-trigger
`pressed`). Keys are an engine enum; gameplay code never sees an OS keycode.

## The macOS backend (`platform_macos.mm`)

The only Objective-C++ in the repo. The notable choices:

* **The game owns the main loop, not AppKit.** Instead of `[NSApp run]`
  (which never returns), `pump` drains the queue manually with
  `nextEventMatchingMask:untilDate:nil`. Key events are consumed (also
  suppressing the system beep); everything else — including Cmd-Q — is
  forwarded to `sendEvent:`.
* **Present = CGImage assignment.** The content view is layer-backed;
  `present` copies the framebuffer into a `CFData`, wraps it in a `CGImage`
  (`kCGImageAlphaNoneSkipLast` — the final frame is always opaque, alpha is
  an intra-frame blending concept), and assigns it to `layer.contents` inside
  a `CATransaction` with implicit animations disabled (otherwise Core
  Animation cross-fades between frames!). `magnificationFilter = nearest`
  keeps integer-scaled pixels sharp.
* **Keyboard via virtual key codes** (`kVK_ANSI_*` values, stable since
  Carbon) rather than characters — layout-independent and no dead-key
  surprises.

## The SDL backend (`platform_sdl.cpp`): the portability amendment

SDL (Simple DirectMedia Layer) is a library that does what our platform
layer does — windows, input, presentation — but for every OS at once. Absurd
targets **SDL3**, the current major version. This backend was added after
the engine was complete, and the order matters: having written a platform
backend from scratch first, you can read SDL as "the Cocoa backend,
generalized" rather than as magic.

The decisions, and why:

* **Optional, detected, never required.** The Makefile compiles this backend
  only if `pkg-config` finds SDL3; otherwise the build is exactly the
  zero-dependency build. The from-scratch constraint was a *teaching* rule,
  and it taught; SDL is the acknowledgment that real portability is not worth
  re-deriving per OS. (Honest accounting: opting in costs two tools —
  `brew install sdl3 pkgconf`.)
* **Cocoa stays the macOS default; `--sdl` opts in.** The hand-written
  backend is the one this repo teaches, so it remains the showcase. And if
  the binary was built *without* SDL, `--sdl` fails with an explicit error
  rather than silently falling back — you asked for something specific and
  didn't get it; a quiet fallback would "work" until you wondered why an
  SDL-side fix changed nothing.
* **Present = streaming texture.** A `SDL_TEXTUREACCESS_STREAMING` texture
  ("CPU rewrites this every frame" — the whole engine in one flag) at
  framebuffer resolution; `present` is `SDL_UpdateTexture` + draw stretched
  to the window. The pixel format is `SDL_PIXELFORMAT_RGBA32`, SDL's
  *byte-order* format — R,G,B,A in memory regardless of endianness, exactly
  the engine's `Color` layout, so the upload needs no swizzling. (Its
  fixed-order cousin `ABGR8888` only matches on little-endian; the `32`
  suffix is the one that means "bytes in this order".) `SDL_UpdateTexture`
  copies synchronously — the same safety the Cocoa backend buys with
  `CFDataCreate` — and nearest-neighbor scale mode keeps integer-scaled
  pixels sharp. This is, incidentally, the "GPU texture upload" escape hatch
  from `extending.md` made real: the renderer didn't change, only `present`.
* **Keyboard via scancodes, not keycodes.** A scancode is the physical key
  position; a keycode is the character it types. WASD must stay under the
  same fingers on an AZERTY layout, so movement keys want scancodes — the
  same reasoning that picked positional `kVK_ANSI_*` codes in the Cocoa
  backend. The translation table is a ~45-case switch, structurally identical
  to the Cocoa one.
* **Vsync stays off.** The engine already paces frames with a sleep, and the
  Cocoa present doesn't block either. One pacing mechanism, owned by the
  loop, identical across backends — not two that fight.
* **Clock:** `SDL_GetTicksNS()` (nanosecond monotonic ticks), anchored at
  construction, mirroring `CACurrentMediaTime()` in the Cocoa backend.

What SDL makes *easy* is the measure of what the platform seam was hiding:
`pump` needs no "keep AppKit from owning the loop" dance (SDL was built for
game-owned loops), and the same file would run on Windows and Linux
unchanged. That's the trade in one sentence: the Cocoa backend explains how
platforms work; the SDL backend is how you stop caring.

## The headless backend: determinism as a feature

`platform_headless.cpp` is 20 lines, and the most consequential one is the
clock: `now()` is **synthetic**, advancing exactly 1/60 s per `pump`,
regardless of wall time. Combined with the fixed timestep this means:

* exactly one `update` per rendered frame — *always*;
* a 300-frame run takes milliseconds (no sleeping, no pacing);
* frame N is **bit-identical across runs and machines** (the engine also
  bans `rand()` in favor of seeded `Rng`s for this reason).

That's what makes `make shots` a usable test: render frames, write PNGs with
the from-scratch encoder, inspect or diff them. The demo adds a deterministic
autopilot in headless mode so captured frames show real gameplay rather than
an idle ship.

## The game loop, from first principles

The naive loop — measure last frame's duration, pass it to `update(dt)` —
makes the *simulation* depend on the *frame rate*: integration error varies
with dt, physics tunneling appears on slow frames, and no two runs are alike.
Absurd uses the canonical fixed-timestep loop (engine.cpp):

```cpp
accumulator += min(now - prev, 0.25);     // clamp!
while (accumulator >= dt) {               // dt is ALWAYS 1/60
    game.update(*this, dt);
    accumulator -= dt;
}
game.render(*this, fb, accumulator / dt); // alpha ∈ [0,1)
```

* **Fixed dt** makes the simulation a pure function of inputs: stable
  integration, reproducible runs, testable gameplay.
* **The accumulator** decouples simulation rate from display rate. Fast
  display? Some frames run zero updates. Slow display? Frames run several
  updates to catch up. Simulated time tracks real time either way.
* **The clamp (0.25 s) prevents the spiral of death.** If updating ever costs
  more than real time (or the app gets suspended for an hour), an unclamped
  accumulator demands ever more catch-up updates, each making the next frame
  later — a feedback loop that never recovers. Clamped, the game instead
  visibly slows down and recovers.
* **`alpha`** is the leftover fraction of a step. Rendering happens *between*
  simulation states; a game can interpolate drawn positions
  (`lerp(prev_pos, pos, alpha)`) for perfectly smooth motion. This costs
  keeping previous state per entity, so Absurd exposes alpha but doesn't
  impose it — at 60 Hz sim on a 60 Hz display the error is under one frame
  and the demo ignores it.

**The contract this creates:** `update` may run 0..N times per displayed
frame and must touch only simulation state; `render` runs exactly once and
must mutate nothing but pixels. C++ can't enforce it, so the docs do.

### Frame pacing

The Core Animation present doesn't block on vsync, so windowed mode would
spin at thousands of fps. After presenting, the loop sleeps off the remainder
of the 16.6 ms budget (`nanosleep`). Headless mode skips the sleep entirely —
its synthetic clock already guarantees correct simulation, so it runs as fast
as the CPU allows. (A vsync-locked present would obsolete the sleep; that's a
backend upgrade that wouldn't touch the loop.)
