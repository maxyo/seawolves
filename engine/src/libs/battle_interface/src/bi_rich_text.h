#pragma once

// A rich text element of the scripts' attribute trees (the dynamic interface's groups, the quest tracker): markup as
// storm::xi::ParseRichText reads it, laid out in the rectangle "pos" with font, scale, color, align, valign
// (top/center/bottom), lineStep, adaptive and opacity.

#include "image/img_render.h"
#include "../../xinterface/src/rich_text.hpp"

#include <map>
#include <string>
#include <vector>

class ATTRIBUTES;

// Fonts by name, loaded on first use and unloaded with it.
class BIFonts
{
  public:
    explicit BIFonts(VRenderer *rs) : rs_(rs)
    {
    }
    ~BIFonts();
    BIFonts(const BIFonts &) = delete;
    BIFonts &operator=(const BIFonts &) = delete;

    // -1 (logged once) when there is no such font.
    int32_t Get(const std::string &name);

  private:
    VRenderer *rs_;
    std::map<std::string, int32_t> ids_;
};

class BIRichText
{
  public:
    // Lays `text` out by the element's attributes, its rectangle moved by `offset`; false when nothing is to be drawn.
    bool Build(VRenderer &rs, BIFonts &fonts, ATTRIBUTES *element, const char *text, POINT offset = {});
    // The [icon] pictures of the text, as images under it.
    void AddIcons(BIImageRender &images) const;
    void Draw(VRenderer &rs, BIFonts &fonts) const;

    const RECT &Pos() const
    {
        return pos_;
    }
    float Height() const;

  private:
    float Top() const;
    float LineLeft(const storm::xi::RichLine &line) const;

    std::vector<storm::xi::RichItem> items_;
    std::vector<storm::xi::RichLine> lines_;
    std::string font_;
    float scale_ = 1.0f;
    uint32_t color_ = 0xFFFFFFFF;
    uint32_t opacity_ = 255;
    RECT pos_{};
    int32_t align_ = 0;
    int32_t valign_ = 0; // top, center, bottom
};
