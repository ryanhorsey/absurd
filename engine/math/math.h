// Absurd Engine — math/math.h
// 2D math toolkit: Vec2, Rect, scalar helpers, and a deterministic RNG.
//
// Design notes:
//  * Everything is header-only and constexpr-friendly. Math types are tiny
//    value types; forcing them through a .cpp would only hurt inlining.
//  * f32 everywhere. A 2D engine gains nothing from doubles, and f32 keeps
//    Vec2 at 8 bytes — two per cache line slot in component arrays.
//  * The RNG is xorshift64*, NOT std::mt19937. Reasons: it's 8 bytes of state
//    (mt19937 is ~2.5 KB), trivially seedable per-system, and identical on
//    every platform/compiler, which keeps headless test renders reproducible.
#pragma once

#include "../core/types.h"

#include <cmath>

namespace absurd {

inline constexpr f32 PI     = 3.14159265358979323846f;
inline constexpr f32 TWO_PI = 6.28318530717958647692f;

template <typename T> constexpr T min(T a, T b) { return a < b ? a : b; }
template <typename T> constexpr T max(T a, T b) { return a > b ? a : b; }
template <typename T> constexpr T clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
constexpr f32 lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }

// Wraps v into [0, range). Used for screen wrap-around and angle normalization.
inline f32 wrap(f32 v, f32 range) {
    f32 m = std::fmod(v, range);
    return m < 0 ? m + range : m;
}

struct Vec2 {
    f32 x = 0, y = 0;

    constexpr Vec2() = default;
    constexpr Vec2(f32 x_, f32 y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(f32 s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(f32 s) const { return {x / s, y / s}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }

    Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(f32 s) { x *= s; y *= s; return *this; }

    constexpr f32 dot(Vec2 o) const { return x * o.x + y * o.y; }
    // 2D "cross product": z-component of the 3D cross. Sign tells you which
    // side of `this` the vector `o` lies on — used for triangle winding.
    constexpr f32 cross(Vec2 o) const { return x * o.y - y * o.x; }

    f32 length() const { return std::sqrt(x * x + y * y); }
    constexpr f32 length_sq() const { return x * x + y * y; }

    Vec2 normalized() const {
        f32 len = length();
        return len > 1e-8f ? Vec2{x / len, y / len} : Vec2{0, 0};
    }

    // Rotation by angle (radians). We use explicit rotate instead of carrying
    // a full 3x3 matrix type: in a 2D engine, rotation + translation covers
    // nearly every transform, and skipping matrices keeps the API honest
    // about what it actually does.
    Vec2 rotated(f32 angle) const {
        f32 c = std::cos(angle), s = std::sin(angle);
        return {x * c - y * s, x * s + y * c};
    }

    static Vec2 from_angle(f32 angle) { return {std::cos(angle), std::sin(angle)}; }
};

constexpr Vec2 operator*(f32 s, Vec2 v) { return {v.x * s, v.y * s}; }

inline Vec2 lerp(Vec2 a, Vec2 b, f32 t) { return {lerp(a.x, b.x, t), lerp(a.y, b.y, t)}; }

struct Rect {
    f32 x = 0, y = 0, w = 0, h = 0;

    constexpr bool contains(Vec2 p) const {
        return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h;
    }
    constexpr bool overlaps(const Rect& o) const {
        return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h;
    }
};

inline bool circles_overlap(Vec2 a, f32 ra, Vec2 b, f32 rb) {
    f32 r = ra + rb;
    return (a - b).length_sq() < r * r;
}

// xorshift64* — small, fast, deterministic across platforms.
struct Rng {
    u64 state = 0x9E3779B97F4A7C15ull;

    explicit Rng(u64 seed = 0x9E3779B97F4A7C15ull) : state(seed ? seed : 1) {}

    u64 next_u64() {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return state * 0x2545F4914F6CDD1Dull;
    }

    // [0, 1)
    f32 next_f32() { return (f32)(next_u64() >> 40) / (f32)(1ull << 24); }
    f32 range(f32 lo, f32 hi) { return lo + next_f32() * (hi - lo); }
    i32 range_i32(i32 lo, i32 hi) { return lo + (i32)(next_u64() % (u64)(hi - lo + 1)); }
    Vec2 unit_vec() { return Vec2::from_angle(range(0, TWO_PI)); }
};

} // namespace absurd
