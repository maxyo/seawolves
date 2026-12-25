#include "text_surface.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace storm::geometry
{
namespace
{
using render::GlyphQuad;
using render::LaidOutText;
using scene_data::TextLocator;

constexpr float kMargin = 4.0f; // texels kept free on every side of a fitted text

struct Block
{
    std::vector<LaidOutText> lines;
    float width = 1.0f, height = 1.0f;
};

Block Stack(std::vector<LaidOutText> lines)
{
    Block block;
    block.lines = std::move(lines);
    float height = 0.0f;
    for (const LaidOutText &line : block.lines)
    {
        block.width = std::max(block.width, line.width);
        height += line.height;
    }
    block.height = std::max(block.height, height);
    return block;
}

float FitScale(const Block &block, const TextLocator &locator)
{
    return std::min((float(locator.texture_width) - 2.0f * kMargin) / block.width,
                    (float(locator.texture_height) - 2.0f * kMargin) / block.height);
}

// The two lines of `text` broken at the space that leaves the longer one shortest; no lines without a space.
Block BrokenInTwo(std::string_view text, const LayOutLine &lay_out)
{
    Block best;
    for (size_t space = text.find(' '); space != std::string_view::npos; space = text.find(' ', space + 1))
    {
        const std::string_view first = text.substr(0, space), second = text.substr(space + 1);
        if (first.find_first_not_of(' ') == std::string_view::npos ||
            second.find_first_not_of(' ') == std::string_view::npos)
            continue;
        Block block = Stack({lay_out(first), lay_out(second)});
        if (best.lines.empty() || block.width < best.width)
            best = std::move(block);
    }
    return best;
}

float Sample(const Coverage &image, float x, float y)
{
    const float fx = std::clamp(x - 0.5f, 0.0f, float(image.width - 1)),
                fy = std::clamp(y - 0.5f, 0.0f, float(image.height - 1));
    const uint32_t x0 = uint32_t(fx), y0 = uint32_t(fy);
    const uint32_t x1 = std::min(x0 + 1, image.width - 1), y1 = std::min(y0 + 1, image.height - 1);
    const float tx = fx - float(x0), ty = fy - float(y0);
    const auto at = [&](uint32_t px, uint32_t py) { return image.values[size_t(py) * image.width + px]; };
    return std::lerp(std::lerp(at(x0, y0), at(x1, y0), tx), std::lerp(at(x0, y1), at(x1, y1), tx), ty);
}

// Smoothed over about `radius` texels: the slope of the letters' edges.
Coverage Bevelled(const Coverage &image, float radius)
{
    const int reach = int(std::ceil(radius));
    if (reach <= 0)
        return image;
    std::vector<float> weights(size_t(reach) + 1);
    float sum = 0.0f;
    for (int i = 0; i <= reach; ++i)
    {
        weights[size_t(i)] = std::max(0.0f, 1.0f - float(i) / (radius + 1.0f));
        sum += weights[size_t(i)] * (i == 0 ? 1.0f : 2.0f);
    }
    const auto pass = [&](const Coverage &from, int dx, int dy) {
        Coverage to{from.width, from.height, std::vector<float>(from.values.size())};
        for (int y = 0; y < int(from.height); ++y)
            for (int x = 0; x < int(from.width); ++x)
            {
                float value = 0.0f;
                for (int i = -reach; i <= reach; ++i)
                {
                    const int px = std::clamp(x + i * dx, 0, int(from.width) - 1),
                              py = std::clamp(y + i * dy, 0, int(from.height) - 1);
                    value += weights[size_t(std::abs(i))] * from.values[size_t(py) * from.width + size_t(px)];
                }
                to.values[size_t(y) * from.width + size_t(x)] = value / sum;
            }
        return to;
    };
    return pass(pass(image, 1, 0), 0, 1);
}

uint8_t Byte(float unit)
{
    return uint8_t(std::lround(std::clamp(unit, 0.0f, 1.0f) * 255.0f));
}
} // namespace

std::vector<GlyphQuad> SetText(std::string_view text, const TextLocator &locator, const LayOutLine &lay_out)
{
    std::vector<LaidOutText> lines;
    for (size_t start = 0; start <= text.size();)
    {
        const size_t end = std::min(text.find('\n', start), text.size());
        lines.push_back(lay_out(text.substr(start, end - start)));
        start = end + 1;
    }
    Block block = Stack(std::move(lines));
    float scale = locator.scale;
    if (locator.fit)
    {
        scale = FitScale(block, locator);
        const float lowest = (float(locator.texture_height) - 2.0f * kMargin) * locator.wrap_min_line_height;
        if (block.lines.size() == 1 && block.lines.front().height * scale < lowest)
            if (Block broken = BrokenInTwo(text, lay_out); !broken.lines.empty())
                if (const float larger = FitScale(broken, locator); larger > scale)
                {
                    block = std::move(broken);
                    scale = larger;
                }
    }
    const float margin = locator.fit ? kMargin : 0.0f;
    std::vector<GlyphQuad> glyphs;
    float top = std::max((float(locator.texture_height) - block.height * scale) * 0.5f, margin);
    for (const LaidOutText &line : block.lines)
    {
        const float room = std::max(float(locator.texture_width) - 2.0f * margin - line.width * scale, 0.0f);
        const float left = margin + (locator.align == TextLocator::Align::Left    ? 0.0f
                                     : locator.align == TextLocator::Align::Right ? room
                                                                                  : room * 0.5f);
        for (GlyphQuad glyph : line.glyphs)
        {
            glyph.x1 = left + glyph.x1 * scale;
            glyph.x2 = left + glyph.x2 * scale;
            glyph.y1 = top + glyph.y1 * scale;
            glyph.y2 = top + glyph.y2 * scale;
            glyphs.push_back(glyph);
        }
        top += line.height * scale;
    }
    return glyphs;
}

Coverage DrawGlyphs(const std::vector<GlyphQuad> &glyphs, const Coverage &font, uint32_t width, uint32_t height)
{
    Coverage out{width, height, std::vector<float>(size_t(width) * height)};
    if (font.width == 0 || font.height == 0)
        return out;
    for (const GlyphQuad &glyph : glyphs)
    {
        if (glyph.x2 <= glyph.x1 || glyph.y2 <= glyph.y1)
            continue;
        // Font texels per texel of the text; a glyph drawn smaller averages the texels it covers.
        const float du = (glyph.u2 - glyph.u1) * float(font.width) / (glyph.x2 - glyph.x1),
                    dv = (glyph.v2 - glyph.v1) * float(font.height) / (glyph.y2 - glyph.y1);
        const int samples = std::clamp(int(std::ceil(std::max(std::abs(du), std::abs(dv)))), 1, 8);
        const int left = std::max(int(std::floor(glyph.x1)), 0), right = std::min(int(std::ceil(glyph.x2)), int(width)),
                  top = std::max(int(std::floor(glyph.y1)), 0),
                  bottom = std::min(int(std::ceil(glyph.y2)), int(height));
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
            {
                float sum = 0.0f;
                for (int sy = 0; sy < samples; ++sy)
                    for (int sx = 0; sx < samples; ++sx)
                    {
                        const float px = float(x) + (float(sx) + 0.5f) / float(samples),
                                    py = float(y) + (float(sy) + 0.5f) / float(samples);
                        if (px < glyph.x1 || px > glyph.x2 || py < glyph.y1 || py > glyph.y2)
                            continue;
                        sum += Sample(font, glyph.u1 * float(font.width) + (px - glyph.x1) * du,
                                      glyph.v1 * float(font.height) + (py - glyph.y1) * dv);
                    }
                float &value = out.values[size_t(y) * width + size_t(x)];
                value = std::max(value, sum / float(samples * samples)); // kerned glyphs overlap
            }
    }
    return out;
}

render::TextureImage TextColour(const Coverage &coverage, uint32_t argb)
{
    render::TextureImage image{coverage.width, coverage.height, {}};
    image.rgba.reserve(coverage.values.size() * 4);
    for (const float value : coverage.values)
        image.rgba.insert(image.rgba.end(), {uint8_t(argb >> 16), uint8_t(argb >> 8), uint8_t(argb),
                                             Byte(value * float(argb >> 24) / 255.0f)});
    return image;
}

render::TextureImage TextNormals(const Coverage &coverage, const TextLocator &locator)
{
    const float depth = locator.relief == TextLocator::Relief::Flat     ? 0.0f
                        : locator.relief == TextLocator::Relief::Raised ? locator.relief_depth
                                                                        : -locator.relief_depth;
    render::TextureImage image{coverage.width, coverage.height, {}};
    image.rgba.reserve(coverage.values.size() * 4);
    const Coverage slope = depth != 0.0f ? Bevelled(coverage, locator.relief_bevel) : coverage;
    const int w = int(coverage.width), h = int(coverage.height);
    const auto at = [&](int x, int y) {
        return slope.values[size_t(std::clamp(y, 0, h - 1)) * size_t(w) + size_t(std::clamp(x, 0, w - 1))];
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float nx = -(at(x + 1, y) - at(x - 1, y)) * 0.5f * depth,
                        ny = -(at(x, y + 1) - at(x, y - 1)) * 0.5f * depth;
            const float length = std::sqrt(nx * nx + ny * ny + 1.0f);
            image.rgba.insert(image.rgba.end(), {Byte(nx / length * 0.5f + 0.5f), Byte(ny / length * 0.5f + 0.5f),
                                                 Byte(0.5f / length + 0.5f), 255});
        }
    return image;
}

void PaintDecor(render::TextureImage &image, const std::array<uint8_t, 3> &color)
{
    for (size_t i = 0; i + 3 < image.rgba.size(); i += 4)
    {
        uint8_t *const texel = &image.rgba[i];
        const uint32_t luminance = (54u * texel[0] + 183u * texel[1] + 19u * texel[2] + 128u) >> 8;
        const uint32_t share = texel[3];
        for (size_t c = 0; c < 3; ++c)
        {
            // A luminance of 72 shows the paint as it is: the shade of the bare board.
            const uint32_t painted = std::min(255u, (luminance * color[c] + 36u) / 72u);
            texel[c] = uint8_t((texel[c] * (255u - share) + painted * share + 127u) / 255u);
        }
        texel[3] = 255;
    }
}
} // namespace storm::geometry
