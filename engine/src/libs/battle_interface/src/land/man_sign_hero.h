#pragma once

// The man sign of scripts that give the hero a sign of his own (ManSign.manstatemc*, Caribbean Legend): under the
// hero's portrait a laurel back and his rank, beside it a panel with the health and energy bars cut into segments,
// their "current/maximum" values, the heal on the way and the damage trail; an experience ring around every
// portrait, the officers' arcs, gun charges and the stun icon. The bars and values hide while the scripts say so
// (HideStates: full health and energy out of a fight).

#include "battle_man_sign.h"

#include <string>
#include <vector>

class BIManSign::HeroLayout
{
  public:
    HeroLayout(VRenderer *rs, ATTRIBUTES *manSign);
    ~HeroLayout();
    HeroLayout(const HeroLayout &) = delete;
    HeroLayout &operator=(const HeroLayout &) = delete;

    void Draw(const BIManSign &sign);
    // The command list's top line below the hero: lower while his bars show, and lower still under the air gauge.
    int32_t CommandListOffset(bool barsHidden, bool airGauge) const;

  private:
    struct Sprite
    {
        int32_t texture = -1;
        uint32_t color = 0xFF808080;
        FRECT uv{0.f, 0.f, 1.f, 1.f};
        FPOINT offset{0.f, 0.f};
        FPOINT size{128.f, 128.f};
    };
    struct Text
    {
        int32_t font = -1;
        uint32_t color = 0xFFFFFFFF;
        float scale = 1.f;
        int32_t x = 0, y = 0;
    };
    struct Quad
    {
        float left, top, width, height;
        FRECT uv;
        uint32_t color;
    };

    void ReadSprite(ATTRIBUTES *a, const char *prefix, Sprite &sprite, bool withTexture);
    void ReadText(ATTRIBUTES *a, const char *prefix, const char *scaleName, const char *offsetName, Text &text);
    void FollowAlarm(ATTRIBUTES *manSign);
    // A rectangle of `size` centred on `centre`, its top part and its right part cut off (their uv too).
    static Quad Cut(const FPOINT &centre, const FPOINT &size, const FRECT &uv, uint32_t color, float cutTop,
                    float cutRight);
    // The air left under water, below the energy bar (ManDescr::air).
    void DrawAirGauge(const FPOINT &heroPos, float air);
    void AddQuad(const Quad &quad);
    void Flush(int32_t texture, const char *technique);

    VRenderer *rs_;
    Sprite heroFace_, heroBack_, stateBack_, bars_, energyBar_, heroRankRing_, rankRing_, heroCharge_, charge_,
        heroStun_, stun_;
    FRECT chargeBackUV_{0.f, 0.f, 1.f, 1.f};
    float barRowHeight_ = 0.0625f;
    uint32_t hpSerifColor_ = 0xFFFFFFFF, energySerifColor_ = 0xFFFFFFFF;
    Text rank_, energyValue_, healthValue_;
    std::string alarmTexture_;
    int32_t alarmTextureId_ = -1;
    uint32_t alarmHigh_ = 0, alarmLow_ = 0;
    int32_t commandOffsetShown_ = 0, commandOffsetHidden_ = 0;
    int32_t airGaugeTexture_ = -1; // loaded when the hero first dives
    std::vector<BI_COLOR_VERTEX> vertices_;
};
