#include "target_panel.h"

#include "core.h"
#include "player_cannon_target.hpp"
#include "v_data.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
// The panel's own units: a strip 508 wide, centred; icons beside the anchors 38 and 470 are enlarged a little on
// small screens around those anchors (the ship picture on the left, the captain on the right).
constexpr float kHalfWidth = 254.f;
constexpr float kLeftAnchor = 38.f, kRightAnchor = 470.f, kIconTop = 36.f;
constexpr float kRefresh = 0.25f; // seconds between two questions to the scripts, as Caribbean Legend

constexpr uint32_t kWhite = 0xFFFFFFFF;
constexpr uint32_t kUnknown = 0xBE8B9299; // what the spyglass did not tell: greyed
constexpr uint32_t kBarShadow = ARGB(28, 1, 1, 1);
constexpr uint32_t kSegmentBack = ARGB(210, 55, 55, 55);
constexpr uint32_t kBarUnknown = 0x963C3C3C;
constexpr FRECT kFullUV{0.f, 0.f, 1.f, 1.f};
constexpr FRECT kBarBackUV{0.390625f, 0.21875f, 0.5859375f, 0.46875f};
constexpr FRECT kBarFillUV{0.3515625f, 0.796875f, 0.5078125f, 0.984375f};
constexpr float kBarWidth = 128.f, kBarHeight = 8.f;

// equip_icons: a 1024-unit atlas of 64-unit cells
FRECT EquipCell(float u)
{
    return {u / 1024.f + 1.f / 2048.f, 0.500977f, u / 1024.f + 0.0620117f, 0.624023f};
}

std::string Attribute(ATTRIBUTES *a, const char *name)
{
    const char *value = a->GetAttribute(name);
    return value ? value : "";
}

std::string Known(const std::string &text)
{
    return text.empty() ? "?" : text;
}

std::string Number(int32_t value)
{
    return value < 0 ? "?" : std::to_string(value);
}

std::string Decimal(float value)
{
    return std::isfinite(value) && value >= 0.f ? fmt::format("{:.1f}", value) : "?";
}

void ReplaceAll(std::string &text, std::string_view what, std::string_view with)
{
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size()))
        text.replace(at, what.size(), with);
}

// The ship type without its suffix after a dash ("Brig - war"), on one line.
std::string ShortType(std::string type)
{
    ReplaceAll(type, "\xE2\x86\xB4", " ");
    std::replace(type.begin(), type.end(), '\r', ' ');
    std::replace(type.begin(), type.end(), '\n', ' ');
    size_t cut = type.find(" \xE2\x80\x93 ");
    if (cut == std::string::npos)
        cut = type.find(" - ");
    type = type.substr(0, cut);
    const size_t first = type.find_first_not_of(' ');
    if (first == std::string::npos)
        return "";
    return type.substr(first, type.find_last_not_of(' ') - first + 1);
}
} // namespace

BITargetPanel::BITargetPanel(VRenderer *rs, const Style &style) : rs_(rs), style_(style)
{
}

BITargetPanel::~BITargetPanel()
{
    for (const auto &[name, id] : textures_)
        if (id >= 0)
            rs_->TextureRelease(id);
}

int32_t BITargetPanel::Texture(const std::string &name)
{
    if (name.empty())
        return -1;
    if (const auto it = textures_.find(name); it != textures_.end())
        return it->second;
    return textures_[name] = rs_->TextureCreate(name.c_str());
}

void BITargetPanel::Quad(int32_t texture, const FRECT &uv, float x, float y, float w, float h, uint32_t color) const
{
    if (texture < 0 || !(w > 0.f) || !(h > 0.f))
        return;
    const float left = x0_ + scale_ * x, top = y0_ + scale_ * y;
    const float right = left + scale_ * w, bottom = top + scale_ * h;
    BI_COLOR_VERTEX v[4];
    const float corners[4][4] = {{left, top, uv.left, uv.top},
                                 {left, bottom, uv.left, uv.bottom},
                                 {right, top, uv.right, uv.top},
                                 {right, bottom, uv.right, uv.bottom}};
    for (int i = 0; i < 4; i++)
    {
        v[i].pos = {corners[i][0], corners[i][1], 1.f};
        v[i].w = 0.5f;
        v[i].col = color;
        v[i].tu = corners[i][2];
        v[i].tv = corners[i][3];
    }
    rs_->TextureSet(0, texture);
    rs_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, BI_COLOR_VERTEX_FORMAT, 2, v, sizeof(BI_COLOR_VERTEX),
                         "battle_tex_modulate_Rectangle");
}

void BITargetPanel::Icon(int32_t texture, const FRECT &uv, float x, float y, float w, float h, uint32_t color) const
{
    const float anchor = x >= kHalfWidth ? kRightAnchor : kLeftAnchor;
    Quad(texture, uv, (x - anchor) * zoom_ + anchor, (y - kIconTop) * zoom_ + kIconTop, w * zoom_, h * zoom_, color);
}

// A text `height` units tall in the name font; `fit` shrinks it into `maxWidth`, centred texts centre on it.
void BITargetPanel::Text(const std::string &text, float x, float y, float maxWidth, float height, uint32_t color,
                         int align, bool fit) const
{
    if (text.empty())
        return;
    float scale = height * scale_ / nameHeight_;
    const auto width = static_cast<float>(rs_->StringWidth(text, style_.nameFont, scale));
    if (fit && maxWidth * scale_ < width)
        scale *= maxWidth * scale_ / width;
    const float shift = align == PR_ALIGN_CENTER ? maxWidth * 0.5f : 0.f;
    rs_->ExtPrint(style_.nameFont, color, 0, align, true, scale, 0, 0, std::lround((x + shift) * scale_ + x0_),
                  std::lround(y * scale_ + y0_), "%s", text.c_str());
}

void BITargetPanel::Lines(const std::vector<std::string> &lines, float x, float width, int align) const
{
    const float shift = align == PR_ALIGN_RIGHT ? width : 0.f;
    for (size_t i = 0; i < lines.size(); i++)
        rs_->ExtPrint(
            lineFont_, style_.nameColor, 0, align, true, lineScale_, 0, 0, std::lround((x + shift) * scale_ + x0_),
            std::lround(((lineHeight_ + 1.f) * static_cast<float>(i) + 4.f) * scale_ + y0_), "%s", lines[i].c_str());
}

// `text` in the line font within `width` units, cut with "..." when longer.
std::string BITargetPanel::FitLine(std::string text, float width) const
{
    const float limit = width * scale_;
    const auto widthOf = [&](const std::string &s) {
        return static_cast<float>(rs_->StringWidth(s, lineFont_, lineScale_));
    };
    if (widthOf(text) <= limit)
        return text;
    if (widthOf("...") > limit)
        return "";
    while (!text.empty())
    {
        size_t end = text.size() - 1;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
            end--;
        text.resize(end);
        if (widthOf(text + "...") <= limit)
            return text + "...";
    }
    return "...";
}

// Words of `text` in lines of the line font within `width` units.
std::vector<std::string> BITargetPanel::WrapLines(const std::string &text, float width) const
{
    std::vector<std::string> lines;
    std::string line, word;
    const auto flush = [&] {
        if (word.empty())
            return;
        const std::string joined = line.empty() ? word : line + " " + word;
        if (line.empty() || rs_->StringWidth(joined, lineFont_, lineScale_) <= width * scale_)
            line = joined;
        else
        {
            lines.push_back(line);
            line = word;
        }
        word.clear();
    };
    for (const char c : text)
    {
        if (c == ' ' || c == '\n' || c == '\r')
            flush();
        else
            word += c;
    }
    flush();
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

// A bar of `max` cut into segments of `step` (fewer when a segment would be under a pixel), filled up to `value`;
// unknown values show an empty dark bar.
void BITargetPanel::Bar(float x, float value, float max, float step) const
{
    if (!std::isfinite(value) || !std::isfinite(max) || value < 0.f || !(max > 0.f))
    {
        Quad(charState_, kBarFillUV, x, barTop_, kBarWidth, kBarHeight, kBarUnknown);
        return;
    }
    const float filled = std::min(value, max);
    const float wanted = std::ceil(max / step);
    const float pixels = std::max(std::floor(scale_ * kBarWidth), 1.f);
    const int count = static_cast<int>(std::min(wanted, pixels));
    const float segment = static_cast<float>(count) < wanted ? max / static_cast<float>(count) : step;
    for (int i = 0; i < count; i++)
    {
        const float start = static_cast<float>(i) * segment;
        const float part = std::min(segment, max - start);
        const float left = start * kBarWidth / max + x;
        const float width = part * kBarWidth / max;
        FRECT uv = kBarFillUV;
        uv.right = (kBarFillUV.right - kBarFillUV.left) * part / segment + kBarFillUV.left;
        Quad(charState_, uv, left, barTop_, width, kBarHeight, kSegmentBack);
        const float fill = std::clamp((filled - start) / part, 0.f, 1.f);
        uv.right = (uv.right - uv.left) * fill + uv.left;
        Quad(charState_, uv, left, barTop_, fill * width, kBarHeight, kWhite);
    }
}

void BITargetPanel::Stat(int column, const FRECT &uv, const std::string &text, bool known, float shift) const
{
    const float x =
        column < 4 ? static_cast<float>(column) * 40.f + 104.f : 415.9f - static_cast<float>(7 - column) * 34.1f;
    Quad(equip_, uv, x + shift - 12.1f, rowTop_, 24.2f, 24.2f, known ? kWhite : kUnknown);
    Text(text, x - 19.f, rowTop_ + 26.2f, 38.f, statTextHeight_, known ? style_.nameColor : kUnknown, PR_ALIGN_CENTER,
         true);
}

void BITargetPanel::Draw()
{
    ATTRIBUTES *target = storm::sea_ai::PlayerCannonTarget();
    if (!target)
    {
        data_ = nullptr;
        index_ = -1;
        refresh_ = 0.f;
        return;
    }
    const auto index = static_cast<int32_t>(target->GetAttributeAsDword("index", static_cast<uint32_t>(-1)));
    if (index < 0)
        return;
    refresh_ -= std::max(static_cast<float>(core.GetRDeltaTime()) * 0.001f, 0.f);
    if (index != index_ || refresh_ <= 0.f)
    {
        VDATA *answer = core.Event("BI_GetTargetPanelData", "l", index);
        data_ = answer ? answer->GetAClass() : nullptr;
        index_ = index;
        refresh_ = kRefresh;
    }
    if (!data_ || data_->GetAttributeAsDword("valid", 0) == 0)
        return;
    const bool fort = data_->GetAttributeAsDword("isFort", 0) != 0;

    D3DVIEWPORT9 vp;
    rs_->GetViewport(&vp);
    if (vp.Width < 1 || vp.Height < 1 || !(style_.iconSize > 0.f) || style_.nameFont < 0)
        return;

    // layout
    scale_ = std::min(static_cast<float>(vp.Width) * 0.0017277126f, style_.iconSize * 0.013444445f);
    x0_ = static_cast<float>(vp.Width) * 0.5f - scale_ * kHalfWidth;
    y0_ = style_.top;
    zoom_ = 4.f / (scale_ * 64.f) + 1.f;
    nameHeight_ = static_cast<float>(std::max(rs_->CharHeight(style_.nameFont), 1));
    statTextHeight_ = 4.4f / scale_ + 13.2f;
    lineFont_ = style_.sailorFont >= 0 ? style_.sailorFont : style_.nameFont;
    const float lineFontScale = style_.sailorFont >= 0 ? style_.sailorScale : style_.nameScale;
    const auto lineChar = static_cast<float>(std::max(rs_->CharHeight(lineFont_), 1));
    lineScale_ = std::max(lineChar * lineFontScale - 6.f, 1.f) / lineChar;
    lineHeight_ = lineScale_ * lineChar / scale_;

    const std::string type = ShortType(Attribute(data_, "shipType"));
    const std::vector<std::string> title{
        FitLine(Known(type) + " \xC2\xAB" + Known(Attribute(data_, "shipName")) + "\xC2\xBB", 208.f)};
    const std::vector<std::string> captain = WrapLines(Known(Attribute(data_, "captainName")), 132.f);
    const auto rows = static_cast<float>(std::max(title.size(), captain.size()));
    rowTop_ = std::max(rows * (lineHeight_ + 1.f) + 6.f, 24.f);

    const float sailorChar =
        style_.sailorFont >= 0 ? static_cast<float>(std::max(rs_->CharHeight(style_.sailorFont), 1)) : 1.f;
    const float crewScale = std::max(sailorChar * style_.sailorScale - 4.f, 1.f) / sailorChar;
    const float crewHalf = crewScale * sailorChar * 0.5f;
    const float crewY = zoom_ * 25.5f + kIconTop;
    const float height =
        std::max({2.f / scale_ + 72.f, 4.f / scale_ + 38.f + rowTop_, crewHalf / scale_ + crewY + 3.f});
    barTop_ = height - 6.f;

    Quad(Texture("interfaces\\le\\paper_fader.tga"), kFullUV, -25.4f, 0.f, 558.8f, height + 6.f + 6.f / scale_, kWhite);

    // hull and sails
    charState_ = Texture("interfaces\\le\\battle_interface\\CharStateHorizontal.tga");
    const float hullX = kHalfWidth - (fort ? 64.f : 136.f), sailX = hullX + 144.f;
    const auto shadow = [&](float x) {
        for (int i = 3; i >= 0; i--)
        {
            const float r = static_cast<float>(i) / scale_;
            Quad(charState_, kBarBackUV, x - r, barTop_ - r, kBarWidth + 2.f * r, kBarHeight + 2.f * r, kBarShadow);
        }
    };
    shadow(hullX);
    if (!fort)
        shadow(sailX);
    Bar(hullX, data_->GetAttributeAsFloat("hullHP", -1.f), data_->GetAttributeAsFloat("hullMaxHP", -1.f), 200.f);
    if (!fort)
        Bar(sailX, data_->GetAttributeAsFloat("sailPercent", -1.f), 100.f, 10.f);

    // the ship: picture, frame, class stars, crew
    Icon(Texture(Attribute(data_, "shipTexture")),
         {data_->GetAttributeAsFloat("uvLeft", 0.f), data_->GetAttributeAsFloat("uvTop", 0.f),
          data_->GetAttributeAsFloat("uvRight", 0.f), data_->GetAttributeAsFloat("uvBottom", 0.f)},
         15.6f, 13.6f, 44.8f, 44.8f, kWhite);
    Icon(Texture("interfaces\\le\\battle_interface\\ShipBackIcon0.tga"), kFullUV, 6.f, 4.f, 64.f, 64.f, kWhite);
    if (const auto shipClass = static_cast<int32_t>(data_->GetAttributeAsDword("shipClass", static_cast<uint32_t>(-1)));
        !fort && shipClass > 0)
    {
        static constexpr std::array<float, 8> kStars{0.f, 0.203125f, 0.34375f, 0.5f, 0.625f, 0.78125f, 1.f, 1.f};
        const float stars = kStars[std::min(shipClass, 7)];
        Icon(Texture("interfaces\\le\\battle_interface\\ShipClass2.tga"), {0.f, 0.f, stars, 1.f}, 12.4f, 5.6f,
             stars * 51.2f, 12.8f, kWhite);
    }
    if (style_.sailorFont >= 0)
    {
        const std::string crew = Known(Attribute(data_, "crew"));
        rs_->ExtPrint(style_.sailorFont, crew == "?" ? kUnknown : style_.sailorColor, 0, PR_ALIGN_CENTER, true,
                      crewScale, 0, 0, std::lround(scale_ * kLeftAnchor + x0_),
                      std::lround(crewY * scale_ + y0_ - crewHalf), "%s", crew.c_str());
    }

    // the captain: portrait, frame, nation flag
    const auto face = static_cast<int32_t>(data_->GetAttributeAsDword("face", static_cast<uint32_t>(-1)));
    Icon(Texture(fmt::format("interfaces\\le\\battle_interface\\portraits\\face_{}.tga", std::max(face, 0))), kFullUV,
         438.f, 11.5f, 64.f, 64.f, kWhite);
    Icon(Texture(Attribute(data_, "captainBack")), kFullUV, 438.f, 4.f, 64.f, 64.f, kWhite);
    auto nation = static_cast<int32_t>(data_->GetAttributeAsDword("nation", static_cast<uint32_t>(-1)));
    if (nation == 5)
        nation = 4; // the scripts' sixth nation shares the fifth flag
    if (nation >= 0 && nation <= 4)
        Icon(Texture("interfaces\\le\\nations.tga"),
             {static_cast<float>(nation) * 0.125f, 0.f, static_cast<float>(nation + 1) * 0.125f, 1.f}, 482.f, 52.f,
             16.f, 16.f, kWhite);
    if (face < 0)
        Text("?", 465.f, 28.f, 16.f, 15.f, kUnknown, PR_ALIGN_LEFT, true);

    Lines(title, 78.f, 208.f, PR_ALIGN_LEFT);
    Lines(captain, 296.f, 132.f, PR_ALIGN_RIGHT);

    // the stats row: distance, speed, cannons with their charge, then the captain's four skills
    equip_ = Texture("interfaces\\le\\equip_icons.dds");
    const float distance = data_->GetAttributeAsFloat("distance", -1.f);
    Stat(0, {0.1875f, 0.f, 0.25f, 0.125f}, Decimal(distance), distance >= 0.f, 0.f);
    const float speed = fort ? 0.f : data_->GetAttributeAsFloat("speed", -1.f);
    Stat(1, {0.12548828f, 0.25097656f, 0.18701172f, 0.37402344f}, fort ? "-" : Decimal(speed), speed >= 0.f,
         -2.9606209f);

    const auto cannons = static_cast<int32_t>(data_->GetAttributeAsDword("cannons", static_cast<uint32_t>(-1)));
    const std::string caliber = Attribute(data_, "cannonCaliber");
    const auto charge = static_cast<int32_t>(data_->GetAttributeAsDword("charge", static_cast<uint32_t>(-1)));
    const bool shot = charge >= 0 && charge <= 3; // a shot type has its own icon beside the cannon
    const bool culverine = Attribute(data_, "cannonIcon") == "culverine";
    const float cannonsWidth = shot ? 80.f : 40.f;
    const float cannonX = (cannonsWidth - (shot ? 62.62f : 24.2f)) * 0.5f + 164.f;
    Quad(equip_, EquipCell(culverine ? 896.f : 832.f), 12.292065f - (culverine ? 11.390825f : 11.070387f) + cannonX,
         rowTop_, 24.2f, 24.2f, kWhite);
    const std::string cannonText =
        caliber.empty() || caliber == "?" ? Number(cannons) : Number(cannons) + ", " + caliber;
    rs_->ExtPrint(style_.nameFont, style_.nameColor, 0, PR_ALIGN_CENTER, true, statTextHeight_ * scale_ / nameHeight_,
                  0, 0, std::lround((cannonsWidth * 0.5f + 164.f) * scale_ + x0_),
                  std::lround((rowTop_ + 26.2f) * scale_ + y0_), "%s", cannonText.c_str());
    if (shot)
    {
        static constexpr std::array<float, 4> kShots{640.f, 576.f, 768.f, 704.f};
        Quad(equip_, EquipCell(kShots[charge]), cannonX + 38.42f, rowTop_, 24.2f, 24.2f, kWhite);
    }

    static constexpr std::array<const char *, 4> kSkills{"navigation", "cannonSkill", "boarding", "defence"};
    static constexpr std::array<float, 4> kSkillCells{0.5f, 0.625f, 0.6875f, 0.75f};
    for (int i = 0; i < 4; i++)
    {
        const auto value = static_cast<int32_t>(data_->GetAttributeAsDword(kSkills[i], static_cast<uint32_t>(-1)));
        Stat(i + 4, {kSkillCells[i], 0.125f, kSkillCells[i] + 0.0625f, 0.25f}, Number(value), value >= 0, 0.f);
    }

    // the captain's perk and readiness to surrender, when the spyglass tells them
    if (data_->GetAttributeAsDword("perkKnown", 0) != 0 && !Attribute(data_, "captainPerk").empty())
        Quad(equip_, {0.3125f, 0.125f, 0.375f, 0.25f}, kRightAnchor - zoom_ * 32.f, kIconTop + zoom_ * 16.f,
             zoom_ * 16.f, zoom_ * 16.f, kWhite);
    if (data_->GetAttributeAsDword("surrenderKnown", 0) != 0)
        Quad(Texture("interfaces\\morality.tga"), {0.5f, 0.f, 0.65f, 1.f}, kRightAnchor - zoom_ * 8.f,
             kIconTop + zoom_ * 16.f, zoom_ * 12.f, zoom_ * 16.f,
             data_->GetAttributeAsDword("surrender", 0) != 0 ? kWhite : kUnknown);
}
