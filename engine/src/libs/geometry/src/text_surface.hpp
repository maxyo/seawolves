// The picture of a text on a model (scene_data::TextLocator): its lines set in the texture's rectangle, the glyphs'
// coverage and the relief they stand out with. Numbers only: no renderer.
#pragma once

#include <storm/scene_data/scene_data.hpp>
#include <text_layout.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace storm::geometry
{
using LayOutLine = std::function<render::LaidOutText(std::string_view)>;

// The glyphs of `text` ('\n' ends a line) in texels of the locator's texture, y down.
std::vector<render::GlyphQuad> SetText(std::string_view text, const scene_data::TextLocator &locator,
                                       const LayOutLine &lay_out);

// One channel of 0..1, rows from the top.
struct Coverage
{
    uint32_t width = 0, height = 0;
    std::vector<float> values;
};
Coverage DrawGlyphs(const std::vector<render::GlyphQuad> &glyphs, const Coverage &font, uint32_t width,
                    uint32_t height);

// The text's colour with the coverage in alpha, and the normal map of its relief (y along the texture's v).
render::TextureImage TextColour(const Coverage &coverage, uint32_t argb);
render::TextureImage TextNormals(const Coverage &coverage, const scene_data::TextLocator &locator);

// A part's colour texture in a hull's paint: the paint shaded by the texture's own luminance, laid over it by its
// alpha.
void PaintDecor(render::TextureImage &image, const std::array<uint8_t, 3> &color);
} // namespace storm::geometry
