// Absurd Engine — engine.h
// The conductor: owns the platform, the framebuffer, the input snapshot, and
// the main loop. Games implement the Game interface and call Engine::run.
//
// ── The fixed-timestep loop ─────────────────────────────────────────────────
// Absurd uses the canonical fixed-update / variable-render loop:
//
//     accumulator += frame_time
//     while (accumulator >= dt):  game.update(dt)      // dt is ALWAYS 1/60
//     game.render(alpha = accumulator / dt)
//
// Why fixed dt instead of passing real frame time to update()?
//   * Determinism — same inputs always produce the same simulation. Physics
//     doesn't explode on a slow frame, and headless replays are exact.
//   * Stability — integration (pos += vel*dt) accumulates error differently
//     for different dt; fixing dt fixes the behavior.
// The leftover fraction of a step is exposed to render() as `alpha` so games
// can interpolate drawn positions between the previous and current simulation
// state for smoothness. Using alpha is optional; at 60Hz sim + 60Hz display
// ignoring it is fine (the demo ignores it; docs/game-loop.md discusses it).
//
// The accumulated frame time is clamped (MAX_FRAME_TIME) to avoid the
// "spiral of death": if updates ever take longer than real time (or the app
// is suspended), an unclamped accumulator would demand ever more catch-up
// updates per frame, each making the next frame later.
//
// ── Update/render split ─────────────────────────────────────────────────────
// update() may run 0..N times per displayed frame and must touch ONLY
// simulation state. render() runs exactly once per displayed frame and must
// not mutate simulation state. The engine can't enforce this in C++, so it's
// a documented contract instead.
#pragma once

#include "core/log.h"
#include "gfx/framebuffer.h"
#include "platform/platform.h"

namespace absurd {

class Engine;

class Game {
public:
    virtual ~Game() = default;
    virtual void init(Engine&) {}
    virtual void update(Engine&, f32 dt) = 0;
    virtual void render(Engine&, Framebuffer& fb, f32 alpha) = 0;
};

struct EngineConfig {
    PlatformConfig platform;
    f64 fixed_dt = 1.0 / 60.0;
    // Headless runs: stop after this many rendered frames (-1 = run forever).
    i64 max_frames = -1;
};

class Engine {
public:
    explicit Engine(const EngineConfig& config);

    // Runs the main loop until quit. Returns a process exit code.
    int run(Game& game);

    Framebuffer& framebuffer() { return fb_; }
    const Input& input() const { return input_; }
    void quit() { quit_ = true; }

    f64 sim_time() const { return sim_time_; }   // total simulated seconds
    u64 frame() const { return frame_; }          // rendered frame counter
    const EngineConfig& config() const { return config_; }

private:
    EngineConfig config_;
    std::unique_ptr<Platform> platform_;
    Framebuffer fb_;
    Input input_;
    bool quit_ = false;
    f64 sim_time_ = 0;
    u64 frame_ = 0;
};

} // namespace absurd
