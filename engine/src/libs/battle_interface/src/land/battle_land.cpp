#ifdef STORM_TOUCH_UI
#include <platform/android_gameplay.hpp>
#include <platform/android_hud_presenter.hpp>
#endif
#include <platform/android_ui.hpp>
#include "battle_land.h"
#include "platform/android_land_diagnostics.hpp"
#include "battle_man_sign.h"
#include "../dynamic_interface.h"
#include "core.h"

#include <spdlog/spdlog.h>
#include "message.h"
#include "string_compare.hpp"
#include "shared/battle_interface/msg_control.h"
#include "shared/messages.h"

BATTLE_LAND_INTERFACE::BATTLE_LAND_INTERFACE() : m_bShowCommandos(false)
{
    m_pRS = nullptr;
    m_pManSign = nullptr;
}

BATTLE_LAND_INTERFACE::~BATTLE_LAND_INTERFACE()
{
    Release();
}

bool BATTLE_LAND_INTERFACE::Init()
{
    m_pRS = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!m_pRS)
    {
        throw std::runtime_error("Can`t create render service");
    }

    SetShowParameters();
    return true;
}

void BATTLE_LAND_INTERFACE::Execute(uint32_t delta_time) const
{
    CONTROL_STATE cs;

    if (m_bShowCommandos && m_pManSign)
    {
        if (!m_pManSign->IsActive())
        {
            core.Controls->GetControlState(BI_COMMANDS_ACTIVATE_LAND, cs);
            if (cs.state == CST_ACTIVATED)
            {
                m_pManSign->SetActive(true);
            }
        }
        else
        {
            m_pManSign->MakeControl();
        }
    }
}

void BATTLE_LAND_INTERFACE::Realize(uint32_t delta_time)
{
    if (m_bShowCommandos)
    {
        m_pRS->MakePostProcess();
        if (m_pManSign)
            m_pManSign->Draw(); // on Android it only publishes the vitals
        if (m_bShowEquipment && m_equipment
#ifdef STORM_TOUCH_UI
            && !storm::android::legacyDrawRefused("land equipment")
#endif
        )
        {
            if (ATTRIBUTES *equipment = AttributesPointer->GetAttributeClass("equipment"))
                m_equipment->Draw(equipment);
            else if (m_reportedMessages.insert(MSG_BATTLE_LAND_SHOW_EQUIPMENT).second)
                spdlog::error("BATTLE_LAND_INTERFACE: the equipment panel is shown but its attributes are gone");
        }
#ifdef STORM_TOUCH_UI
        // The land interface's images and texts are the touch HUD's (its location line from
        // publishWorldInfo below).
        if (!storm::android::legacyDrawRefused("land interface"))
#endif
        m_Images.Draw();
#ifdef STORM_TOUCH_UI
        std::string info;
        auto *texts = AttributesPointer ? AttributesPointer->GetAttributeClass("textinfo") : nullptr;
        if (texts) for (uint32_t i=0; i<texts->GetAttributesNum(); ++i) {
            auto *item=texts->GetAttributeClass(i);
            if (!item) continue;
            const auto name=item->GetThisName();
            const bool mobile=storm::iEquals(name,"islandname") || storm::iEquals(name,"villagename") ||
                storm::iEquals(name,"locationname") || storm::iEquals(name,"datatext") || storm::iEquals(name,"timetext");
            if (mobile) {
                const char *value=item->GetAttribute("text");
                if(value && *value) {
                    std::string_view display=value;
                    const auto colon=display.find(':');
                    if(colon!=std::string_view::npos) {
                        const auto prefix=display.substr(0,colon);
                        if(prefix=="Остров" || prefix=="Поселение" || prefix=="Дата" ||
                           storm::iEquals(prefix,"Island") || storm::iEquals(prefix,"Colony") || storm::iEquals(prefix,"Date")) {
                            display.remove_prefix(colon+1);
                            while(!display.empty() && display.front()==' ')display.remove_prefix(1);
                        }
                    }
                    if(!display.empty()){if(!info.empty())info+='\n';info+=display;}
                }
            }
        }
        storm::android::publishWorldInfo(storm::android::scriptText(info, "worldInfo"));
#else
        BIUtils::PrintTextInfoArray(m_TextInfo);
#endif
        if (m_bShowCrosshair)
            DrawCrosshair();
#ifdef STORM_TOUCH_UI
        storm::android::questTracked = m_questTracker && BIQuestTracker::Tracks(m_questTrackerTree);
#endif
        if (m_questTracker)
        {
            CONTROL_STATE cs;
            core.Controls->GetControlState("ShowQuestTracker", cs);
            if (cs.state == CST_ACTIVATED)
                m_bShowQuestTracker = !m_bShowQuestTracker;
            if (m_bShowQuestTracker && !m_questTracker->Update(m_questTrackerTree, m_questTrackerOffset))
                m_bShowQuestTracker = false;
        }
        // The tracker takes the place of the scripts' tutorial group.
        DynamicInterfaceService::Draw(DynamicInterfaceService::Host::Land, AttributesPointer, m_bShowQuestTracker ? "tutorial" : nullptr);
        if (m_bShowQuestTracker)
            m_questTracker->Draw();
    }
}

uint64_t BATTLE_LAND_INTERFACE::ProcessMessage(MESSAGE &message)
{
    const int32_t code = message.Long();
    switch (code)
    {
    case MSG_BATTLE_LAND_START:
        if (m_pManSign)
            m_pManSign->SetUpdate();
        break;

    case MSG_BATTLE_LAND_END:
        EndShow();
        break;

    case BI_IN_SET_COMMAND_MODE:
        if (m_bShowCommandos && m_pManSign)
        {
            auto comMode = message.Long();
            auto startTextureNumber = message.Long();
            auto startPictureNumber = message.Long();
            auto characterNum = message.Long();
        }
        break;

    case MSG_BATTLE_LAND_SET_SHOW: {
        const bool show = message.Long() != 0;
#ifdef STORM_TOUCH_UI
        // The scripts show the commands again one event after a dialogue ends (EVENT_DIALOG_EXIT),
        // after the touch HUD's refresh on leaving the dialogue found them hidden: a change of the list.
        if (show != m_bShowCommandos && m_pManSign)
            m_pManSign->MarkAndroidChanged();
#endif
        m_bShowCommandos = show;
        break;
    }

    case MSG_BATTLE_LAND_SET_MSGICONS:
        EnableMessageIcons(message.ScriptVariablePointer());
        break;

    case BI_MSG_ADD_NEWTEXTURE: {
        const std::string &param = message.String();
        const int hQ = message.Long();
        const int vQ = message.Long();
        if (m_pManSign)
            return m_pManSign->AddTexture(param.c_str(), hQ, vQ);
        return -1;
    }
    break;

    case MSG_BATTLE_LAND_MAKE_COMMAND: {
        const std::string &param = message.String();
        if (storm::iEquals(param, "cancel"))
        {
            if (m_pManSign)
                m_pManSign->ExecuteCommand(BI_MSG_COMMAND_DEACTIVATE);
        }
    }
    break;

    case BI_MSG_CARE_COMMANDLIST_UPDATE:
        m_pManSign->SetUpdate();
        break;

    case MSG_BATTLE_LAND_CROSSHAIR_SHOW:
        m_bShowCrosshair = message.Long() != 0;
        break;

    case MSG_BATTLE_LAND_SHOW_EQUIPMENT:
        m_bShowEquipment = message.Long() != 0;
        if (m_bShowEquipment && !m_equipment && m_reportedMessages.insert(code).second)
            spdlog::error("BATTLE_LAND_INTERFACE: the equipment panel is shown but the scripts describe none");
        break;

    case BI_MSG_SET_QUEST_TRACKER:
        m_questTrackerTree = message.AttributePointer();
        if (!m_questTrackerTree)
            spdlog::error("BATTLE_LAND_INTERFACE: the quest tracker is set without its tree");
        else if (!m_questTracker)
        {
            m_questTracker = std::make_unique<BIQuestTracker>(m_pRS, m_questTrackerTree);
            BIUtils::ReadPosFromAttr(AttributesPointer, "QuestTrackerOffset", m_questTrackerOffset.x,
                                     m_questTrackerOffset.y, 0, 0);
        }
        break;

    case MSG_BATTLE_LAND_SET_CHARACTER: {
        const int32_t man = message.Long();
        const entid_t character = message.EntityID();
        if (m_pManSign)
            m_pManSign->SetCharacter(man, character);
        break;
    }

    case MSG_BATTLE_LAND_SET_ICONTEX:
        // The game's own engine takes no action on it either: the icon textures come with the man sign's attributes.
        break;

    default:
        if (m_reportedMessages.insert(code).second)
            spdlog::error("BATTLE_LAND_INTERFACE: message {} is not handled", code);
        break;
    }
    return 0;
}

void BATTLE_LAND_INTERFACE::DrawCrosshair()
{
    if (!m_crosshair)
        m_crosshair = std::make_unique<BIImageRender>(m_pRS);
    m_crosshair->ReleaseAllImages();
    ATTRIBUTES *elements = AttributesPointer ? AttributesPointer->FindAClass(AttributesPointer, "crosshair.elements") : nullptr;
    if (!elements)
    {
        if (m_reportedMessages.insert(MSG_BATTLE_LAND_CROSSHAIR_SHOW).second)
            spdlog::error("BATTLE_LAND_INTERFACE: the crosshair is shown but has no elements");
        return;
    }
    for (uint32_t i = 0; i < elements->GetAttributesNum(); ++i)
        if (ATTRIBUTES *element = elements->GetAttributeClass(i))
            BIUtils::CreateImageElement(*m_crosshair, element);
    m_crosshair->Render();
}

void BATTLE_LAND_INTERFACE::Release()
{
#ifdef STORM_TOUCH_UI
    storm::android::questTracked = false;
    storm::android::publishWorldInfo("");
    storm::android::publishVitals(std::nullopt);
#endif
    m_pRS = nullptr;
    STORM_DELETE(m_pManSign);

    m_TextInfo.clear();
}

void BATTLE_LAND_INTERFACE::EndShow()
{
}

void BATTLE_LAND_INTERFACE::SetShowParameters()
{
    auto *const pA = AttributesPointer ? AttributesPointer->GetAttributeClass("Parameters") : nullptr;
    m_bShowCommandos = 0 != BIUtils::GetIntFromAttr(pA, "DoShowCommandos", true);

    m_pManSign = new BIManSign(GetId(), m_pRS);
    Assert(m_pManSign);
    m_pManSign->Init(AttributesPointer,
                     (AttributesPointer ? AttributesPointer->GetAttributeClass("ManSign") : nullptr));

    BIUtils::FillTextInfoArray(m_pRS, AttributesPointer ? AttributesPointer->GetAttributeClass("textinfo") : nullptr,
                               m_TextInfo);

    m_Images.Init(m_pRS, AttributesPointer ? AttributesPointer->GetAttributeClass("imageslist") : nullptr);

    if (ATTRIBUTES *equipment = AttributesPointer ? AttributesPointer->GetAttributeClass("equipment") : nullptr)
        m_equipment = std::make_unique<BILandEquipment>(m_pRS, equipment);
}

void BATTLE_LAND_INTERFACE::EnableMessageIcons(VDATA *pvdat)
{
}

#ifdef STORM_TOUCH_UI
#include "../../../xinterface/src/string_service.h"
#include "../../../core/src/data.h"
storm::android::LandCommandSource BATTLE_LAND_INTERFACE::ReadAndroidLand(storm::android::LandCommandsFrame &frame)
{
    storm::android::traceLandAdapter(4, std::string("show-commandos=") + (m_bShowCommandos ? "1" : "0") +
        " man-sign=" + (m_pManSign ? "1" : "0"));
    if (!m_bShowCommandos) return storm::android::LandCommandSource::Forbidden;
    return m_pManSign ? m_pManSign->ReadAndroidLand(frame) : storm::android::LandCommandSource::Missing;
}
bool BATTLE_LAND_INTERFACE::ExecuteAndroidLand(const storm::android::HudMenuRequest &request)
{
    return m_bShowCommandos && m_pManSign && m_pManSign->ExecuteAndroidLand(request);
}
void BATTLE_LAND_INTERFACE::CloseAndroidLand()
{
    if (m_pManSign) m_pManSign->CloseAndroidLand();
}
bool BATTLE_LAND_INTERFACE::TakeAndroidLandChanged()
{
    return m_pManSign && m_pManSign->TakeAndroidChanged();
}
namespace storm::android {
namespace {
BATTLE_LAND_INTERFACE *landOwner()
{
    auto *value = static_cast<VDATA *>(core.GetScriptVariable("objLandInterface"));
    return value ? dynamic_cast<BATTLE_LAND_INTERFACE *>(core.GetEntityPointer(value->GetEntityID())) : nullptr;
}
// Whose menu a tap acts on. The targets the open menu was built for (the NPC to talk to, the
// officer, the body, the door, the item underfoot) belong to it only while the menu is open,
// when the open menu holds the player still: a closed menu offers nothing but "open", and the
// player walking about must not make that tap stale, since it is not re-read while walking.
std::string landOwnerKey(BATTLE_LAND_INTERFACE *battle, bool active)
{
    const auto player = core.GetEntityId("Player");
    auto *character = core.Entity_GetAttributePointer(player);
    if (!character) return {};
    const char *location = character->GetAttribute("location");
    std::string key = std::to_string(battle->GetId()) + ":" + std::to_string(player) + ":" +
        std::to_string(core.GetEntityId("location")) + ":" + (location ? location : "");
    const auto add = [&](ATTRIBUTES *root, const char *path) {
        auto *a = root ? root->FindAClass(root, path) : nullptr;
        const std::string v = a && a->HasValue() ? std::string(a->GetValue()) : "";
        key += ":" + std::to_string(v.size()) + ":" + v;
    };
    for (const auto *path : {"id", "index"}) add(character, path);
    if (!active) return key;
    for (const auto *path : {"dialogready", "boxname", "activeItem", "activeItem.pick"}) add(character, path);
    auto *meta = battle->AttributesPointer ? battle->AttributesPointer->GetAttributeClass("AndroidLand") : nullptr;
    add(meta, "reload");
    auto *characters = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    for (const auto *path : {"dialog", "officer", "body"}) {
        add(meta, path);
        const int index = meta ? static_cast<int>(meta->GetAttributeAsDword(path, -1)) : -1;
        if (characters && index >= 0 && static_cast<uint32_t>(index) < characters->GetElementsNum()) {
            auto *entry = characters->GetArrayElement(index);
            key += ":" + std::to_string(entry ? entry->GetEntityID() : invalid_entity);
            add(characters->GetAClass(index), "id");
        }
    }
    return key;
}
}
void pollLandCommands(bool ready)
{
    auto *battle = landOwner();
    const bool changed = battle && battle->TakeAndroidLandChanged();
    bool fight = false;
    if (ready && battle) {
        const auto player = core.GetEntityId("Player");
        fight = player != invalid_entity && core.Send_Message(player, "ls", MSG_CHARACTER_EX_MSG, "IsFightMode") != 0;
    }
    if (landRefresh.due(ready, battle ? battle->GetId() : 0, changed, fight))
        refreshLandCommands(ready);
}
void refreshLandCommands(bool ready)
{
    auto *battle = landOwner();
    if (!ready || !battle) {
        traceLandAdapter(2, !ready ? "readiness-blocked" : "no-land-owner");
        if (battle) battle->CloseAndroidLand();
        landCommands.update({}, {}); return;
    }
    LandCommandsFrame frame;
    if (auto *strings = static_cast<VSTRSERVICE *>(core.GetService("STRSERVICE")))
        if (const auto *language = strings->GetLanguage()) frame.language = language;
    const auto source = battle->ReadAndroidLand(frame);
    if (source != LandCommandSource::Ready) {
        traceLandAdapter(2, source == LandCommandSource::Missing ? "missing-source" : "forbidden");
        if (landCommands.releaseUnavailableSource(source)) battle->CloseAndroidLand();
        return;
    }
    const auto key = landOwnerKey(battle, frame.active);
    if (key.empty()) { traceLandAdapter(2, "empty-owner-key"); battle->CloseAndroidLand(); landCommands.update({}, {}); return; }
    const auto ownerKey = key + ":list:" + frame.ownerIdentity;
    traceLandAdapter(2, "ready owner=" + std::to_string(battle->GetId()) + " active=" + (frame.active ? "1" : "0") +
        " complete=" + (frame.complete ? "1" : "0") + " items=" + std::to_string(frame.items.size()));
    landCommands.update(ownerKey, std::move(frame));
}
bool executeLandCommand(const HudMenuRequest &request)
{
    auto *battle = landOwner();
    const auto outcome = executeLandCommandWith(
        request, battle != nullptr, [] { refreshLandCommands(true); },
        [&] { return battle->ExecuteAndroidLand(request); });
    if (request.verb == "activateItem")
        core.Trace("land activation scene=%llu revision=%llu id=%s accepted=%d reason=%s",
            static_cast<unsigned long long>(request.scene), static_cast<unsigned long long>(request.revision),
            request.id.c_str(), outcome.accepted, outcome.reason);
    return outcome.accepted;
}

void closeLandCommands()
{
    if (auto *battle = landOwner()) battle->CloseAndroidLand();
    landCommands.update({}, {});
    landRefresh.force(); // the menu was emptied here, not by the scripts: ask them on the next poll
}
}
#endif
