#include "raster.h"

#include <cmath>

namespace absurd::raster {

// Bresenham's line algorithm: walks the major axis one pixel at a time,
// accumulating integer error to decide when to step the minor axis. No
// floats in the loop, no gaps, and symmetric (line(a,b) == line(b,a)).
void line(Framebuffer& fb, Vec2 a, Vec2 b, Color c) {
    i32 x0 = (i32)std::lround(a.x), y0 = (i32)std::lround(a.y);
    i32 x1 = (i32)std::lround(b.x), y1 = (i32)std::lround(b.y);

    i32 dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    i32 dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    i32 err = dx + dy;

    for (;;) {
        fb.set(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        i32 e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void rect_fill(Framebuffer& fb, const Rect& r, Color c) {
    i32 x0 = max(0, (i32)std::lround(r.x));
    i32 y0 = max(0, (i32)std::lround(r.y));
    i32 x1 = min(fb.width(), (i32)std::lround(r.x + r.w));
    i32 y1 = min(fb.height(), (i32)std::lround(r.y + r.h));
    for (i32 y = y0; y < y1; y++)
        for (i32 x = x0; x < x1; x++)
            fb.set(x, y, c);
}

void rect_outline(Framebuffer& fb, const Rect& r, Color c) {
    Vec2 tl{r.x, r.y}, tr{r.x + r.w - 1, r.y};
    Vec2 bl{r.x, r.y + r.h - 1}, br{r.x + r.w - 1, r.y + r.h - 1};
    line(fb, tl, tr, c);
    line(fb, tr, br, c);
    line(fb, br, bl, c);
    line(fb, bl, tl, c);
}

// Fill by horizontal spans: for each row intersecting the circle, solve
// x² = r² - y² for the span width. Simpler than midpoint-with-fills and
// touches each pixel exactly once (which matters: blending a pixel twice
// with a translucent color would double-darken it).
void circle_fill(Framebuffer& fb, Vec2 center, f32 radius, Color c) {
    i32 cx = (i32)std::lround(center.x), cy = (i32)std::lround(center.y);
    i32 r = (i32)std::lround(radius);
    for (i32 dy = -r; dy <= r; dy++) {
        i32 half = (i32)std::lround(std::sqrt((f32)(r * r - dy * dy)));
        for (i32 dx = -half; dx <= half; dx++)
            fb.set(cx + dx, cy + dy, c);
    }
}

// Midpoint circle algorithm: rasterize one octant with integer error
// tracking, mirror to the other seven.
void circle_outline(Framebuffer& fb, Vec2 center, f32 radius, Color c) {
    i32 cx = (i32)std::lround(center.x), cy = (i32)std::lround(center.y);
    i32 r = (i32)std::lround(radius);
    if (r <= 0) { fb.set(cx, cy, c); return; }

    i32 x = r, y = 0, err = 1 - r;
    while (x >= y) {
        fb.set(cx + x, cy + y, c); fb.set(cx - x, cy + y, c);
        fb.set(cx + x, cy - y, c); fb.set(cx - x, cy - y, c);
        fb.set(cx + y, cy + x, c); fb.set(cx - y, cy + x, c);
        fb.set(cx + y, cy - x, c); fb.set(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

// Edge-function triangle rasterization: a pixel is inside the triangle iff
// it's on the same side of all three edges. We compute the signed area
// ("edge function") of each edge vs. the pixel center and test signs.
// This is the same math GPUs use, minus the parallelism — chosen over
// scanline rasterization because it has no special cases (flat tops,
// degenerate edges) and is easy to verify by reading.
void triangle_fill(Framebuffer& fb, Vec2 a, Vec2 b, Vec2 c, Color col) {
    // Bounding box clipped to the framebuffer.
    i32 minx = max(0, (i32)std::floor(min(a.x, min(b.x, c.x))));
    i32 miny = max(0, (i32)std::floor(min(a.y, min(b.y, c.y))));
    i32 maxx = min(fb.width() - 1, (i32)std::ceil(max(a.x, max(b.x, c.x))));
    i32 maxy = min(fb.height() - 1, (i32)std::ceil(max(a.y, max(b.y, c.y))));

    f32 area = (b - a).cross(c - a);
    if (std::fabs(area) < 1e-6f) return; // degenerate
    // Normalize winding so the inside test is always ">= 0".
    if (area < 0) { Vec2 tmp = b; b = c; c = tmp; }

    for (i32 y = miny; y <= maxy; y++) {
        for (i32 x = minx; x <= maxx; x++) {
            Vec2 p{(f32)x + 0.5f, (f32)y + 0.5f}; // sample at pixel center
            f32 w0 = (c - b).cross(p - b);
            f32 w1 = (a - c).cross(p - c);
            f32 w2 = (b - a).cross(p - a);
            if (w0 >= 0 && w1 >= 0 && w2 >= 0) fb.set(x, y, col);
        }
    }
}

void polyline(Framebuffer& fb, const Vec2* pts, usize count, Color c, bool closed) {
    if (count < 2) return;
    for (usize i = 0; i + 1 < count; i++) line(fb, pts[i], pts[i + 1], c);
    if (closed) line(fb, pts[count - 1], pts[0], c);
}

void polygon_fill(Framebuffer& fb, const Vec2* pts, usize count, Color c) {
    for (usize i = 1; i + 1 < count; i++)
        triangle_fill(fb, pts[0], pts[i], pts[i + 1], c);
}

} // namespace absurd::raster
