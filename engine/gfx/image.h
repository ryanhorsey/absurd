// Absurd Engine — gfx/image.h
// Screenshot output. Two formats:
//  * PPM (P6)  — 10 lines of code, useful for piping into other tools.
//  * PNG       — written FROM SCRATCH, no zlib. PNG's deflate stream permits
//                "stored" (uncompressed) blocks, so a valid PNG only needs
//                the container format plus CRC32/Adler32 checksums. Files are
//                ~as large as raw pixels, which is irrelevant for screenshots
//                and debugging dumps, and it keeps the zero-dependency rule.
//
// Why does a game engine ship an image *writer* before a *loader*? Because
// Absurd's primary art pipeline is procedural (shapes + font), and the
// screenshot path is what makes headless testing of the renderer possible:
// render a frame, write a PNG, and a human (or a test) inspects it.
#pragma once

#include "framebuffer.h"

namespace absurd::image {

bool write_ppm(const char* path, const Framebuffer& fb);
bool write_png(const char* path, const Framebuffer& fb);

} // namespace absurd::image
