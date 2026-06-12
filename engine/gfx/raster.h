// Absurd Engine — gfx/raster.h
// Shape rasterization primitives. Free functions over a Framebuffer rather
// than methods on it: the framebuffer stays a dumb pixel container, and the
// rasterizer is a layer that could be swapped (e.g. for an SIMD or GPU
// implementation) without touching the buffer type.
//
// Algorithms used (all classics, all documented in docs/renderer.md):
//  * Lines      — Bresenham's integer midpoint algorithm
//  * Circles    — midpoint circle for outlines, per-row spans for fills
//  * Triangles  — edge-function (half-space) rasterization
//  * Polygons   — fan-triangulation for convex fills, line loop for outlines
#pragma once

#include "framebuffer.h"

namespace absurd::raster {

void line(Framebuffer& fb, Vec2 a, Vec2 b, Color c);
void rect_fill(Framebuffer& fb, const Rect& r, Color c);
void rect_outline(Framebuffer& fb, const Rect& r, Color c);
void circle_fill(Framebuffer& fb, Vec2 center, f32 radius, Color c);
void circle_outline(Framebuffer& fb, Vec2 center, f32 radius, Color c);
void triangle_fill(Framebuffer& fb, Vec2 a, Vec2 b, Vec2 c, Color col);

// Connects pts[i] -> pts[i+1], and pts[n-1] -> pts[0] if `closed`.
void polyline(Framebuffer& fb, const Vec2* pts, usize count, Color c, bool closed);

// Convex polygons only (fan triangulation from pts[0]).
void polygon_fill(Framebuffer& fb, const Vec2* pts, usize count, Color c);

} // namespace absurd::raster
