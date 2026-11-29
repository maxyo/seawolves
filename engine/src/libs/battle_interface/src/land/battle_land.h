#pragma once

#include "bi_utils.h"
#include "bi_defines.h"
#include "../image/img_render.h"
#include "../quest_tracker.h"
#include "land_equipment.h"

#include <memory>
#include <set>
#ifdef STORM_TOUCH_UI
#include <platform/android_land_commands.hpp>
#endif

class BIManSign;

class BATTLE_LAND_INTERFACE : public Entity
{
    // metods
  public:
    BATTLE_LAND_INTERFACE();
    ~BATTLE_LAND_INTERFACE() override;
    bool Init() override;
    void Execute(uint32_t delta_time) const;
    void Realize(uint32_t delta_time);
    uint64_t ProcessMessage(MESSAGE &message) override;
#ifdef STORM_TOUCH_UI
    storm::android::LandCommandSource ReadAndroidLand(storm::android::LandCommandsFrame &frame);
    bool ExecuteAndroidLand(const storm::android::HudMenuRequest &request);
    void CloseAndroidLand();
    bool TakeAndroidLandChanged();
#endif

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::execute:
            Execute(delta);
            break;
        case Stage::realize:
            Realize(delta);
            break;
        }
    }

  protected:
    void SetShowParameters();
    void EndShow();
    void Release();
    void EnableMessageIcons(VDATA *pvdat);
    void DrawCrosshair();
    // data
  protected:
    VRenderer *m_pRS;
    bool m_bShowCommandos;

    BIManSign *m_pManSign;

    std::vector<BITextInfo> m_TextInfo;

    BIImagesInfo m_Images;

    // The aiming crosshair: the elements of the attribute "crosshair.elements", re-read every frame while shown.
    bool m_bShowCrosshair = false;
    std::unique_ptr<BIImageRender> m_crosshair;

    // The equipment panel, when the scripts describe one; drawn while they ask for it (MSG_BATTLE_LAND_SHOW_EQUIPMENT).
    std::unique_ptr<BILandEquipment> m_equipment;
    bool m_bShowEquipment = false;

    // The quest tracker the scripts set (BI_MSG_SET_QUEST_TRACKER), shown and hidden by the control "ShowQuestTracker".
    std::unique_ptr<BIQuestTracker> m_questTracker;
    ATTRIBUTES *m_questTrackerTree = nullptr;
    POINT m_questTrackerOffset{};
    bool m_bShowQuestTracker = false;

    std::set<int32_t> m_reportedMessages;
};
