//    Spirenkov Maxim, 2005
//
//    WdmWindUI
//

#pragma once

#include "wdm_interface_object.h"
#include "bi_utils.h"

#include <optional>

class WdmWindUI : public WdmInterfaceObject
{
    // Construction, destruction
  public:
    WdmWindUI();
    ~WdmWindUI() override;

    // Reads the layout from the attributes; again when the scripts change it (MSG_WORLDMAP_INTERFACE_UPDATE)
    void SetAttributes(ATTRIBUTES *apnt);
    // Rendering
    void LRender(VRenderer *rs) override;

    // Encapsulation
  private:
    void ReleaseTextures();
    void DrawSeasonsRing(VRenderer *rs);

    // The seasons ring a game describes (worldMap.seasons_ring): a sector of a ring texture under the compass, the
    // texture turned by the season the scripts answer (WorldMap_GetSeasonsRingAngle).
    struct SeasonsRing
    {
        int32_t texture = -1;
        float x = 0.0f, y = 0.0f, radius = 0.0f, sector = 0.0f;
        uint32_t color = 0xffffffff;
    };
    SeasonsRing seasonsRing;
    // The wind's speed under the compass a game describes (worldMap.windText)
    std::optional<BITextInfo> windText;
    // The game's engine shows the wind's force (0..1) times 18 as that speed.
    static constexpr float kWindSpeedScale = 18.0f;

    int32_t frameTx = -1;
    float frameLeftPos, frameTopPos, frameWidth, frameHeight;
    uint32_t frameColor;

    int32_t skyTx = -1, skyMaskTx = -1;
    float skyLeftPos, skyTopPos, skyWidth, skyHeight;
    uint32_t skyColor;

    int32_t windBarTx = -1, windBarMaskTx = -1;
    float windBarLeftPos, windBarTopPos, windBarWidth, windBarHeight;
    uint32_t windBarColor;

    int32_t windPointerTx = -1;
    float windPointerLeftPos, windPointerTopPos, windPointerWidth, windPointerHeight;
    uint32_t windPointerColor;

    int32_t moraleTx = -1, moraleMaskTx = -1, moraleBarTx = -1;
    float moraleLeftPos, moraleTopPos, moraleWidth, moraleHeight;
    uint32_t moraleColor;

    int32_t dateFont;
    float morale{};
#ifdef STORM_TOUCH_UI
    bool androidMoraleValid = false, androidFoodValid = false;
#endif
    int32_t food{};
    std::optional<int32_t> rum;
    char month[12][128];

    int32_t coordTx = -1;
    float coordLeftPos, coordTopPos, coordWidth, coordHeight;
    uint32_t coordColor;

    BITextInfo dateText;    // font, scale and position for Date text in UI
    BITextInfo foodText;    // font, scale and position for Food text in UI
    BITextInfo rumText;     // font, scale and position for Rum text in UI
    BITextInfo stCoordText; // same for label/title above coordinates
    BITextInfo coordText;   // same for coordinates text

    int32_t nationFlagTx = -1;
    uint32_t nationFlagCount{8U};
    float nationFlagLeftPos, nationFlagTopPos, nationFlagWidth, nationFlagHeight;
    uint32_t nationFlagColor;

    float resizeRatio;
};
