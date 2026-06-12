# Absurd — The Renderer

Everything Absurd draws is produced by CPU code writing bytes into an array.
This doc explains the full stack: the framebuffer, blending, each
rasterization algorithm, the font, and the PNG writer.

## The framebuffer (`gfx/framebuffer.h`)

A `Framebuffer` is `width × height` `Color` structs (4 bytes each: R,G,B,A) in
a `std::vector`, row-major, **top-left origin, y grows down**. Y-down matches
how every window system and image format stores pixels, so present and
screenshot are straight memcpys; games preferring y-up can flip in their own
camera math.

The bottom of the entire rendering stack is one function:

```cpp
void set(i32 x, i32 y, Color c) {
    if ((u32)x >= (u32)width_ || (u32)y >= (u32)height_) return;
    Color& dst = pixels_[y * width_ + x];
    dst = blend(dst, c);
}
```

Two things to notice:

* **Bounds checking via unsigned compare**: casting a negative `x` to `u32`
  makes it huge, so one compare per axis rejects both `< 0` and `>= size`.
  Clipping therefore happens per-pixel at the bottom rather than per-shape at
  the top — simpler, and fast enough at this resolution.
* **Blending always happens here**, so every shape automatically supports
  translucency.

## Color and blending (`gfx/color.h`)

`Color` is four named bytes, *not* a packed `u32` — a packed `0xRRGGBBAA`
would be stored A,B,G,R in memory on little-endian machines and force
swizzles at every boundary (PNG writer, Cocoa present). Named bytes make
memory order the format.

Alpha is **straight (non-premultiplied)**; `blend` is integer src-over:

```
out = (src*a + dst*(255-a) + 127) / 255      // +127 → round, not truncate
```

with early-outs for a=0 and a=255 (the overwhelmingly common case).

## Rasterization (`gfx/raster.cpp`)

Free functions over a `Framebuffer`, so the buffer stays a dumb container and
the rasterizer is a swappable layer.

### Lines — Bresenham
Walks one pixel at a time along the major axis, keeping an integer error
term that says when to step the minor axis. No floats in the loop, no gaps,
endpoint-exact, symmetric. The version used is the modern dual-axis
formulation (`err = dx + dy` with `dy` negative) that handles all octants in
one loop instead of eight cases.

### Circles — midpoint (outline) and row spans (fill)
The outline uses the midpoint circle algorithm: rasterize one octant with an
integer error term, mirror the other seven. The fill is different — it solves
`half = √(r² − dy²)` per row and fills the span. Why not reuse midpoint with
horizontal fills? Because midpoint visits some rows twice, and with a
translucent color, blending a pixel twice visibly double-darkens it. The
span fill touches each pixel exactly once. ("Each pixel exactly once" is a
rule worth keeping in any renderer with blending.)

### Triangles — edge functions
A pixel center is inside a triangle iff it is on the same side of all three
edges. For each edge AB and point P, the *edge function*
`cross(B−A, P−A)` is positive on one side, negative on the other, zero on
the line. The rasterizer normalizes winding (flips two vertices if the
signed area is negative), then tests all pixels in the clipped bounding box.

Chosen over classic scanline rasterization because it has **no special
cases** — no flat-top/flat-bottom split, no edge sorting, no degenerate-slope
handling — which makes it verifiable by reading. It does more arithmetic per
pixel; that trade is correct at this scale (and is, incidentally, the same
math GPUs use, massively parallelized).

Convex polygons are fan-triangulated from vertex 0. Outlines are line loops.

## The font (`gfx/font.cpp`)

A hand-drawn 5×7 bitmap font: 64 glyphs (ASCII 32–95: punctuation, digits,
uppercase) at 7 bytes each — ~450 bytes of data compiled into the binary.
Each glyph row is one byte, bit 4 = leftmost column:

```cpp
{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // 'A'      .###.
                                      //          #...#
                                      //          #...#
                                      //          #####
                                      //          #...#  ...
```

Lowercase maps to uppercase; unknown characters draw a box (visible, not
silent). Scaling is integer-only — each font pixel becomes a `scale×scale`
block — which keeps text crisp and matches the engine's pixel aesthetic.

Why not TrueType? Parsing TTF (or vendoring stb_truetype) would be more code
than the entire rest of the renderer, for a capability (smooth scalable text)
the engine doesn't need.

## Screenshots: writing PNG with no zlib (`gfx/image.cpp`)

The headless workflow needs an image format that tools can open. PNG normally
implies zlib — but the deflate format (RFC 1951) includes **stored blocks**:
chunks of up to 65,535 raw bytes with a 5-byte header and no compression. A
PNG built from stored blocks is fully standard; it's just as big as the raw
pixels. For debug screenshots, that's irrelevant.

What the writer actually has to implement:

1. **Chunk framing** — `length | type | data | CRC32(type+data)`, lengths
   big-endian. CRC32 is ~15 lines with a generated table.
2. **IHDR** — dimensions, bit depth 8, color type 6 (RGBA): exactly our
   framebuffer layout, so pixels need no conversion.
3. **Scanline filters** — PNG prefixes every row with a filter byte; filters
   exist to help compression, so with no compression, filter 0 ("None") is
   both simplest and optimal.
4. **The zlib wrapper** — 2 header bytes (`0x78 0x01`), the stored blocks,
   then an Adler-32 of the *uncompressed* data (~6 lines).

Total: ~120 lines for standards-compliant PNG output. There is also a 10-line
PPM writer for piping into other tools.

## Performance reality check

At 640×360, a frame is 230K pixels ≈ 0.9 MB. A clear plus typical game
drawing is a fraction of a millisecond of the 16.6 ms budget; the demo's
frame cost is dominated by nothing — it idles. The design would stop scaling
around full-HD with heavy overdraw or per-pixel effects; the upgrade path
(documented in `extending.md`) is to keep the entire API and reimplement
`raster::*` over a GPU, or simply upload the framebuffer as a texture — the
platform seam already treats presentation as "here are pixels".
