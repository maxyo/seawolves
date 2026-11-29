#include "log_pictures.hpp"

#include "attributes.h"
#include "core.h"

#include <algorithm>

namespace
{
uint32_t WithAlpha(uint32_t rgb, float alpha)
{
    return (static_cast<uint32_t>(std::clamp(alpha, 0.f, 255.f)) << 24) + (rgb & 0xffffff);
}
} // namespace

void LogPictures::Quad::Place(float left, float top, float right, float bottom)
{
    for (auto &vertex : v)
    {
        vertex.w = .5f;
        vertex.pos.z = 1.f;
    }
    v[0].pos.x = v[1].pos.x = left;
    v[2].pos.x = v[3].pos.x = right;
    v[0].pos.y = v[2].pos.y = top;
    v[1].pos.y = v[3].pos.y = bottom;
    v[0].tu = v[1].tu = 0.f;
    v[2].tu = v[3].tu = 1.f;
    v[0].tv = v[2].tv = 0.f;
    v[1].tv = v[3].tv = 1.f;
}

void LogPictures::Quad::Draw(VRenderer *rs, uint32_t color)
{
    if (texture < 0)
        return;
    for (auto &vertex : v)
        vertex.col = color;
    rs->TextureSet(0, texture);
    rs->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, BI_COLOR_VERTEX_FORMAT, 2, v, sizeof(BI_COLOR_VERTEX),
                        "battle_tex_col_Rectangle");
}

int32_t LogPictures::ReadTexture(ATTRIBUTES *a, const char *key) const
{
    const char *name = a->GetAttribute(key);
    if (!name || !name[0])
    {
        core.Trace("ERROR: ILogAndActions.%s has no %s: it is not drawn", a->GetThisName(), key);
        return -1;
    }
    return rs_->TextureCreate(name);
}

LogPictures::Text LogPictures::ReadText(ATTRIBUTES *a, const char *left_key, int32_t left_default) const
{
    Text t;
    if (!a)
        return t;
    t.x = static_cast<int32_t>(a->GetAttributeAsDword(left_key, left_default));
    t.y = static_cast<int32_t>(a->GetAttributeAsDword("up", 0));
    t.font = rs_->LoadFont(a->GetAttribute("font"));
    t.scale = a->GetAttributeAsFloat("fontscale", 1.f);
    t.color = a->GetAttributeAsDword("color", 0xffffff);
    return t;
}

void LogPictures::Configure(VRenderer *rs, ATTRIBUTES *log)
{
    Release();
    rs_ = rs;
    timeTextInfo_ = ReadText(log->GetAttributeClass("timespeedtext"), "left", -1);
    if (auto *icon = log->GetAttributeClass("timespeedicon"))
    {
        timeIcon_.texture = ReadTexture(icon, "TextureName");
        const auto left = static_cast<float>(static_cast<int32_t>(icon->GetAttributeAsDword("left", 0)));
        const auto top = static_cast<float>(static_cast<int32_t>(icon->GetAttributeAsDword("top", 0)));
        timeIcon_.Place(left, top, left + icon->GetAttributeAsDword("width", 64),
                        top + icon->GetAttributeAsDword("height", 64));
        timeIconColor_ = icon->GetAttributeAsDword("color", 0xffffff);
    }
    if (auto *back = log->GetAttributeClass("levelupback"))
    {
        levelBack_.texture = ReadTexture(back, "TextureName");
        const auto left = static_cast<float>(static_cast<int32_t>(back->GetAttributeAsDword("left", 0)));
        const auto top = static_cast<float>(static_cast<int32_t>(back->GetAttributeAsDword("top", 0)));
        levelBack_.Place(left, top, left + back->GetAttributeAsDword("width", 64),
                         top + back->GetAttributeAsDword("height", 64));
        levelBackColor_ = back->GetAttributeAsDword("color", 0xffffff);
    }
    auto *levelString = log->GetAttributeClass("levelupstring");
    levelTextInfo_ = ReadText(levelString, "left", 0);
    if (levelString)
        levelSpeed_ = levelString->GetAttributeAsFloat("color_speed", 0.05f);
    levelRankInfo_ = ReadText(log->GetAttributeClass("leveluprank"), "left", 0);
    Refresh(log);
}

void LogPictures::Refresh(ATTRIBUTES *log)
{
    if (!rs_)
        return;
    rs_->UnloadFont(font_);
    font_ = -1;
    TEXTURE_RELEASE(rs_, backTexture_);
    TEXTURE_RELEASE(rs_, iconTexture_);
    if (auto *a = log->GetAttributeClass("PicInfo"))
    {
        width_ = a->GetAttributeAsDword("width", 200);
        height_ = a->GetAttributeAsDword("height", 128);
        left_ = a->GetAttributeAsDword("left", -1);
        right_ = a->GetAttributeAsDword("right", -1);
        up_ = a->GetAttributeAsDword("up", 0);
        font_ = rs_->LoadFont(a->GetAttribute("font"));
        fontScale_ = a->GetAttributeAsFloat("fontscale", 1.f);
        color_ = a->GetAttributeAsDword("color", 0xffffff);
        offset_ = a->GetAttributeAsDword("offsetString", 24);
        blendSpeed_ = a->GetAttributeAsFloat("color_speed", 0.02f);
        minColor_ = a->GetAttributeAsDword("mincolor", 0);
    }
    if (auto *a = log->GetAttributeClass("PicInfoBack"))
    {
        backTexture_ = ReadTexture(a, "TextureName");
        backWidth_ = a->GetAttributeAsDword("width", 64);
        backHeight_ = a->GetAttributeAsDword("height", 64);
        backRight_ = a->GetAttributeAsDword("right", 0);
        backTop_ = a->GetAttributeAsDword("top", 0);
    }
    if (auto *a = log->GetAttributeClass("PicInfoIcon"))
    {
        iconTexture_ = ReadTexture(a, "TextureName");
        horzQ_ = std::max<int32_t>(1, a->GetAttributeAsDword("horzQ", 1));
        vertQ_ = std::max<int32_t>(1, a->GetAttributeAsDword("vertQ", 1));
        iconWidth_ = a->GetAttributeAsDword("width", 64);
        iconHeight_ = a->GetAttributeAsDword("height", 64);
        iconLeft_ = a->GetAttributeAsDword("left", 0);
        iconTop_ = a->GetAttributeAsDword("top", 0);
    }
    // Row n stands offsetString lower than row 0; a back's left edge is set by its text when a notification
    // takes the row.
    for (size_t n = 0; n < rows_.size(); ++n)
    {
        const float dy = static_cast<float>(offset_) * n;
        auto &row = rows_[n];
        row.back.texture = backTexture_;
        row.back.Place(static_cast<float>(backRight_ - backWidth_), backTop_ + dy, static_cast<float>(backRight_),
                       backTop_ + backHeight_ + dy);
        row.icon.texture = iconTexture_;
        row.icon.Place(static_cast<float>(iconLeft_), iconTop_ + dy, static_cast<float>(iconLeft_ + iconWidth_),
                       iconTop_ + iconHeight_ + dy);
    }
}

void LogPictures::AddPicture(const std::string &text, int32_t icon)
{
    if (!rs_ || used_ == static_cast<int32_t>(rows_.size()))
        return;
    auto &row = rows_[used_++];
    if (row.alpha <= 0.1f)
    {
        row.alpha = 255.f;
        const float width = static_cast<float>(rs_->StringWidth(std::string_view(text), font_, fontScale_));
        const float left = static_cast<float>(backRight_) - width - 4.f * iconWidth_;
        row.back.v[0].pos.x = row.back.v[1].pos.x = left;
        const int32_t column = icon % horzQ_, line = icon / horzQ_;
        row.icon.v[0].tu = row.icon.v[1].tu = static_cast<float>(column) / horzQ_;
        row.icon.v[2].tu = row.icon.v[3].tu = static_cast<float>(column + 1) / horzQ_;
        row.icon.v[0].tv = row.icon.v[2].tv = static_cast<float>(line) / vertQ_;
        row.icon.v[1].tv = row.icon.v[3].tv = static_cast<float>(line + 1) / vertQ_;
    }
    Line added{text, lines_.empty() ? 0.f : lines_.back().offset + offset_, 255.f};
    lines_.push_back(std::move(added));
    const float bottom = lines_.back().offset + offset_;
    if (bottom > height_)
    {
        const float shift = bottom - height_;
        for (auto it = lines_.begin(); it != lines_.end();)
        {
            it->offset -= shift;
            it = it->offset < 0.f ? lines_.erase(it) : std::next(it);
        }
    }
}

void LogPictures::SetTimeSpeed(const std::string &text, bool shown)
{
    timeText_ = text;
    timeShown_ = shown;
}

void LogPictures::LevelUp(const std::string &text, const std::string &rank)
{
    levelText_ = text;
    levelRank_ = rank;
    levelAlpha_ = 255.f;
}

void LogPictures::Execute(uint32_t delta_time)
{
    const float fade = delta_time * blendSpeed_;
    for (auto it = lines_.begin(); it != lines_.end();)
        it = (it->alpha -= fade) <= 0.f ? lines_.erase(it) : std::next(it);
    for (auto &row : rows_)
        row.alpha = std::max(0.f, row.alpha - fade);
    if (lines_.empty())
        used_ = 0;
    levelAlpha_ = std::max(0.f, levelAlpha_ - delta_time * levelSpeed_);
}

void LogPictures::Draw()
{
    if (!rs_)
        return;
    if (timeShown_)
    {
        timeIcon_.Draw(rs_, WithAlpha(timeIconColor_, 255.f));
        rs_->ExtPrint(timeTextInfo_.font, WithAlpha(timeTextInfo_.color, 255.f), 0, PR_ALIGN_LEFT, true,
                      timeTextInfo_.scale, 0, 0, timeTextInfo_.x, timeTextInfo_.y, "%s", timeText_.c_str());
    }
    if (levelAlpha_ > 0.f)
    {
        levelBack_.Draw(rs_, WithAlpha(levelBackColor_, levelAlpha_));
        rs_->ExtPrint(levelTextInfo_.font, WithAlpha(levelTextInfo_.color, levelAlpha_), 0, PR_ALIGN_CENTER, true,
                      levelTextInfo_.scale, 0, 0, levelTextInfo_.x, levelTextInfo_.y, "%s", levelText_.c_str());
        rs_->ExtPrint(levelRankInfo_.font, WithAlpha(levelRankInfo_.color, levelAlpha_), 0, PR_ALIGN_CENTER, true,
                      levelRankInfo_.scale, 0, 0, levelRankInfo_.x, levelRankInfo_.y, "%s", levelRank_.c_str());
    }
    if (lines_.empty())
        return;
    for (auto &row : rows_)
        if (row.alpha > 0.f)
        {
            row.back.Draw(rs_, WithAlpha(minColor_, row.alpha));
            row.icon.Draw(rs_, WithAlpha(minColor_, row.alpha));
        }
    const bool right = right_ >= 0;
    for (const auto &line : lines_)
    {
        if (line.alpha <= 1.f)
            break;
        rs_->ExtPrint(font_, WithAlpha(color_, line.alpha), 0, right ? PR_ALIGN_RIGHT : PR_ALIGN_LEFT, true, fontScale_,
                      0, 0, right ? right_ : left_, static_cast<int32_t>(line.offset) + up_, "%s", line.text.c_str());
    }
}

void LogPictures::ReleaseTextures()
{
    if (!rs_)
        return;
    TEXTURE_RELEASE(rs_, backTexture_);
    TEXTURE_RELEASE(rs_, iconTexture_);
    TEXTURE_RELEASE(rs_, timeIcon_.texture);
    TEXTURE_RELEASE(rs_, levelBack_.texture);
    for (auto &row : rows_)
        row.back.texture = row.icon.texture = -1;
    for (int32_t *font : {&font_, &timeTextInfo_.font, &levelTextInfo_.font, &levelRankInfo_.font})
    {
        rs_->UnloadFont(*font);
        *font = -1;
    }
}

void LogPictures::Release()
{
    ReleaseTextures();
    lines_.clear();
    for (auto &row : rows_)
        row.alpha = 0.f;
    used_ = 0;
    levelAlpha_ = 0.f;
    timeShown_ = false;
}
