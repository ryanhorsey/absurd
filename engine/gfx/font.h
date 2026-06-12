// Absurd Engine — gfx/font.h
// Text rendering via an embedded 5x7 bitmap font.
//
// Why a hand-drawn bitmap font instead of TTF loading?
//  * Zero dependencies — parsing TrueType (or even bundling stb_truetype)
//    would be the single largest piece of code in the engine, dwarfing the
//    renderer it serves.
//  * A 5x7 grid font scaled by integer factors gives crisp, even pixels that
//    match the engine's software-rendered look.
//  * The entire font is ~450 bytes of data compiled into the binary; there is
//    no asset file to lose.
// Coverage: printable ASCII 32..95 (punctuation, digits, uppercase).
// Lowercase letters are mapped to uppercase; anything else draws a box.
#pragma once

#include "framebuffer.h"

namespace absurd::font {

inline constexpr i32 GLYPH_W = 5;
inline constexpr i32 GLYPH_H = 7;
inline constexpr i32 ADVANCE = GLYPH_W + 1; // 1px spacing between glyphs

// Returns 7 bytes, one per row; bit 4 is the leftmost pixel.
const u8* glyph(char c);

void draw_char(Framebuffer& fb, Vec2 pos, char c, Color color, i32 scale = 1);
void draw_text(Framebuffer& fb, Vec2 pos, const char* text, Color color, i32 scale = 1);

// Pixel width of the string at the given scale (for centering UI text).
i32 measure(const char* text, i32 scale = 1);

} // namespace absurd::font
