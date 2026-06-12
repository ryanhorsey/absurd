// Absurd Engine — headless platform backend.
//
// The clock is synthetic: it advances by exactly one 60Hz frame per pump()
// regardless of wall time. Combined with the engine's fixed timestep, a
// headless run is fully deterministic — frame N of a given build is always
// the same image. Real-time pacing would make tests flaky and slow; synthetic
// time makes a 600-frame simulation run in milliseconds.
#include "platform.h"

namespace absurd {

namespace {

class HeadlessPlatform final : public Platform {
public:
    explicit HeadlessPlatform(const PlatformConfig&) {}

    void pump(Input& input) override {
        input.begin_frame();
        time_ += 1.0 / 60.0;
    }

    void present(const Framebuffer&) override {
        // Nothing to show it on. Games capture frames via image::write_png.
    }

    f64 now() override { return time_; }

private:
    f64 time_ = 0.0;
};

} // namespace

std::unique_ptr<Platform> create_headless_platform(const PlatformConfig& config) {
    return std::make_unique<HeadlessPlatform>(config);
}

} // namespace absurd
