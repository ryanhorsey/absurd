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
three calls; the macOS backend does it in ~200 lines, and Win32 or X11+shm
ports would be similar. Backend choice is **runtime** (`--headless` flag),
not a build flavor: one binary plays windowed and runs in CI.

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
