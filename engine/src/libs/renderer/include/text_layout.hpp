#pragma once

#include <cstdint>
#include <vector>

namespace storm::render
{
// A glyph of a laid-out text: its rectangle (px, y down) and its place in the font's texture.
struct GlyphQuad
{
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    float u1 = 0, v1 = 0, u2 = 0, v2 = 0;
};

// One line in the font's own size, its first glyph at x 0, its top at y 0.
struct LaidOutText
{
    std::vector<GlyphQuad> glyphs;
    float width = 0, height = 0;
};

// The largest level of a texture, or one made by code: RGBA8, R first, rows from the top.
struct TextureImage
{
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
} // namespace storm::render
