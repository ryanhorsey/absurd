// Absurd Engine — gfx/framebuffer.h
// The framebuffer is THE central artifact of Absurd's renderer: a plain
// CPU-side array of RGBA pixels, row-major, top-left origin.
//
// Architecture decision: software rendering.
// Absurd deliberately rasterizes on the CPU instead of driving a GPU API.
//   1. Education — every pixel on screen is produced by code you can step
//      through in a debugger. No driver black box.
//   2. Portability — the renderer has zero platform dependencies. Platform
//      backends only need to do one thing: blit this buffer to a window.
//   3. Determinism — the same inputs produce bit-identical frames everywhere,
//      so headless tests can assert on actual pixels.
// The cost is fill-rate: this is fine for 2D at sub-1080p resolutions, and
// would be the first thing to replace if Absurd ever went 3D.
//
// Coordinate system: x grows right, y grows DOWN (top-left origin), matching
// how windowing systems and image formats store pixels. Games that prefer
// y-up can flip in their own camera transform.
#pragma once

#include "color.h"

#include <vector>

namespace absurd {

class Framebuffer {
public:
    Framebuffer(i32 width, i32 height)
        : width_(width), height_(height), pixels_((usize)width * height) {}

    i32 width() const { return width_; }
    i32 height() const { return height_; }
    Vec2 size() const { return {(f32)width_, (f32)height_}; }

    // Raw access for the platform blit and the image writer.
    const Color* data() const { return pixels_.data(); }
    Color* data() { return pixels_.data(); }

    void clear(Color c) {
        for (auto& p : pixels_) p = c;
    }

    // Bounds-checked single-pixel write with alpha blending. This is the
    // bottom of the entire rendering stack — every shape funnels into here
    // (or into row-fill fast paths that replicate this logic).
    void set(i32 x, i32 y, Color c) {
        if ((u32)x >= (u32)width_ || (u32)y >= (u32)height_) return;
        Color& dst = pixels_[(usize)y * width_ + x];
        dst = blend(dst, c);
    }

    Color get(i32 x, i32 y) const {
        if ((u32)x >= (u32)width_ || (u32)y >= (u32)height_) return {};
        return pixels_[(usize)y * width_ + x];
    }

private:
    i32 width_, height_;
    std::vector<Color> pixels_;
};

} // namespace absurd
