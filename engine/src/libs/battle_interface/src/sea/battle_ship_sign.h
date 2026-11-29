#pragma once

#include "bi_defines.h"
#include "ships_list.h"
#include "target_panel.h"
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef STORM_TOUCH_UI
#include <platform/android_sea_orders.hpp>
#include <platform/android_ship_telemetry.hpp>
#endif

#define MAX_SHIP_QUANTITY 8

class BIShipCommandList;

// The flagship's own sign of scripts that describe it (ShipIcon.shipstatemc*, Caribbean Legend): the first ship
// takes a larger picture and laurel back, horizontal hull and sail bars on a panel of their own (hidden while
// the scripts say so), its own text sizes and command list offset; every ship's class is a cell of an
// eight-cell star strip instead of a cut of one picture.
struct BIShipSignSprite
{
    int32_t texture = -1;
    uint32_t color = ARGB(255, 128, 128, 128);
    FRECT uv{0.f, 0.f, 1.f, 1.f};
    FPOINT offset{0.f, 0.f};
    FPOINT size{128.f, 128.f};
};
struct BIFlagshipSign
{
    BIShipSignSprite back, stateBack;
    int32_t stateTexture = -1;
    uint32_t stateColor = ARGB(255, 128, 128, 128);
    BIShipSignSprite hp, sp; // their texture and colour are the state's
    FPOINT classOffset{0.f, 0.f};
    FPOINT classSize{128.f, 128.f};
    FPOINT shipSize{128.f, 128.f};
    float sailorScale = 1.f;
    POINT sailorOffset{0, 0};
    uint32_t nameColor = ARGB(255, 64, 64, 64);
    float nameScale = 1.f;
    POINT nameOffset{0, 0};
    int32_t commandListOffset = 0;
};

class BIShipIcon
{
  public:
    enum CommandType
    {
        Command_confirm,
        Command_left,
        Command_right,
        Command_up,
        Command_down,
        Command_cancel,

        Command_ForceDword = 0xffffffff
    };

    BIShipIcon(BIShipIcon &&) = delete;
    BIShipIcon(const BIShipIcon &) = delete;
    BIShipIcon(entid_t BIEntityID, VRenderer *pRS);
    ~BIShipIcon();

    void Draw();
    // The panel of the target the player's cannons are on (scripts with a flagship sign and BI_GetTargetPanelData).
    void DrawTargetPanel();
    void Init(ATTRIBUTES *pRoot, ATTRIBUTES *pA);

    size_t AddTexture(const char *pcTextureName, int32_t nCols, int32_t nRows) const;

    void Recollect();

    void SetUpdate()
    {
        m_bMakeUpdate = true;
#ifdef STORM_TOUCH_UI
        m_bAndroidChanged = true;
#endif
    }

    // BI_MSG_SHOW_SHIP_STATES: the flagship's hull and sail bars show (the scripts hide them on a sound ship).
    void SetFlagshipStatesShown(bool shown)
    {
        m_bFlagshipStatesShown = shown;
    }

    bool IsActive() const;
    void SetActive(bool bActive);
    void MakeControl();
    void ExecuteCommand(CommandType command);
#ifdef STORM_TOUCH_UI
    void ReadAndroidOrders(storm::android::SeaOrdersFrame &frame);
    // The list changed since the last call: the scripts' ship messages and refresh, the menu
    // opened or closed or a command executed (the touch HUD asks the scripts only then).
    bool TakeAndroidChanged() { return std::exchange(m_bAndroidChanged, false); }
    bool ExecuteAndroidOrder(const storm::android::HudMenuRequest &request);
    void CloseAndroidOrders();
    // The picture this ship sign draws for the character's ship (texture and atlas cell).
    std::optional<storm::android::ShipPicture> AndroidShipPicture(int32_t characterIndex);
#endif

  protected:
    void Release();
    int32_t CalculateShipQuantity();
    void UpdateBuffers(int32_t nShipQ);
    void FillIndexBuffer() const;
    void FillVertexBuffer();
    int32_t WriteSquareToVBuff(BI_COLOR_VERTEX *pv, const FRECT &uv, uint32_t color, const BIFPOINT &center,
                            const FPOINT &size);
    int32_t WriteSquareToVBuffWithProgress(BI_COLOR_VERTEX *pv, const FRECT &uv, uint32_t color, const BIFPOINT &center,
                                        const FPOINT &size, float fClampUp, float fClampDown, float fClampLeft,
                                        float fClampRight);
    void UpdateCommandList();

    int32_t GetCurrentCommandTopLine();
    int32_t GetCurrentCommandCharacterIndex();
    int32_t GetCurrentCommandMode() const;

    ATTRIBUTES *GetSailorQuantityAttribute(SHIP_DESCRIBE_LIST::SHIP_DESCR *pSD);
    float GetProgressShipHP(int32_t nShipNum) const;
    float GetProgressShipSP(int32_t nShipNum);
    float GetProgressShipClass(int32_t nShipNum);
    void GetShipUVFromPictureIndex(int32_t nPicIndex, FRECT &rUV);

    int32_t GetShipClass(int32_t nCharIdx);

    void ReadFlagship(ATTRIBUTES *pA);
    void FillFlagshipVertexBuffer(BI_COLOR_VERTEX *pV);
    void DrawFlagship();
    std::optional<BIFlagshipSign> m_flagship;
    std::unique_ptr<BITargetPanel> m_targetPanel;
    bool m_bFlagshipStatesShown = true;

    VRenderer *m_pRS;

    int32_t m_nVBufID;
    int32_t m_nIBufID;

    int32_t m_nMaxSquareQ;

    int32_t m_nBackTextureID;
    int32_t m_nBackSquareQ;
    uint32_t m_dwBackColor;
    FRECT m_rBackUV;
    BIFPOINT m_pntBackOffset;
    FPOINT m_pntBackIconSize;

    int32_t m_nShipStateTextureID;
    int32_t m_nShipStateSquareQ;
    uint32_t m_dwShipStateColor;
    FRECT m_rShipHPUV;
    BIFPOINT m_pntShipHPOffset;
    FPOINT m_pntShipHPIconSize;
    FRECT m_rShipSPUV;
    BIFPOINT m_pntShipSPOffset;
    FPOINT m_pntShipSPIconSize;

    int32_t m_nShipClassTextureID;
    int32_t m_nShipClassSquareQ;
    uint32_t m_dwShipClassColor;
    FRECT m_rShipClassUV;
    BIFPOINT m_pntShipClassOffset;
    FPOINT m_pntShipClassIconSize;
    std::vector<float> m_aClassProgress;

    int32_t m_nShipTextureID;
#ifdef STORM_TOUCH_UI
    std::string m_sShipTextureName; // the file behind m_nShipTextureID, for the touch HUD's picture
#endif
    int32_t m_nShipSquareQ;
    uint32_t m_dwShipColor;
    BIFPOINT m_pntShipOffset;
    FPOINT m_pntShipIconSize;
    uint32_t m_dwShipNCols;
    uint32_t m_dwShipNRows;

    struct ShipDescr
    {
        int32_t nCharacterIndex;
        FPOINT pntPos; // center
        ATTRIBUTES *pASailorQuantity;
        ATTRIBUTES *pAShip;
        int32_t nMaxHP;
        int32_t nMaxSP;
        FRECT rUV;
        std::string sShipName;
        int32_t nShipClass;
    } m_Ship[MAX_SHIP_QUANTITY];

    int32_t m_nShipQuantity;
    int32_t m_nCurrentShipIndex;
    int32_t m_nCommandListVerticalOffset;

    int32_t m_idSailorFont;
    uint32_t m_dwSailorFontColor;
    float m_fSailorFontScale;
    POINT m_SailorFontOffset;

    int32_t m_idShipNameFont;
    uint32_t m_dwShipNameFontColor;
    float m_fShipNameFontScale;
    POINT m_ShipNameFontOffset;

    bool m_bMakeUpdate;
#ifdef STORM_TOUCH_UI
    bool m_bAndroidChanged = true;
#endif

    ATTRIBUTES *m_pARoot;

    BIShipCommandList *m_pCommandList;
    entid_t m_idHostEntity;
    int32_t m_nCommandMode;
};
