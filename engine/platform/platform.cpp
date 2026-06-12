#include "platform.h"
#include "../core/log.h"

namespace absurd {

std::unique_ptr<Platform> Platform::create(const PlatformConfig& config) {
    if (config.headless) {
        ABSURD_INFO("platform: headless %dx%d", config.width, config.height);
        return create_headless_platform(config);
    }
    if (config.use_sdl) {
#ifdef ABSURD_HAS_SDL
        ABSURD_INFO("platform: SDL window %dx%d (x%d)", config.width,
                    config.height, config.window_scale);
        return create_sdl_platform(config);
#else
        // Fail loudly rather than silently falling back to the native
        // backend: the user asked for something specific and didn't get it.
        // A silent fallback would "work" right up until they wonder why
        // their SDL-only fix changes nothing.
        ABSURD_ERROR("platform: --sdl requested but this binary was built "
                     "without SDL3 (install it, e.g. `brew install sdl3 "
                     "pkgconf`, and rebuild)");
        return nullptr;
#endif
    }
#ifdef __APPLE__
    ABSURD_INFO("platform: macOS window %dx%d (x%d)", config.width, config.height,
                config.window_scale);
    return create_macos_platform(config);
#else
    ABSURD_WARN("platform: no native backend for this OS, falling back to headless");
    return create_headless_platform(config);
#endif
}

} // namespace absurd
