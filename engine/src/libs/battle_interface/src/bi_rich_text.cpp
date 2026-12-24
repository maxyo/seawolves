#include "bi_rich_text.h"

#include "bi_utils.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <numeric>
#include <set>

namespace
{
uint32_t WithOpacity(uint32_t color, uint32_t opacity)
{
    const uint32_t alpha = (color >> 24) * std::min(opacity, 255u) / 255u;
    return (color & 0x00FFFFFF) | (alpha << 24);
}
} // namespace

BIFonts::~BIFonts()
{
    for (const auto &[name, id] : ids_)
        if (id >= 0)
            rs_->UnloadFont(id);
}

int32_t BIFonts::Get(const std::string &name)
{
    auto found = ids_.find(name);
    if (found == ids_.end())
    {
        found = ids_.emplace(name, name.empty() ? -1 : rs_->LoadFont(name.c_str())).first;
        if (found->second < 0)
            spdlog::error("battle interface: no font '{}'", name);
    }
    return found->second;
}

bool BIRichText::Build(VRenderer &rs, BIFonts &fonts, ATTRIBUTES *element, const char *text, POINT offset)
{
    const char *font = element->GetAttribute("font");
    font_ = font ? font : "";
    lines_.clear();
    if (!text || !*text || fonts.Get(font_) < 0)
        return false;
    items_ = storm::xi::ParseRichText(text, [](std::string_view tag) {
        static std::set<std::string, std::less<>> reported;
        if (reported.emplace(tag).second)
            spdlog::warn("richtext: unknown tag [{}]", tag);
    });
    scale_ = element->GetAttributeAsFloat("scale", 1.0f);
    opacity_ = element->GetAttributeAsDword("opacity", 255);
    color_ = WithOpacity(element->GetAttributeAsDword("color", 0xFFFFFFFF), opacity_);
    pos_ = {};
    BIUtils::ReadRectFromAttr(element, "pos", pos_, pos_);
    pos_.left += offset.x;
    pos_.right += offset.x;
    pos_.top += offset.y;
    pos_.bottom += offset.y;
    align_ = BIUtils::GetAlignmentFromAttr(element, "align", PR_ALIGN_LEFT);
    const char *valign = element->GetAttribute("valign");
    valign_ = valign && storm::iEquals(valign, "center") ? 1 : valign && storm::iEquals(valign, "bottom") ? 2 : 0;
    const auto scale = [&](const storm::xi::RichStyle &style) { return style.scale.value_or(scale_); };
    const auto font_of = [&](const storm::xi::RichStyle &style) {
        const int32_t id = style.font.empty() ? -1 : fonts.Get(style.font);
        return id >= 0 ? id : fonts.Get(font_);
    };
    const storm::xi::RichMeasure measure{
        [&](std::string_view run, const storm::xi::RichStyle &style) {
            return static_cast<float>(rs.StringWidth(run, font_of(style), scale(style)));
        },
        [&](const storm::xi::RichStyle &style) { return rs.CharHeight(font_of(style)) * scale(style); }};
    const float step = element->GetAttributeAsFloat("lineStep", 0.0f);
    const float width = static_cast<float>(pos_.right - pos_.left);
    lines_ = storm::xi::LayoutRichText(items_, width > 0 ? width : 1e9f, measure,
                                       step > 0 ? step : rs.CharHeight(fonts.Get(font_)) * scale_,
                                       element->GetAttributeAsDword("adaptive", 0) != 0);
    return !lines_.empty();
}

float BIRichText::Height() const
{
    return std::accumulate(lines_.begin(), lines_.end(), 0.0f,
                           [](float sum, const storm::xi::RichLine &line) { return sum + line.height; });
}

float BIRichText::Top() const
{
    const float height = static_cast<float>(pos_.bottom - pos_.top);
    const float top = static_cast<float>(pos_.top);
    return valign_ == 1 ? top + (height - Height()) / 2 : valign_ == 2 ? top + height - Height() : top;
}

float BIRichText::LineLeft(const storm::xi::RichLine &line) const
{
    return align_ == PR_ALIGN_CENTER  ? pos_.left + (pos_.right - pos_.left - line.width) / 2
           : align_ == PR_ALIGN_RIGHT ? pos_.right - line.width
                                      : static_cast<float>(pos_.left);
}

void BIRichText::AddIcons(BIImageRender &images) const
{
    // Drawn under the text, which they share no room with.
    float y = Top();
    for (const auto &line : lines_)
    {
        const float left = LineLeft(line);
        for (const auto &piece : line.pieces)
            if (const auto *icon = std::get_if<storm::xi::RichIcon>(&items_[piece.item]))
            {
                std::string texture;
                FRECT uv;
                if (!BIUtils::ResolvePicture(icon->group.c_str(), icon->picture.c_str(), texture, uv))
                    continue;
                const float x = left + piece.x;
                const float top = storm::xi::RichIconTop(line, *icon, y);
                const RECT pos{static_cast<int32_t>(x), static_cast<int32_t>(top),
                               static_cast<int32_t>(x + icon->width), static_cast<int32_t>(top + icon->height)};
                images.CreateImage(BIType_square, texture.c_str(), WithOpacity(icon->color, opacity_), uv, pos,
                                   ImagePrioritet_DefaultValue + (icon->back ? -1 : 1));
            }
        y += line.height;
    }
}

void BIRichText::Draw(VRenderer &rs, BIFonts &fonts) const
{
    const uint32_t alpha = color_ >> 24;
    float y = Top();
    for (const auto &line : lines_)
    {
        const float left = LineLeft(line);
        for (const auto &piece : line.pieces)
        {
            const auto *run = std::get_if<storm::xi::RichText>(&items_[piece.item]);
            if (!run)
                continue;
            const int32_t styled = run->style.font.empty() ? -1 : fonts.Get(run->style.font);
            const int32_t font = styled >= 0 ? styled : fonts.Get(font_);
            const float scale = run->style.scale.value_or(scale_);
            const float glyphs = rs.CharHeight(font) * scale;
            const uint32_t color = WithOpacity(run->style.color_set ? run->style.color : color_ | 0xFF000000, alpha);
            rs.ExtPrint(font, color, 0, PR_ALIGN_LEFT, false, scale, 0, 0, static_cast<int32_t>(left + piece.x),
                        static_cast<int32_t>(storm::xi::RichTextTop(line, run->style, glyphs, false, y)), "%s",
                        piece.text.c_str());
        }
        y += line.height;
    }
}
