// Absurd Engine — platform/platform.h
// The platform abstraction. This is the ONLY seam between the engine and the
// operating system, and it is intentionally tiny — three virtual calls:
//
//   pump(input)   — drain OS events, update Input, set quit_requested
//   present(fb)   — get the framebuffer's pixels onto the screen
//   now()         — monotonic time in seconds
//
// Everything else in the engine (renderer, ECS, game loop, font, screenshots)
// is pure portable C++. Porting Absurd to a new OS means implementing these
// three functions (~150 lines of Cocoa on macOS; would be similar with Win32
// or X11/Wayland+shm).
//
// Backends:
//   * macOS  — native Cocoa window (platform_macos.mm). No SDL/GLFW because
//              the machine of record has neither, and "from scratch" should
//              mean it.
//   * headless — no window at all; present() is a no-op and now() is a
//              SYNTHETIC clock that advances exactly one frame per pump.
//              This makes headless runs deterministic (same frame count ->
//              same simulation state -> bit-identical screenshots), which is
//              what allows automated testing of rendering and gameplay.
//
// Backend selection is at runtime via PlatformConfig.headless, not compile
// time, so one binary serves both interactive play and CI.
#pragma once

#include "input.h"
#include "../gfx/framebuffer.h"

#include <memory>

namespace absurd {

struct PlatformConfig {
    const char* title = "Absurd";
    i32 width = 640;       // framebuffer (logical) resolution
    i32 height = 360;
    i32 window_scale = 2;  // window pixels per framebuffer pixel
    bool headless = false;
};

class Platform {
public:
    virtual ~Platform() = default;

    // Factory; picks the backend. Returns nullptr on failure.
    static std::unique_ptr<Platform> create(const PlatformConfig& config);

    virtual void pump(Input& input) = 0;
    virtual void present(const Framebuffer& fb) = 0;
    virtual f64 now() = 0;
};

// Implemented per backend; wired up by Platform::create.
std::unique_ptr<Platform> create_headless_platform(const PlatformConfig&);
#ifdef __APPLE__
std::unique_ptr<Platform> create_macos_platform(const PlatformConfig&);
#endif

} // namespace absurd
