#include "man_sign_hero.h"

#include "bi_utils.h"
#include "character_vitals.hpp"
#include "core.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace
{
// The bars texture's rows: hit points, energy, the damage trail (white, gold after a critical hit), the heal on the
// way (light red while fresh, dark red later), the same while poisoned (light green, dark green), the poisoned hit
// points; the serif tick lies in row 10 between u 0.475 and 0.525.
constexpr int kRowHp = 1, kRowEnergy = 2, kRowTrail = 3, kRowTrailCritical = 4, kRowHeal = 5, kRowFaded = 6,
              kRowPoisonHeal = 7, kRowPoisonHp = 8, kRowPoisonFaded = 9, kRowSerif = 10;
constexpr float kSerifU0 = 0.475f, kSerifU1 = 0.525f;
constexpr int32_t kMaxSerifs = 20;
// The stun icon's alpha at full stun.
constexpr float kStunAlpha = 170.f;

// Textures only: the vertex colour is not used.
constexpr const char *kTextureOnly = "battle_colorRectangle";
// Texture times twice the vertex colour.
constexpr const char *kTinted = "battle_tex_col_Rectangle";

// The air gauge: the panel is the texture's left half, the bar's grain its right half. A game whose scripts report
// "air" has this texture; they do not name it.
constexpr const char *kAirGaugeTexture = "interfaces\\le\\battle_interface\\AirGauge.tga";
constexpr float kAirGaugeDrop = 0.11f; // below the energy bar, in its widths
constexpr float kLowAir = 0.2f;

FRECT Row(const FRECT &uv, float rowHeight, int row)
{
    const float dv = static_cast<float>(row - 1) * rowHeight;
    return {uv.left, uv.top + dv, uv.right, uv.bottom + dv};
}

// Points of the man sign come as FPOINT and BIFPOINT.
template <class A, class B> FPOINT Add(const A &a, const B &b)
{
    return {a.x + b.x, a.y + b.y};
}
} // namespace

BIManSign::HeroLayout::HeroLayout(VRenderer *rs, ATTRIBUTES *a) : rs_(rs)
{
    const auto texture = [&](const char *name) { return BIUtils::GetTextureFromAttr(rs_, a, name); };
    const auto rect = [&](const char *name, FRECT &r) { BIUtils::ReadRectFromAttr(a, name, r, r); };
    const auto point = [&](const char *name, FPOINT &p) { BIUtils::ReadPosFromAttr(a, name, p.x, p.y, p.x, p.y); };
    const auto color = [&](const char *name, uint32_t &c) { c = a->GetAttributeAsDword(name, c); };

    color("manfacecolor", heroFace_.color);
    point("manface0offset", heroFace_.offset);
    point("manface0iconsize", heroFace_.size);

    heroBack_.texture = texture("backmctexturename");
    color("backmccolor", heroBack_.color);
    rect("backmcuv", heroBack_.uv);
    point("backmcoffset", heroBack_.offset);
    point("backmciconsize", heroBack_.size);

    stateBack_.texture = texture("manstatebacktexturename");
    color("manstatebackcolor", stateBack_.color);
    rect("manstatebackuv", stateBack_.uv);
    point("manstatebackoffset", stateBack_.offset);
    point("manstatebackiconsize", stateBack_.size);

    bars_.texture = texture("manstatemctexturename");
    color("manstatemccolor", bars_.color);
    rect("manmcbaruv", bars_.uv);
    point("manmchpoffset", bars_.offset);
    point("manvchpiconsize", bars_.size);
    point("manmcenegryoffset", energyBar_.offset);
    point("manmcenergyiconsize", energyBar_.size);
    barRowHeight_ = a->GetAttributeAsFloat("manmcbarrowheight", barRowHeight_);
    color("manhpserifcolor", hpSerifColor_);
    color("manenergyserifcolor", energySerifColor_);

    heroRankRing_.texture = texture("manrankratetexturename");
    color("manrankratecolor", heroRankRing_.color);
    rect("manrankratepuv", heroRankRing_.uv);
    rankRing_ = heroRankRing_;
    rankRing_.texture = -1; // one texture, released once
    point("manrankrate0offset", heroRankRing_.offset);
    point("manrankrate0iconsize", heroRankRing_.size);
    point("manrankrateoffset", rankRing_.offset);
    point("manrankrateiconsize", rankRing_.size);

    heroCharge_.texture = texture("gunchargetexturename");
    rect("gunchargeuv", heroCharge_.uv);
    rect("gunchargebackuv", chargeBackUV_);
    charge_ = heroCharge_;
    charge_.texture = -1;
    point("guncharge0offset", heroCharge_.offset);
    point("guncharge0iconsize", heroCharge_.size);
    point("gunchargeoffset", charge_.offset);
    point("gunchargeiconsize", charge_.size);

    heroStun_.texture = texture("stuntimer_texturename");
    color("stuntimer_color", heroStun_.color);
    rect("stuntimer_uv", heroStun_.uv);
    stun_ = heroStun_;
    stun_.texture = -1;
    point("stuntimer_mainoffset", heroStun_.offset);
    point("stuntimer_mainiconsize", heroStun_.size);
    point("stuntimer_offset", stun_.offset);
    point("stuntimer_iconsize", stun_.size);

    ReadText(a, "rankfont", "rank0fontscale", "rank0fontoffset", rank_);
    ReadText(a, "energyvaluefont", "energyvaluefontscale", "energyvaluefontoffset", energyValue_);
    ReadText(a, "healthvaluefont", "healthvaluefontscale", "healthvaluefontoffset", healthValue_);

    commandOffsetShown_ = static_cast<int32_t>(a->GetAttributeAsDword("commandlistverticaloffsetmain", 0));
    commandOffsetHidden_ = static_cast<int32_t>(a->GetAttributeAsDword("commandlistverticaloffsetmain0", 0));
    FollowAlarm(a);
}

BIManSign::HeroLayout::~HeroLayout()
{
    for (Sprite *s : {&heroBack_, &stateBack_, &bars_, &heroRankRing_, &heroCharge_, &heroStun_})
        TEXTURE_RELEASE(rs_, s->texture);
    TEXTURE_RELEASE(rs_, alarmTextureId_);
    TEXTURE_RELEASE(rs_, airGaugeTexture_);
    for (Text *t : {&rank_, &energyValue_, &healthValue_})
        FONT_RELEASE(rs_, t->font);
}

void BIManSign::HeroLayout::ReadText(ATTRIBUTES *a, const char *prefix, const char *scaleName, const char *offsetName,
                                     Text &text)
{
    const std::string name(prefix);
    text.font = BIUtils::GetFontIDFromAttr(a, (name + "id").c_str(), rs_, nullptr);
    text.color = a->GetAttributeAsDword((name + "color").c_str(), text.color);
    text.scale = a->GetAttributeAsFloat(scaleName, text.scale);
    BIUtils::ReadPosFromAttr(a, offsetName, text.x, text.y, text.x, text.y);
}

// The scripts switch the alarm's picture (alarm or stealth) and its colours (how close to being noticed) while the
// interface lives.
void BIManSign::HeroLayout::FollowAlarm(ATTRIBUTES *manSign)
{
    alarmHigh_ = manSign->GetAttributeAsDword("alarmhighcolor", 0);
    alarmLow_ = manSign->GetAttributeAsDword("alarmlowcolor", 0);
    const char *texture = manSign->GetAttribute("alarmtexturename");
    if (texture && alarmTexture_ != texture)
    {
        alarmTexture_ = texture;
        TEXTURE_RELEASE(rs_, alarmTextureId_);
        alarmTextureId_ = rs_->TextureCreate(texture);
    }
}

BIManSign::HeroLayout::Quad BIManSign::HeroLayout::Cut(const FPOINT &centre, const FPOINT &size, const FRECT &uv,
                                                       uint32_t color, float cutTop, float cutRight)
{
    const float left = centre.x - size.x * 0.5f;
    const float top = centre.y - size.y * 0.5f + size.y * cutTop;
    return {left,
            top,
            size.x - size.x * cutRight,
            centre.y + size.y * 0.5f - top,
            {uv.left, uv.top + (uv.bottom - uv.top) * cutTop, uv.right - (uv.right - uv.left) * cutRight, uv.bottom},
            color};
}

void BIManSign::HeroLayout::AddQuad(const Quad &q)
{
    if (q.width <= 0.f || q.height <= 0.f)
        return;
    const float r = q.left + q.width, b = q.top + q.height;
    const BI_COLOR_VERTEX lt{{q.left, q.top, 1.f}, 0.5f, q.color, q.uv.left, q.uv.top};
    const BI_COLOR_VERTEX lb{{q.left, b, 1.f}, 0.5f, q.color, q.uv.left, q.uv.bottom};
    const BI_COLOR_VERTEX rt{{r, q.top, 1.f}, 0.5f, q.color, q.uv.right, q.uv.top};
    const BI_COLOR_VERTEX rb{{r, b, 1.f}, 0.5f, q.color, q.uv.right, q.uv.bottom};
    vertices_.insert(vertices_.end(), {lt, lb, rt, rt, lb, rb});
}

void BIManSign::HeroLayout::Flush(int32_t texture, const char *technique)
{
    if (!vertices_.empty() && texture >= 0)
    {
        rs_->TextureSet(0, texture);
        rs_->DrawPrimitiveUP(D3DPT_TRIANGLELIST, BI_COLOR_VERTEX_FORMAT, static_cast<uint32_t>(vertices_.size() / 3),
                             vertices_.data(), sizeof(BI_COLOR_VERTEX), technique);
    }
    vertices_.clear();
}

int32_t BIManSign::HeroLayout::CommandListOffset(bool barsHidden, bool airGauge) const
{
    const int32_t offset = barsHidden ? commandOffsetHidden_ : commandOffsetShown_;
    return airGauge ? offset + static_cast<int32_t>(energyBar_.size.x * kAirGaugeDrop) : offset;
}

void BIManSign::HeroLayout::DrawAirGauge(const FPOINT &heroPos, float air)
{
    if (airGaugeTexture_ < 0)
        airGaugeTexture_ = rs_->TextureCreate(kAirGaugeTexture);
    const float width = energyBar_.size.x;
    const FPOINT energyAt = Add(heroPos, energyBar_.offset);
    const FPOINT centre{energyAt.x, energyAt.y + width * kAirGaugeDrop};
    air = std::clamp(air, 0.f, 1.f);

    const float panelWidth = width * 1.44f, panelHeight = panelWidth / 8.f;
    AddQuad({centre.x - width * 0.91f,
             centre.y - panelHeight * 0.5f,
             panelWidth,
             panelHeight,
             {0.f, 0.f, 0.5f, 1.f},
             0xFF808080});
    const float fillHeight = width * 0.08f;
    AddQuad({centre.x - width * 0.5f,
             centre.y - fillHeight * 0.5f,
             width * air,
             fillHeight,
             {0.5f, 0.25f, 0.5f + air * 0.5f, 0.75f},
             air > kLowAir ? 0xFF187078 : 0xFF804116});
    Flush(airGaugeTexture_, kTinted);

    // Two ticks part it in three, as the other bars.
    const FRECT tick = Row(bars_.uv, barRowHeight_, kRowSerif);
    const float tickWidth = tick.right - tick.left;
    const FRECT serifUV{tick.left + tickWidth * kSerifU0, tick.top, tick.left + tickWidth * kSerifU1, tick.bottom};
    for (int i = 1; i <= 2; ++i)
        AddQuad({centre.x - width * 0.525f + static_cast<float>(i) * width / 3.f, centre.y - fillHeight * 0.5f,
                 width * 0.05f, fillHeight, serifUV, 0xFF808080});
    Flush(bars_.texture, kTinted);
}

void BIManSign::HeroLayout::Draw(const BIManSign &sign)
{
    const int32_t men = sign.m_nManQuantity;
    if (men <= 0)
        return;
    if (ATTRIBUTES *manSign = sign.m_pARoot ? sign.m_pARoot->GetAttributeClass("ManSign") : nullptr)
        FollowAlarm(manSign);

    const auto add = [this](const Quad &q) { AddQuad(q); };
    const auto whole = [&](const FPOINT &centre, const FPOINT &size, const FRECT &uv, uint32_t color) {
        add(Cut(centre, size, uv, color, 0.f, 0.f));
    };
    const auto chargeCut = [&](int32_t shots) {
        const auto &progress = sign.m_aChargeProgress;
        return 1.f - (shots >= 0 && shots < static_cast<int32_t>(progress.size()) ? progress[shots] : 0.f);
    };
    const ManDescr &hero = sign.m_Man[0];
    const FPOINT heroPos = hero.pntPos;

    // First, so that the portrait's frame lies over the panel's end.
    if (hero.air >= 0.f)
        DrawAirGauge(heroPos, hero.air);

    for (int32_t n = 0; n < men; ++n)
    {
        const ManDescr &man = sign.m_Man[n];
        if (n == 0)
            whole(Add(man.pntPos, heroFace_.offset), heroFace_.size, man.rUV, heroFace_.color);
        else
            whole(Add(man.pntPos, sign.m_pntManPicOffset), sign.m_pntManPicIconSize, man.rUV, sign.m_dwManFaceColor);
        Flush(man.nTexture, kTextureOnly);
    }

    if (sign.m_bIsAlarmOn || sign.m_bIsStealthOn)
    {
        whole(Add(heroPos, sign.m_pntAlarmOffset), sign.m_pntAlarmIconSize, sign.m_rAlarmUV,
              GetColorByFactor(alarmLow_, alarmHigh_, sign.m_fAlarmTime));
        Flush(alarmTextureId_, kTinted);
    }

    for (int32_t n = 0; n < men; ++n)
        add(Cut(Add(sign.m_Man[n].pntPos, sign.m_pntGunReloadOffset), sign.m_pntGunReloadIconSize, sign.m_rGunReloadUV,
                0xFF000000 | (sign.m_dwGunReloadBackColor & 0xFFFFFF), 1.f - sign.m_Man[n].fGunProgress, 0.f));
    Flush(sign.m_nGunReloadTextureID, kTinted);

    if (!hero.bHideStates)
    {
        whole(Add(heroPos, stateBack_.offset), stateBack_.size, stateBack_.uv, stateBack_.color);
        Flush(stateBack_.texture, kTextureOnly);
    }
    whole(Add(heroPos, heroBack_.offset), heroBack_.size, heroBack_.uv, heroBack_.color);
    Flush(heroBack_.texture, kTextureOnly);
    for (int32_t n = 1; n < men; ++n)
        whole(Add(sign.m_Man[n].pntPos, sign.m_pntBackOffset), sign.m_pntBackIconSize, sign.m_rBackUV,
              sign.m_dwBackColor);
    Flush(sign.m_nBackTextureID, kTextureOnly);

    const std::optional<storm::location::CharacterVitals> live =
        storm::location::CharacterVitalsOf(sign.m_characters[0]);
    if (!hero.bHideStates)
    {
        const storm::location::CharacterVitals v = live.value_or(storm::location::CharacterVitals{});
        const FPOINT hpAt = Add(heroPos, bars_.offset);
        const FPOINT energyAt = Add(heroPos, energyBar_.offset);
        const auto row = [&](int r) { return Row(bars_.uv, barRowHeight_, r); };
        if (v.heal > 0.f)
            add(Cut(hpAt, bars_.size,
                    row(v.poisoned ? (v.healActive ? kRowPoisonHeal : kRowPoisonFaded)
                                   : (v.healActive ? kRowHeal : kRowFaded)),
                    bars_.color, 0.f, 1.f - v.heal));
        if (v.trail > 0.f)
            add(Cut(hpAt, bars_.size,
                    row(v.trailMoving ? (v.poisoned ? kRowPoisonFaded : kRowFaded)
                                      : (v.critical ? kRowTrailCritical : kRowTrail)),
                    bars_.color, 0.f, 1.f - v.trail));
        add(Cut(hpAt, bars_.size, row(v.poisoned ? kRowPoisonHp : kRowHp), bars_.color, 0.f, 1.f - hero.fHealth));
        add(Cut(energyAt, energyBar_.size, row(kRowEnergy), bars_.color, 0.f, 1.f - hero.fEnergy));
        Flush(bars_.texture, kTextureOnly);

        const FRECT tick = row(kRowSerif);
        const float tickWidth = tick.right - tick.left;
        const FRECT serifUV{tick.left + tickWidth * kSerifU0, tick.top, tick.left + tickWidth * kSerifU1, tick.bottom};
        const auto serifs = [&](const FPOINT &centre, const FPOINT &size, int32_t count, uint32_t color) {
            count = std::clamp(count, 0, kMaxSerifs);
            const float step = size.x / (static_cast<float>(count) + 1.f);
            const float left = centre.x - size.x * 0.5f, top = centre.y - size.y * 0.5f;
            for (int32_t i = 1; i <= count; ++i)
                add({left + static_cast<float>(i) * step - size.x * 0.025f, top, size.x * 0.05f, size.y, serifUV,
                     color});
        };
        serifs(hpAt, bars_.size, v.hpSegments, hpSerifColor_);
        serifs(energyAt, energyBar_.size, v.energySegments, energySerifColor_);
        Flush(bars_.texture, kTinted);

        if (live)
        {
            const auto value = [&](const Text &text, int32_t cur, int32_t max) {
                if (text.font >= 0)
                    rs_->ExtPrint(text.font, text.color, 0, PR_ALIGN_CENTER, true, text.scale, 0, 0,
                                  static_cast<int32_t>(heroPos.x) + text.x, static_cast<int32_t>(heroPos.y) + text.y,
                                  "%d/%d", cur, max);
            };
            value(energyValue_, live->curEnergy, live->maxEnergy);
            value(healthValue_, live->curHp, live->maxHp);
        }
    }

    for (int32_t n = 1; n < men; ++n)
    {
        const ManDescr &man = sign.m_Man[n];
        add(Cut(Add(man.pntPos, sign.m_pntManHPOffset), sign.m_pntManHPIconSize, sign.m_rManHPUV,
                sign.m_dwManStateColor, 1.f - man.fHealth, 0.f));
        add(Cut(Add(man.pntPos, sign.m_pntManEnergyOffset), sign.m_pntManEnergyIconSize, sign.m_rManEnergyUV,
                sign.m_dwManStateColor, 1.f - man.fEnergy, 0.f));
    }
    Flush(sign.m_nManStateTextureID, kTextureOnly);

    for (int32_t n = 0; n < men; ++n)
    {
        const Sprite &ring = n == 0 ? heroRankRing_ : rankRing_;
        add(Cut(Add(sign.m_Man[n].pntPos, ring.offset), ring.size, ring.uv, ring.color, 0.f,
                1.f - sign.m_Man[n].fRankRate));
    }
    Flush(heroRankRing_.texture, kTextureOnly);

    for (int32_t n = 0; n < men; ++n)
    {
        const ManDescr &man = sign.m_Man[n];
        const Sprite &charge = n == 0 ? heroCharge_ : charge_;
        const FPOINT at = Add(man.pntPos, charge.offset);
        add(Cut(at, charge.size, chargeBackUV_, charge.color, 0.f, chargeCut(man.nShootMax)));
        add(Cut(at, charge.size, charge.uv, charge.color, 0.f, chargeCut(man.nShootCurrent)));
    }
    Flush(heroCharge_.texture, kTextureOnly);

    for (int32_t n = 0; n < men; ++n)
    {
        const auto vitals = storm::location::CharacterVitalsOf(sign.m_characters[n]);
        const auto alpha = vitals ? static_cast<uint32_t>(std::clamp(vitals->stun * kStunAlpha, 0.f, 255.f)) : 0u;
        if (alpha == 0)
            continue;
        const Sprite &stun = n == 0 ? heroStun_ : stun_;
        whole(Add(sign.m_Man[n].pntPos, stun.offset), stun.size, stun.uv, (alpha << 24) | (stun.color & 0xFFFFFF));
    }
    Flush(heroStun_.texture, kTinted);

    if (hero.nSlotIndex == 0 && rank_.font >= 0)
        rs_->ExtPrint(rank_.font, rank_.color, 0, PR_ALIGN_CENTER, true, rank_.scale, 0, 0,
                      static_cast<int32_t>(heroPos.x) + rank_.x, static_cast<int32_t>(heroPos.y) + rank_.y, "%i",
                      hero.nRank);
}
