# Absurd — Extending the Engine

Recipes for the most common changes, then the roadmap of features Absurd
deliberately lacks and how to add each without fighting the architecture.

## Recipes

### Add a component + system
Components are plain structs — define one, no registration needed:

```cpp
struct Health { i32 hp = 3; };
reg.add<Health>(e, {5});
```

A "system" is any function with a view. Call it from your game's `update()`
in the order you choose:

```cpp
void sys_damage() {
    reg_.view<Health>([&](Entity e, Health& h) {
        if (h.hp <= 0) reg_.destroy(e);
    });
}
```

Rules to respect: rarest component first in the view; never depend on
iteration order; only `update`-called systems may mutate state.

### Add a key
1. Add the enum value in `platform/input.h`.
2. Map the OS keycode in each windowed backend: `translate_keycode`
   (`platform_macos.mm`) and `translate_scancode` (`platform_sdl.cpp`).
That's the whole change.

### Add a platform backend (Win32 / X11 / Wayland / web)
Implement three functions in one new file and add a case to
`Platform::create`. `platform_sdl.cpp` is the model to copy — it's the
newest backend and shows the whole recipe end to end, including optional
detection in the Makefile:
* `pump` — translate native key events via `Input::on_key`, set
  `quit_requested` on window close.
* `present` — get 32-bit RGBA pixels on screen: `StretchDIBits` (Win32),
  `XPutImage`/shm (X11), `wl_shm` buffer (Wayland), `putImageData`/texture
  upload (web via WASM).
* `now` — any monotonic clock.
Keep the headless backend untouched; it's the test bed for everything else.

### Change resolution / scale
`EngineConfig.platform.{width,height,window_scale}` in the game's `main`.
The framebuffer is the logical resolution; the window is `scale×` larger with
nearest-neighbor magnification.

## The roadmap (features intentionally absent)

### Sprites & image loading
The renderer only draws shapes and text. The natural additions, in order:
1. A `Sprite` = framebuffer-like pixel rectangle + a `blit(fb, sprite, pos)`
   that loops rows through `Framebuffer::set` (alpha comes free).
2. A loader. Two honest options: **QOI** (the Quite OK Image format — ~60
   lines to decode, in keeping with zero-deps) or BMP (uncompressed, ~80
   lines). PNG *reading* — unlike writing — requires full inflate; that's the
   moment to either write ~300 lines of inflate or admit a dependency.

### Audio
The biggest missing subsystem. Shape it like the renderer: a pure mixer
(mix N playing sounds into an f32 buffer) plus one platform call. On macOS
the backend is an `AudioUnit`/`AVAudioSourceNode` render callback pulling
from a lock-free ring buffer the mixer fills. Keep the mixer OS-free and it
stays headless-testable (assert on mixed samples exactly like screenshots).

### Render interpolation
The loop already passes `alpha`. To use it: keep `prev_pos` in `Transform`
(copied at the top of each update), draw at `lerp(prev_pos, pos, alpha)`.
Worth doing the day the simulation rate and display rate diverge (e.g. 30 Hz
sim, 120 Hz display).

### Text beyond ASCII / proportional fonts
The 5×7 font is a 64-entry table. Proportional width = store per-glyph
advance. Unicode = a real font stack; that's a dependency decision, not an
engine change.

### Spatial partitioning
Collision in the demo is brute force. Past a few hundred colliders, add a
uniform grid (hash cell → entity list, rebuilt per frame — ~50 lines). Skip
quadtrees; for uniformly-sized 2D objects a grid is simpler and faster.

### Threading
The engine is single-threaded on purpose (determinism + debuggability). The
safe first cut, if ever needed, is *data* parallelism inside one system (split
a view's dense array across threads), never concurrent systems — component
pools are not synchronized and shouldn't become so.

### Scenes / serialization
Component type IDs are assigned on first touch, so they're not stable across
runs. Before saving entities to disk, replace `detail::type_id` with explicit
registration (name → id) so files survive recompilation. This is the one
piece of the ECS that was simplified in a way serialization will eventually
have to undo.

### GPU rendering
The escape hatch if CPU fill rate ever binds: keep the entire `raster`/`font`
API and the framebuffer, and change only `present` to upload the buffer as a
texture. The SDL backend already does exactly this (`SDL_UpdateTexture` into
a streaming texture); a native version would be Metal/`MTKView` on macOS. That converts the renderer's cost profile
from "CPU writes + CPU composite" to "CPU writes + one texture upload" and is
typically enough for any 2D game. Full GPU rasterization (geometry in vertex
buffers) is a rewrite of `gfx/`, not an extension — by then you've outgrown
Absurd's premise, which is the correct way to leave.
