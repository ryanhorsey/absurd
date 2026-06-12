#include "platform.h"
#include "../core/log.h"

namespace absurd {

std::unique_ptr<Platform> Platform::create(const PlatformConfig& config) {
    if (config.headless) {
        ABSURD_INFO("platform: headless %dx%d", config.width, config.height);
        return create_headless_platform(config);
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
