#include "engine.h"

#include <ctime>

namespace absurd {

namespace {
// Cap on how much real time one displayed frame may inject into the
// simulation accumulator. 0.25s = at most 15 catch-up updates after a hitch;
// beyond that the game visibly slows down instead of death-spiraling.
constexpr f64 MAX_FRAME_TIME = 0.25;

void sleep_seconds(f64 s) {
    if (s <= 0) return;
    timespec ts;
    ts.tv_sec = (time_t)s;
    ts.tv_nsec = (long)((s - (f64)ts.tv_sec) * 1e9);
    nanosleep(&ts, nullptr);
}
} // namespace

Engine::Engine(const EngineConfig& config)
    : config_(config),
      platform_(Platform::create(config.platform)),
      fb_(config.platform.width, config.platform.height) {}

int Engine::run(Game& game) {
    if (!platform_) {
        ABSURD_ERROR("engine: no platform backend, aborting");
        return 1;
    }

    ABSURD_INFO("engine: starting (fixed dt %.4fs, %dx%d)", config_.fixed_dt,
                fb_.width(), fb_.height());
    game.init(*this);

    const f64 dt = config_.fixed_dt;
    f64 prev = platform_->now();
    f64 accumulator = 0;

    while (!quit_) {
        platform_->pump(input_);
        if (input_.quit_requested) break;

        f64 now = platform_->now();
        f64 frame_time = min(now - prev, MAX_FRAME_TIME);
        prev = now;
        accumulator += frame_time;

        while (accumulator >= dt) {
            game.update(*this, (f32)dt);
            accumulator -= dt;
            sim_time_ += dt;
            if (quit_) break;
        }

        game.render(*this, fb_, (f32)(accumulator / dt));
        platform_->present(fb_);
        frame_++;

        if (config_.max_frames >= 0 && (i64)frame_ >= config_.max_frames) break;

        // Frame pacing: without vsync (our Core Animation present doesn't
        // block), the loop would spin at thousands of fps. Sleep off the
        // remainder of the frame budget. In headless mode now() is synthetic
        // and doesn't advance within a frame, so this sleeps zero — headless
        // runs as fast as the CPU allows.
        f64 elapsed = platform_->now() - now;
        if (config_.platform.headless) elapsed = dt; // never sleep headless
        sleep_seconds(dt - elapsed);
    }

    ABSURD_INFO("engine: shut down after %llu frames (%.1fs simulated)",
                (unsigned long long)frame_, sim_time_);
    return 0;
}

} // namespace absurd
