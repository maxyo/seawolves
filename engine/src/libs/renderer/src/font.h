#pragma once

#include "font_glyphs.hpp"
#include "renderer.h"
#include "shim/device.hpp"

#include <string>
#include <string_view>
#include <vector>

struct FLOAT_RECT
{
    float x1, y1, x2, y2;
};

struct FONT_SYMBOL
{
    FLOAT_RECT Pos;
    FLOAT_RECT Tuv;
    float KernLeft = 0; // fonts with kerning: the glyph is drawn this far left of the pen
    float KernRight = 0;
};

class INIFILE;

// The characters every font has besides its own (VRenderer::SetTextSigns).
struct TEXT_SIGNS
{
    uint32_t first = 0;
    std::vector<storm::font::SignCell> cells;
    int32_t texture = -1;
};

class FONT final
{
  public:
    FONT(VRenderer &renderer, storm::shim::Device &device, const TEXT_SIGNS &signs);
    ~FONT();
    bool Init(const char *font_name, const char *iniName);
    void TempUnload();
    void RepeatInit();

    struct FONT_PRINT_OVERRIDES
    {
        std::optional<float> scale;
        std::optional<uint32_t> color;
        std::optional<bool> shadow;
        // A dark outline this many px wide around every glyph (the text's colour alpha fades it too).
        std::optional<float> outline;
    };

    int32_t Print(int32_t x, int32_t y, char *Text, const FONT_PRINT_OVERRIDES &overrides = {});

    [[nodiscard]] int32_t GetStringWidth(const std::string_view &Text, std::optional<float> scale_override = {}) const;

    [[nodiscard]] storm::render::LaidOutText LayOut(std::string_view text) const;

    [[nodiscard]] const std::string &GetTextureName() const
    {
        return textureName_;
    }

    [[nodiscard]] int32_t GetHeight() const
    {
        return height_;
    }

    [[nodiscard]] const std::string &TextureName() const
    {
        return textureName_;
    }
    // The glyphs the font has for printable ASCII, the space aside.
    [[nodiscard]] std::vector<storm::font::GlyphBox> PrintableGlyphs() const;

  private:
    void LoadGlyphs(INIFILE &ini, const char *font_name, const char *iniName);
    void SetGlyph(const storm::font::GlyphEntry &glyph);
    // Calls place(glyph, x, sign) for every character of the text, x being where its rectangle starts and `sign` whether
    // its picture is on the sheet of the signs; returns the text's width.
    template <typename Place> float ForEachGlyph(std::string_view text, float scale, Place &&place) const;
    // The signs lie behind the font's own glyphs.
    struct Filled
    {
        int32_t width = 0;
        int signs = 0;
    };
    Filled UpdateVertexBuffer(int32_t x, int32_t y, char *data_PTR, int utf8length, float scale, uint32_t color);

    std::vector<FONT_SYMBOL> charDescriptors_{};

    std::string techniqueName_{};
    std::string textureName_{};

    VRenderer &renderService_;
    storm::shim::Device &device_;
    const TEXT_SIGNS &signs_;
    storm::shim::VertexBuffer *vertexBuffer_ = nullptr;

    float scale_ = 1;
    float horizontalAspectRatio_ = 1;
    float verticalAspectRatio_ = 1;

    uint32_t color_ = 0xffffffff;

    int32_t textureHandle_ = -1;
    int32_t height_ = 0;
    int32_t textureSizeX_ = 1;
    int32_t textureSizeY_ = 1;
    int32_t symbolInterval_ = 0;

    int32_t shadowOffsetX_ = 2;
    int32_t shadowOffsetY_ = 2;

    int32_t spacebarWidth_ = 8;

    bool drawShadows_ = false;

    bool initialized_ = false;
};
