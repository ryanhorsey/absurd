// Absurd Engine — gfx/color.h
// One pixel format engine-wide: 8-bit straight-alpha RGBA, stored as 4 bytes
// in R,G,B,A memory order.
//
// Why straight (non-premultiplied) alpha? Premultiplied is faster for layered
// compositing, but straight alpha is what every image editor and file format
// hands you, and a 2D engine that mostly draws opaque shapes plus the
// occasional fading particle doesn't earn the conversion complexity.
//
// Why a struct of bytes and not a packed u32? Byte order. On little-endian
// ARM/x86, a u32 0xRRGGBBAA would be laid out A,B,G,R in memory and we'd be
// swizzling at every platform boundary. Four named bytes are unambiguous.
#pragma once

#include "../core/types.h"
#include "../math/math.h"

namespace absurd {

struct Color {
    u8 r = 0, g = 0, b = 0, a = 255;

    constexpr Color() = default;
    constexpr Color(u8 r_, u8 g_, u8 b_, u8 a_ = 255) : r(r_), g(g_), b(b_), a(a_) {}

    constexpr Color with_alpha(u8 a_) const { return {r, g, b, a_}; }

    // Scale brightness, e.g. fading particles. t in [0,1].
    Color scaled(f32 t) const {
        t = clamp(t, 0.0f, 1.0f);
        return {(u8)(r * t), (u8)(g * t), (u8)(b * t), a};
    }
};

inline Color lerp(Color a, Color b, f32 t) {
    return {(u8)lerp((f32)a.r, (f32)b.r, t), (u8)lerp((f32)a.g, (f32)b.g, t),
            (u8)lerp((f32)a.b, (f32)b.b, t), (u8)lerp((f32)a.a, (f32)b.a, t)};
}

// src-over blend of src onto dst, integer-only.
// The +127 makes the /255 round-to-nearest instead of truncate.
inline Color blend(Color dst, Color src) {
    if (src.a == 255) return src;
    if (src.a == 0) return dst;
    u32 sa = src.a, da = 255 - sa;
    return {(u8)((src.r * sa + dst.r * da + 127) / 255),
            (u8)((src.g * sa + dst.g * da + 127) / 255),
            (u8)((src.b * sa + dst.b * da + 127) / 255),
            (u8)max<u32>(dst.a, src.a)};
}

namespace colors {
inline constexpr Color BLACK   {0, 0, 0};
inline constexpr Color WHITE   {255, 255, 255};
inline constexpr Color RED     {230, 60, 50};
inline constexpr Color GREEN   {70, 200, 90};
inline constexpr Color BLUE    {60, 120, 230};
inline constexpr Color YELLOW  {240, 210, 60};
inline constexpr Color CYAN    {70, 210, 220};
inline constexpr Color MAGENTA {220, 70, 200};
inline constexpr Color ORANGE  {240, 140, 40};
inline constexpr Color GRAY    {128, 128, 128};
} // namespace colors

} // namespace absurd
