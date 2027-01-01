#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <memory>
#include "options_parser.hpp"
#include "app_script_events.hpp"

#include <SDL2/SDL.h>

#include "xinterface.h"
#include "screen_additions.hpp"
#include "screen_section.hpp"
#include "profiler.hpp"
#include "load_watch.hpp"
#include "save_autosave.hpp"
#include "save_description.hpp"
#include "save_record.hpp"
#include <set>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "platform/layer_files.hpp"
#include "platform/storage.hpp"
#include "tooltip_layout.hpp"

#include <filesystem>
#include "back_scene/back_scene.h"
#include "help_chooser/help_chooser.h"
#include "info_handler.h"
#include "string_compare.hpp"
#include "nodes/all_xi_node.h"
#include "string_service/obj_str_service.h"
#include "string_service/str_service.h"
#include "xservice.h"
#include <cstdio>
#include "mobile_action_frame.hpp"
// Save facts (the hero and location in each save's description) are game data on every platform.
#include "mobile_save_facts.hpp"
#include "save_identity.hpp"
#ifdef STORM_TOUCH_UI
#include "mobile_image_bridge.hpp"
#include "mobile_inventory.hpp"
#include "mobile_save_list.hpp"
#include "mobile_table_game.hpp"
#include "mobile_goods_transfer.hpp"
#include "mobile_sails_gerald.hpp"
#include "mobile_alchemy.hpp"
#include "mobile_owner_bridge.hpp"
#include "mobile_interface_model.hpp"
#include "mobile_variable_reads.hpp"
#include "platform/debug_switch.hpp"
#include <chrono>
static std::optional<storm::mobile::SaveListCapability::Target> deferredSaveAction;
static uint64_t deferredSaveRequest = 0; // the UI's request of deferredSaveAction, answered when it is retried
// Drops the deferred save-list action: its request is refused with `reason`.
static void DropDeferredSave(const char *reason)
{
    if (deferredSaveAction)
        storm::android::ui::answer(deferredSaveRequest, false, reason);
    deferredSaveAction.reset();
    deferredSaveRequest = 0;
}
static std::chrono::steady_clock::time_point deferredSaveDeadline;
// How long a save-list action waits for its record's slot to become selectable: the game's loader fills a slot every
// 50 ms (save_load.c SAVEIMAGE_UPDATE_TIME), ten on a page, so a record that is not selectable after this never will be.
// Shorter than the UI's answer timeout (ui router kAnswerSeconds, 5 s): the refusal reaches the screen, which tells the
// player.
static constexpr std::chrono::seconds kDeferredSaveWait{2};
#include "android_newgame.hpp"
#include "platform/android_ui.hpp"
#include "platform/android_hud_presenter.hpp"
static storm::mobile::InventoryEquipCapability inventoryEquipCapability;
#endif
#ifdef STORM_TOUCH_UI
// The Android host knows the interface on screen (mobile_save_list.hpp declares this).
std::optional<storm::mobile::SaveListSnapshot> storm::mobile::ReadSaveList()
{
    if (storm::android::mobileScreen != "save_load") return {};
    const auto number = [](const char *name, int32_t &value) {
        auto *v = static_cast<VDATA *>(core.GetScriptVariable(name)); return v && v->Get(value);
    };
    auto *profile = static_cast<VDATA *>(core.GetScriptVariable("currentProfile"));
    auto *container = static_cast<VDATA *>(core.GetScriptVariable("g_oSaveContainer"));
    const char *name = nullptr; int32_t count, selected;
    if (!profile || !profile->Get(name) || !name || !container || !container->GetAClass() ||
        !number("g_nSaveQuantity", count) || !number("g_nCurrentSaveIndex", selected) ||
        count < 0 || count > 10000) return {};
    // Whether the window writes a record: its own title, which the game sets before it lists them.
    const char *title = XINTERFACE::pThis ? static_cast<const char *>(XINTERFACE::pThis->AttributesPointer->GetAttribute("title")) : nullptr;
    if (!title) return {};
    const bool saving = std::string_view(title) == "titleSave";
    storm::mobile::SaveListSnapshot result{storm::android::mobileScreenRevision, name, {}, selected, saving, {}};
    for (int i = 0; i < count; ++i)
    {
        auto *entry = container->GetAClass()->GetAttributeClass(("s" + std::to_string(i)).c_str());
        const char *file = entry ? static_cast<const char *>(entry->GetAttribute("savename")) : nullptr;
        if (!file || !*file) return {};
        result.files.emplace_back(file);
    }
    if (result.saving)
    {
        // A save goes to the profile of the game in progress: its records are the rows.
        for (const auto &file : result.files)
            result.records.push_back({result.profile, file});
        return result;
    }
    // Loading: every profile's records (no profiles in this port). The folders are scanned
    // again only when the game's own list changed (a save deleted, another profile chosen).
    static std::tuple<uint64_t, std::string, std::vector<std::string>> scanned{~0ull, {}, {}};
    static std::vector<storm::mobile::SaveRecord> records;
    if (std::get<0>(scanned) != result.revision || std::get<1>(scanned) != result.profile || std::get<2>(scanned) != result.files)
    {
        scanned = {result.revision, result.profile, result.files};
        records = storm::mobile::SaveRecordsOfAllProfiles();
    }
    result.records = records;
    return result;
}

// The game's profile list (save_load.c FillProfileList: PlayerProfile.profile_<i>).
static int SaveProfileIndex(const std::string &profile)
{
    auto *player = static_cast<VDATA *>(core.GetScriptVariable("PlayerProfile"));
    ATTRIBUTES *profiles = player ? player->GetAClass() : nullptr;
    const int count = profiles ? static_cast<int>(profiles->GetAttributeAsDword("profilesQuantity", 0)) : 0;
    for (int i = 0; i < count; ++i)
        if (const char *name = profiles->GetAttribute(("profile_" + std::to_string(i)).c_str());
            name && storm::mobile::SameProfile(profile, name))
            return i;
    return -1;
}

bool storm::mobile::ChooseSaveProfile(const std::string &profile)
{
    const int index = SaveProfileIndex(profile);
    ATTRIBUTES *gameInterface = XINTERFACE::pThis ? XINTERFACE::pThis->AttributesPointer : nullptr;
    if (index < 0 || !gameInterface)
    {
        core.Trace("ERROR save_load: profile '%s' is not in the game's profile list", profile.c_str());
        return false;
    }
    gameInterface->CreateSubAClass(gameInterface, "profile_window_list")->SetAttribute("select", std::to_string(index + 1));
    // The chooser's own button: ProcChooseProfile, SetCurrentProfile and the chooser closed.
    core.Event("eProfileBtnAction", "ls", ACTION_ACTIVATE, "PROFILE_WINDOW_BTN_CHOOSE");
    const auto state = ReadSaveList();
    return state && storm::mobile::SameProfile(state->profile, profile);
}
#endif

#ifdef STORM_TOUCH_UI
// The slots of the open save window (mobile_save_list.hpp SaveSlots): frames that carry their own buttons, or pictures.
static storm::mobile::SaveSlots OpenSaveSlots()
{
    return XINTERFACE::pThis && XINTERFACE::pThis->FindNode("DELETEBUTTON1", nullptr) ? storm::mobile::SaveSlots::Frames
                                                                                       : storm::mobile::SaveSlots::Pictures;
}

// No profiles in this port. The game's profile chooser (save_load.c opens it
// on a load from the main menu when there is more than one profile folder) never reaches the
// player: it is answered at once (mobile_save_list.hpp ProfileToChoose). Whenever the list is
// idle the opening's profile is the game's current one again: another profile becomes current
// only to load or delete one of its records (SelectSaveTarget), and a deletion must not leave
// the game in progress saving into another profile. The game's own SetCurrentProfile (on
// opening, or through the chooser) is the only one of an opening: each runs LoadGameOptions.
void XINTERFACE::MobileKeepSaveProfile()
{
    static uint64_t opening = ~0ull;
    static std::string profile, newest;
    static bool listed = false;
    if (opening != storm::android::mobileScreenRevision)
    {
        opening = storm::android::mobileScreenRevision;
        auto *player = static_cast<VDATA *>(core.GetScriptVariable("PlayerProfile"));
        const char *name = player && player->GetAClass() ? static_cast<const char *>(player->GetAClass()->GetAttribute("name")) : nullptr;
        profile = name ? name : "";
        listed = !profile.empty() && SaveProfileIndex(profile) >= 0;
        const auto records = storm::mobile::SaveRecordsOfAllProfiles();
        newest = records.empty() ? std::string() : records.front().profile;
        if (!listed)
            spdlog::warn("save_load: the game's profile '{}' has no save folder; it stays current, and the profile "
                         "chooser (if the game opens it) is answered with {}",
                         profile, newest.empty() ? std::string("nothing (there is no record)") : "the newest record's profile '" + newest + "'");
    }
    const auto window = [this](const char *name) {
        auto *node = FindNode(name, nullptr);
        return node && node->m_nNodeType == NODETYPE_WINDOW ? static_cast<CXI_WINDOW *>(node) : nullptr;
    };
    CXI_WINDOW *chooser = window("PROFILE_WINDOW"), *main = window("MAIN_WINDOW");
    const bool chooserOpen = chooser && chooser->GetShow();
    const bool idle = main && main->GetActive() && !chooserOpen && !deferredSaveAction;
    if (!chooserOpen && !idle)
        return;
    const auto state = storm::mobile::ReadSaveList();
    const std::string target = storm::mobile::ProfileToChoose(
        chooserOpen, profile, listed, newest, state ? std::optional<std::string>(state->profile) : std::nullopt);
    if (!target.empty())
        storm::mobile::ChooseSaveProfile(target);
}
#endif

#define CHECK_FILE_NAME "PiratesReadme.txt"

#define TT_TITLE_OFFSET 4
#define TT_TITLE_HEIGHT 32
#define TT_TITLE_STRING_OFFSET 2
#define TT_PIC_UP_OFFSET 8
#define TT_PIC_DOWN_OFFSET 8
#define TT_TEX1_UP_OFFSET 8
#define TT_TEX1_DOWN_OFFSET 8
#define TT_TEX2RECT_UP_OFFSET 4
#define TT_TEX2RECT_DOWN_OFFSET 4
#define TT_TEX2_UP_OFFSET 8
#define TT_TEX2_DOWN_OFFSET 8
#define TT_TEX3_UP_OFFSET 8
#define TT_TEX3_DOWN_OFFSET 8
#define TT_FRAME_DOWN_OFFSET 8
#define TT_TEX4_UP_OFFSET 8
#define TT_TEX4_DOWN_OFFSET 8
#define TT_TEX4RECT_UP_OFFSET 4
#define TT_TEX4RECT_DOWN_OFFSET 4

#define DEFAULT_IMODE 0
#define CONTEXTHELP_IMODE 1

#define MIN_SCALE 0.1f
#define MAX_SCALE 3.0f

static bool g_bIExclusiveMode = false;
static bool DiskCheck = false;

char *XI_ParseStr(char *inStr, char *buf, size_t bufSize, char devChar = ',')
{
    if (bufSize <= 0 || buf == nullptr)
        return inStr;
    if (inStr == nullptr)
    {
        buf[0] = 0;
        return nullptr;
    }
    auto curSize = 0;
    char *curStr;
    for (curStr = inStr; *curStr != 0; curStr++)
    {
        if (*curStr == ' ' && curSize == 0)
            continue;
        if (*curStr == devChar || *curStr == 0)
            break;
        if (curSize < static_cast<int>(bufSize) - 1)
            buf[curSize++] = *curStr;
    }
    buf[curSize] = 0;
    if (*curStr == devChar)
        curStr++;
    return curStr;
}

bool CheckPCcd();

XINTERFACE *XINTERFACE::pThis = nullptr;

XINTERFACE::XINTERFACE()
{
    pThis = this;

    pQuestService = nullptr;
    pPictureService = nullptr;
    pStringService = nullptr;
    bActive = true;

    pRenderService = nullptr;
    m_pNodes = nullptr;
    m_pCurNode = nullptr;
    m_pContHelp = nullptr;
    m_pTriggerNode = nullptr;
    m_pMonocracyNode = nullptr;

    oldKeyState.dwKeyCode = -1;
    m_bMouseClick = false;
    m_bDblMouseClick = false;

    m_nStringQuantity = 0;
    m_imgLists = nullptr;

    m_bShowPrevTexture = false;


    m_nColumnQuantity = 15;
    m_fWaveAmplitude = 0.1f;
    m_fWavePhase = 0.4f;
    m_fWaveSpeed = 0.2f;
    m_nBlendStepMax = 0x100;
    m_nBlendSpeed = 4;

    m_bNotFirstPress = false;
    m_nPressDelay = 0;
    m_nMaxPressDelay = 300;

    m_nMouseLastClickTimeCur = 0;
    m_nMouseLastClickTimeMax = 300;

    m_bUse = false;
    m_bShowMouse = false;

    m_fBlindFactor = 0.f;
    m_bBlindUp = true;
    bDisableControl = true;

    m_dwCurDeltaTime = 0;
    m_dwGameTimeSec = 0;
    m_dwGameTimeMin = 0;
    m_dwGameTimeHour = 0;

    m_nInterfaceMode = DEFAULT_IMODE;
    m_idHelpTexture = -1;
    m_dwContHelpColor = ARGB(255, 128, 128, 128);
    m_frectDefHelpTextureUV = FXYRECT(0.0, 0.0, 1.0, 1.0);
    m_strDefHelpTextureFile = nullptr;
    DiskCheck = true; // false;

    m_pMouseWeel = nullptr;

    m_pSaveFindRoot = nullptr;

    m_pEditor = nullptr;

    m_pCurToolTipNode = nullptr;
    m_pMouseNode = nullptr;
}

XINTERFACE::~XINTERFACE()
{
#ifdef STORM_TOUCH_UI
    // A load deletes every entity before the game's own release of its open interface (Caribbean Legend's load
    // from the save window): the interface ends with this entity, or gameplay waits for a screen nobody shows.
    if (!storm::android::mobileScreen.empty())
    {
        spdlog::info("UI: interface {} ended with the interface entity (deleted before its release)",
                     storm::android::mobileScreen);
        MobileScreenEnded();
    }
#endif
    core.Controls->SetInterfaceCursor(false);
    ReleaseOld();

    if (pPictureService != nullptr)
    {
        pPictureService->ReleaseAll();
        delete pPictureService;
        pPictureService = nullptr;
    }

    STORM_DELETE(pQuestService);
    STORM_DELETE(m_pEditor);

    ReleaseSaveFindList();
}

bool XINTERFACE::Init()
{
    SetDevice();
    return true;
}

void XINTERFACE::SetDevice()
{

    g_idInterface = GetId();
    m_UtilContainer.Init();

    pRenderService = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!pRenderService)
    {
        throw std::runtime_error("No service: renderer");
    }

    pStringService = static_cast<VSTRSERVICE *>(core.GetService("STRSERVICE"));
    if (!pStringService)
    {
        throw std::runtime_error("No service: strservice");
    }

    LoadIni();

    // Create pictures and string lists service
    pPictureService = new XSERVICE;
    if (pPictureService == nullptr)
    {
        throw std::runtime_error("Not memory allocate");
    }
    pPictureService->Init(pRenderService, dwScreenWidth, dwScreenHeight);

    pQuestService = new storm::QuestFileReader;
    if (pQuestService == nullptr)
    {
        throw std::runtime_error("Not memory allocate");
    }
    auto *pvd = core.Event("GetQuestTextFileName", "");
    if (pvd != nullptr)
    {
        const int nq = pvd->GetElementsNum();
        const char *pstr;
        for (auto i = 0; i < nq; i++)
        {
            pvd->Get(pstr, i);
            pQuestService->SetQuestTextFileName(pstr);
        }
    }
    // Caribbean Legend names no files: its quest book is the language's QuestBook folder
    for (const auto &file : pStringService->LanguageFiles("QuestBook"))
        pQuestService->SetQuestTextFileName(file);

    core.SetLayerType(INTERFACE_EXECUTE, layer_type_t::execute);
    core.SetLayerType(INTERFACE_REALIZE, layer_type_t::realize);

    if (AttributesPointer)
    {
        auto *pA = AttributesPointer->GetAttributeClass("GameTime");
        if (pA)
        {
            m_dwGameTimeSec = pA->GetAttributeAsDword("sec", 0);
            m_dwGameTimeMin = pA->GetAttributeAsDword("min", 0);
            m_dwGameTimeHour = pA->GetAttributeAsDword("hour", 0);
        }
    }

    m_pMouseWeel = core.Event("evGetMouseWeel");

    m_pEditor = new GIEditor(this);

}

void XINTERFACE::Execute(uint32_t)
{
    m_UtilContainer.FrameUpdate();

    auto Delta_Time = core.GetRDeltaTime();
    // the one fact that makes the mouse an absolute pointer rather than the camera's relative motion
    core.Controls->SetInterfaceCursor(bActive && m_bUse);
    if (!bActive)
        return;
    IncrementGameTime(Delta_Time);
    if (!m_bUse)
        return MobileInterfaceGone();

    if (m_bBlindUp)
        m_fBlindFactor += m_fBlindSpeed * Delta_Time;
    else
        m_fBlindFactor -= m_fBlindSpeed * Delta_Time;
    if (m_fBlindFactor > 1.f)
    {
        m_fBlindFactor = 1.f;
        m_bBlindUp = false;
    }
    if (m_fBlindFactor < 0.f)
    {
        m_fBlindFactor = 0.f;
        m_bBlindUp = true;
    }

    RunNodeEvents();
#ifdef STORM_TOUCH_UI
    MobileFlushAnswers(); // the touch UI's actions that queued these events: their results are in place
#endif
    if (!m_bUse)
        return MobileInterfaceGone();

    if (m_nPressDelay > 0)
    {
        m_nPressDelay -= Delta_Time;
        if (m_nPressDelay < 0)
            m_nPressDelay = 0;
    }

    if (m_nMouseLastClickTimeCur > 0)
    {
        m_nMouseLastClickTimeCur -= Delta_Time;
        if (m_nMouseLastClickTimeCur < 0)
            m_nMouseLastClickTimeCur = 0;
    }

    if (cameraControl_)
        DoCameraControl();
    else
        DoControl();

    auto *pNod = m_pNodes;
    while (pNod != nullptr)
    {
        pNod->FrameProcess(Delta_Time);
        pNod = pNod->m_next;
    }

    if (m_pMouseWeel)
        m_pMouseWeel->Set(0);
}

#ifdef STORM_TOUCH_UI
// Script variables read by the model's collectors (mobile_variable_reads.hpp).
static storm::mobile::VariableReads mobileVariableReads;
using MobileVariableKind = storm::mobile::VariableReads::Kind;

// What the variable `name` reads now as `kind`; nullopt when there is no such variable or it gives
// nothing of that kind (an unset reference is not read: that would be a script error).
static std::optional<std::string> MobileReadVariable(const char *name, MobileVariableKind kind)
{
    auto *variable = static_cast<VDATA *>(core.GetScriptVariable(name));
    if (!variable)
        return std::nullopt;
    switch (kind)
    {
    case MobileVariableKind::Integer: {
        int32_t value = 0;
        return variable->Get(value) ? std::optional<std::string>(std::to_string(value)) : std::nullopt;
    }
    case MobileVariableKind::Text: {
        const char *value = nullptr;
        return variable->Get(value) ? std::optional<std::string>(value ? value : "") : std::nullopt;
    }
    case MobileVariableKind::Object: {
        if (variable->IsReference() && !variable->GetReference())
            return std::nullopt;
        const ATTRIBUTES *object = variable->GetAClass();
        return object ? std::optional<std::string>(std::to_string(reinterpret_cast<uintptr_t>(object))) : std::nullopt;
    }
    }
    return std::nullopt;
}

// A collector's read of an integer, a text or the object of a script variable: noted as an input
// of the model while it collects.
static std::optional<int32_t> MobileVariableInteger(const char *name)
{
    const auto value = MobileReadVariable(name, MobileVariableKind::Integer);
    mobileVariableReads.Note(name, MobileVariableKind::Integer, value);
    return value ? std::optional<int32_t>(static_cast<int32_t>(std::stol(*value))) : std::nullopt;
}
static std::optional<std::string> MobileVariableText(const char *name)
{
    auto value = MobileReadVariable(name, MobileVariableKind::Text);
    mobileVariableReads.Note(name, MobileVariableKind::Text, value);
    return value;
}
static ATTRIBUTES *MobileVariableObject(const char *name)
{
    const auto value = MobileReadVariable(name, MobileVariableKind::Object);
    mobileVariableReads.Note(name, MobileVariableKind::Object, value);
    auto *variable = value ? static_cast<VDATA *>(core.GetScriptVariable(name)) : nullptr;
    return variable ? variable->GetAClass() : nullptr;
}

// Whether the model must be collected this frame: an input of the last collection changed, or the
// interface opened, or an action asks for the model again. The node state the collectors read
// changes through the interface's messages and the touch UI (mobileChanges_), the attributes they
// read through script writes (the script state generation), the variables they read by name
// through the script (mobileVariableReads, read again here).
bool XINTERFACE::MobileModelDue(const std::optional<storm::mobile::SaveListSnapshot> &saves)
{
    const uint64_t opening = storm::android::mobileScreenRevision;
    if (opening != mobileModelStats_.opening)
    {
        // What the last opening cost: frames shown, collections, models published.
        if (mobileModelStats_.opening)
            spdlog::info("UI model {}: {} frames, collected {} times ({} after actions, {} node changes, {} script state, {} script variables), "
                         "{} models published",
                         mobileModelScreen_, mobileModelStats_.frames, mobileModelStats_.collections, mobileModelStats_.resend,
                         mobileModelStats_.changes, mobileModelStats_.script, mobileModelStats_.variables, mobileModelStats_.published);
        mobileModelStats_ = {};
        mobileModelStats_.opening = opening;
        mobileModelScreen_ = storm::android::mobileScreen;
        mobileModelCheck_ = storm::platform::debugSwitch("StormUiModelCheck");
    }
    const char *language = pStringService ? pStringService->GetLanguage() : nullptr;
    auto &why = mobileModelStats_;
    const bool first = !mobileModelInputs_ || mobileModelInputs_->opening != opening;
    const bool changes = !first && mobileModelInputs_->changes != mobileChanges_;
    const bool script = !first && mobileModelInputs_->script != storm::ScriptStateGeneration();
    const bool other = !first && (mobileModelInputs_->language != (language ? language : "") || mobileModelInputs_->saves != saves);
    const bool variables = !first && mobileVariableReads.Changed(MobileReadVariable);
    why.resend += mobileModelResend_, why.changes += changes, why.script += script, why.variables += variables;
    mobileModelDue_ = mobileModelResend_ || first || changes || script || other || variables;
    return mobileModelDue_;
}

// The collection of this frame (sorted) goes to the UI host when it differs from the last one
// published, as a new revision, or again unchanged when an action asked for it.
void XINTERFACE::MobilePublishModel(std::vector<MobileWidget> widgets, const std::optional<storm::mobile::SaveListSnapshot> &saves)
{
    const uint64_t opening = storm::android::mobileScreenRevision;
    const char *gameLanguage = pStringService ? pStringService->GetLanguage() : nullptr;
    std::string language = gameLanguage ? gameLanguage : "";
    // Read after the collection: what the collectors' own script calls did is part of what they read.
    mobileModelInputs_ = MobileModelInputs{opening, storm::ScriptStateGeneration(), mobileChanges_, language, saves};
    // An interface whose script has ended publishes nothing more (mobile_interface_leaving.hpp).
    if (mobileLeft_)
        return;
    const bool changed = opening != mobileModelOpening_ || widgets != mobileModelWidgets_;
    if (changed && !mobileModelDue_)
    {
        // A collection made only for the check differs although no input of the model changed: the
        // model would have stayed stale. Named by the first widget that differs.
        size_t at = 0;
        while (at < widgets.size() && at < mobileModelWidgets_.size() && widgets[at] == mobileModelWidgets_[at])
            ++at;
        const std::string node = at < widgets.size() ? widgets[at].node : at < mobileModelWidgets_.size() ? mobileModelWidgets_[at].node : "";
        spdlog::error("UI model {}: changed without a change of its inputs (first differing widget {} of node {}): the model was stale",
                      storm::android::mobileScreen, at, node);
    }
    const bool resend = mobileModelResend_;
    mobileModelResend_ = false;
    if (!changed && !resend)
        return;
    if (changed)
    {
        ++mobileModelRevision_;
        mobileModelOpening_ = opening;
        mobileModelWidgets_ = widgets;
    }
    STORM_PROFILE_ZONE("UI model: publish");
    ++mobileModelStats_.published;
    std::vector<std::string> repaired;
    auto model = storm::mobile::MobileInterfaceModel(storm::android::mobileScreen, std::move(language), opening, mobileModelRevision_,
                                                     std::move(widgets), &repaired);
    for (const auto &node : repaired)
        spdlog::error("UI model {}: node {} has text that is not valid UTF-8 (shown with U+FFFD)", storm::android::mobileScreen, node);
    storm::android::ui::interfaceModel(std::move(model));
}

void XINTERFACE::MobileCollectWidgets(std::vector<MobileWidget> &widgets)
{
    const auto collect = [&](const auto &self, CINODE *node) -> void {
        for (; node; node = node->m_next) {
            if (!node->m_bUse) continue;
            const auto start = widgets.size(); node->MobileCollect(widgets);
            for(auto n=start;n<widgets.size();++n)widgets[n].enabled=widgets[n].enabled&&!node->m_bLockedNode;
            self(self,node->m_list);
        }
    };
    collect(collect, m_pNodes);
    if(storm::android::mobileScreen=="lscchar_all"||storm::android::mobileScreen=="character")MobileCollectHero(widgets);
    mobileLeft_=false;
    MobileCollectFacts(widgets);
    if(storm::android::mobileScreen=="boal_dice"||storm::android::mobileScreen=="boal_cards")MobileCollectTableGame(widgets);
    if(storm::android::mobileScreen=="goodstransfer")MobileCollectGoodsTransfer(widgets);
    if(storm::android::mobileScreen=="alchemy")MobileCollectAlchemy(widgets);
    if(storm::android::mobileScreen=="itemsbox")MobileCollectItemsBox(widgets);
}

#endif

#ifdef STORM_TOUCH_UI
#include "mobile_facts.inc"
#include "mobile_table_game.inc"
#include "mobile_goods_transfer.inc"
#include "mobile_alchemy.inc"
#include "mobile_items_box.inc"
#include "mobile_colony_loot.inc"
#endif

#ifdef STORM_TOUCH_UI
// The interface model goes out in the frame it changes, as the struct itself (the UI host is in
// this process): collected again only when something it is made of may have changed
// (MobileModelInputs), published only when the collection differs from the last one. The save
// screen's model is complete only once the script has filled its save list (ReadSaveList: an
// empty list is readable, a list not yet filled is not); before that, for at most 2 s, nothing is
// sent, so the UI does not get a save screen without the saves the game is still listing.
void XINTERFACE::MobileModelFrame()
{
    if (storm::android::mobileScreen == "save_load")
        MobileKeepSaveProfile();
    const auto saves = storm::mobile::ReadSaveList();
    // The wait is bounded: a save window whose list cannot be read would otherwise get no model at all, and nobody
    // would draw it. Past it the model goes without the list.
    static uint64_t waitingRevision = 0;
    static uint32_t waitingSince = 0;
    bool waiting = false;
    if (!saves && storm::android::mobileScreen == "save_load")
    {
        if (waitingRevision != storm::android::mobileScreenRevision)
            waitingRevision = storm::android::mobileScreenRevision, waitingSince = SDL_GetTicks();
        if (waitingSince && SDL_GetTicks() - waitingSince >= 2000)
        {
            core.Trace("ERROR save_load: the script's save list is still unreadable after 2 s; the window's model goes "
                       "without it");
            waitingSince = 0; // said once per opening
        }
        waiting = waitingSince != 0;
    }
    if (!waiting && (MobileModelDue(saves) || mobileModelCheck_))
    {
        STORM_PROFILE_ZONE("UI model: collect");
        ++mobileModelStats_.collections;
        std::vector<MobileWidget> widgets;
        // Every attribute tree and script variable the collectors read is an input of the model from
        // now (script_state.hpp, mobile_variable_reads.hpp).
        std::optional<storm::ScriptStateReads> reads(std::in_place);
        mobileVariableReads.Begin();
        MobileCollectWidgets(widgets);
        if (saves)
        {
            auto *window = FindNode("MAIN_WINDOW", nullptr);
            const bool enabled = window && window->m_nNodeType == NODETYPE_WINDOW &&
                static_cast<CXI_WINDOW *>(window)->GetActive();
            widgets.erase(std::remove_if(widgets.begin(), widgets.end(), [](const auto &row) {
                return row.type == "save";
            }), widgets.end());
            const auto &state = *saves;
            storm::mobile::saveListCapability.collect(state, enabled, widgets, [&state](size_t index) {
                return storm::mobile::SaveRowContext(state, index);
            });
        }
        if (storm::android::mobileScreen == "mainmenu")
            if (auto newest = storm::mobile::ContinueWidget(storm::android::mobileScreenRevision))
                widgets.push_back(std::move(*newest));
        if (storm::android::mobileScreen == "game_menu")
        {
            if (auto game = storm::mobile::GameIdentityWidget(storm::android::mobileScreenRevision))
                widgets.push_back(std::move(*game));
            for (auto &record : storm::mobile::RecordWidgets(storm::android::mobileScreenRevision))
                widgets.push_back(std::move(record));
            // The menu's cancel (game_menu.c ProcessCancelExit on exitCancel, the route of MB_RESUME's
            // own ini command "deactivate,event:exitCancel") resumes while the script's
            // InterfaceStates.Buttons.Resume.enable is 1 (sti), even where the game greys out the
            // button: TEHO's game_menu.c makes MB_RESUME unselectable during a boarding and resumes
            // only on Esc there. The UI's «Продолжить» takes that route.
            auto *states = static_cast<VDATA *>(core.GetScriptVariable("InterfaceStates"));
            auto *attributes = states ? states->GetAClass() : nullptr;
            auto *enable = attributes ? attributes->FindAClass(attributes, "Buttons.Resume.enable") : nullptr;
            const bool resumes = enable && enable->HasValue() && std::atoi(enable->GetValue().c_str()) != 0;
            for (auto &widget : widgets)
                if (storm::iEquals(widget.node, "MB_RESUME"))
                    widget.context["resumeOnCancel"] = resumes ? "1" : "0";
        }
        if (storm::android::mobileScreen == "selectcharacter" && !storm::android::TutorialSkipSupported())
            storm::android::tutorialSkip.set(false);
        if (storm::android::mobileScreen == "selectcharacter")
        {
            // The occupation's text key (HeroType_N): the game's caption for it is a fragment of
            // a sentence ("гимнастику и искусство фехтования"); the UI names it by the key.
            auto *hero = static_cast<VDATA *>(core.GetScriptVariable("NullCharacter"));
            auto *type = hero && hero->GetAClass() ? hero->GetAClass()->FindAClass(hero->GetAClass(), "HeroParam.HeroType") : nullptr;
            if (type && type->HasValue())
                widgets.push_back(MobileWidget{"ANDROID_HERO_TYPE", "text", type->GetValue(), "", -1, -1, true});
        }
        if (storm::android::mobileScreen == "selectcharacter" && storm::android::TutorialSkipSupported())
        {
            widgets.push_back(MobileWidget{"ANDROID_TUTORIAL_SKIP", "check", "Пропустить вступительное обучение",
                storm::android::tutorialSkip.selected() ? "1" : "0", 0, 0, true});
        }
        if (storm::android::mobileScreen == "itemstrade")
        {
            // The items trade runs in coins or, for some merchants, in doubloons (script
            // TradeMode 1). The balance text alone does not say which in every language.
            // A merchant's trade (itemstrade.c: refStoreChar.Merchant.type set) leaves OUR_GOLD empty and
            // prints our money as its script string Money_1 instead: the balance is that line then.
            auto gold = std::find_if(widgets.begin(), widgets.end(), [](const auto &w) { return storm::iEquals(w.node, "OUR_GOLD"); });
            if (gold == widgets.end() || gold->label.empty())
            {
                auto *strings = core.Entity_GetAttributeClass(g_idInterface, "strings");
                const char *money = strings ? static_cast<const char *>(strings->GetAttribute("Money_1")) : nullptr;
                if (money && *money)
                {
                    if (gold == widgets.end())
                        gold = widgets.insert(widgets.end(), MobileWidget{"OUR_GOLD", "text", "", "", -1, -1, true});
                    gold->label = money;
                }
            }
            if (MobileVariableInteger("TradeMode") == 1)
                for (auto &widget : widgets)
                    if (storm::iEquals(widget.node, "OUR_GOLD"))
                        widget.context["currency"] = "doubloons";
        }
        if (!mobileReach_.node.empty() && mobileReach_.opening == storm::android::mobileScreenRevision)
            for (auto &widget : widgets)
                if (widget.type == "edit" && widget.node == mobileReach_.node)
                {
                    widget.context["row"] = mobileReach_.row;
                    widget.context["take"] = std::to_string(mobileReach_.take);
                    widget.context["give"] = std::to_string(mobileReach_.give);
                }
        std::stable_sort(widgets.begin(), widgets.end(), [](const auto &a, const auto &b) {return a.order < b.order;});
        inventoryEquipCapability.published(storm::android::mobileScreenRevision, widgets);
        mobileVariableReads.End();
        reads.reset();
        MobilePublishModel(std::move(widgets), saves);
    }
    MobileFlushRefusals();
}

// The touch UI's answer in the frame of its action (storm::mobile::SettleActions): what the screen sent when it got
// this frame's model (the next step of the game's answer: a row's window after its selection, a confirmed deal opened
// again) is applied and the model collected again before the UI draws. At the end of Realize: an action's handler may
// release this interface or open another, and nothing of this frame's drawing follows. Not from inside a script (a
// load draws its progress from one): script events must not be raised there; the next frame settles.
void XINTERFACE::MobileSettle()
{
    if (storm::ScriptsRunning())
        return;
    const uint64_t opening = storm::android::mobileScreenRevision;
    const auto same = [&] { return m_bUse && storm::android::mobileScreenRevision == opening; };
    const bool settled = storm::mobile::SettleActions(
        [&] { return same() && !storm::android::uiWidgetActions.empty(); },
        [&] {
            MobileApplyActions();
            if (same())
                MobileModelFrame();
        });
    if (!settled)
        spdlog::error("UI {}: its screen still sent actions after {} rounds of the game's answer in one frame; the "
                      "rest are applied in the next frame",
                      storm::android::mobileScreen, storm::mobile::kSettleRounds);
}
#endif

void XINTERFACE::Realize(uint32_t)
{
    if (!m_bUse || !bActive)
        return;

    pRenderService->MakePostProcess();

#ifdef STORM_TOUCH_UI
    // The portable UI draws every open interface: the game's own one only runs its nodes.
    const storm::android::NativeInterfaceDrawScope mobileDrawScope(!storm::android::mobileScreen.empty());
#endif

    auto Delta_Time = core.GetRDeltaTime();

    glm::mat4 moldv, moldp, moldw;

    uint32_t dwFogFlag;
    pRenderService->GetRenderState(D3DRS_FOGENABLE, &dwFogFlag);
    if (pRenderService->TechniqueExecuteStart("iStartTechnique"))
        while (pRenderService->TechniqueExecuteNext())
            ;

    pRenderService->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(moldv));
    pRenderService->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(moldp));
    pRenderService->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(matw));
    pRenderService->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(matv));
    pRenderService->SetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(matp));

    DrawNode(m_pNodes, Delta_Time, 0, 80);

#ifdef STORM_TOUCH_UI
    MobileModelFrame();
    ++mobileModelStats_.frames;
#endif

    if (!cameraControl_)
    {
        auto *pOldNode = m_pCurNode;
        MouseMove();
        if (pOldNode != m_pCurNode)
        {
            core.Event(ISOUND_EVENT, "l", 2); // choosing a new node
        }
    }

    XI_ONLYONETEX_VERTEX pV[4];
    for (auto i = 0; i < 4; i++)
        pV[i].pos.z = 1.f;
    auto *pImg = m_imgLists;
    uint32_t oldTFactor;
    pRenderService->GetRenderState(D3DRS_TEXTUREFACTOR, &oldTFactor);
    while (pImg != nullptr)
    {
        if (pImg->idTexture != -1 && pImg->imageID != -1)
        {
            pRenderService->TextureSet(0, pImg->idTexture);
            FXYRECT frect;
            pPictureService->GetTexturePos(pImg->imageID, frect);
            pV[0].pos.x = pV[2].pos.x = static_cast<float>(pImg->position.left);
            pV[0].tu = pV[2].tu = frect.left;
            pV[1].pos.x = pV[3].pos.x = static_cast<float>(pImg->position.right);
            pV[1].tu = pV[3].tu = frect.right;
            pV[0].pos.y = pV[1].pos.y = static_cast<float>(pImg->position.top);
            pV[0].tv = pV[1].tv = frect.top;
            pV[2].pos.y = pV[3].pos.y = static_cast<float>(pImg->position.bottom);
            pV[2].tv = pV[3].tv = frect.bottom;
            if (pImg->doBlind)
            {
                pRenderService->SetRenderState(D3DRS_TEXTUREFACTOR,
                                               GetBlendColor(pImg->argbBlindMin, pImg->argbBlindMax, m_fBlindFactor));
                pRenderService->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, XI_ONLYONETEX_FVF, 2, pV,
                                                sizeof(XI_ONLYONETEX_VERTEX), "iBlindPictures");
            }
            else
            {
                if (pImg->sTechniqueName == nullptr)
                    pRenderService->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, XI_ONLYONETEX_FVF, 2, pV,
                                                    sizeof(XI_ONLYONETEX_VERTEX), "iDinamicPictures");
                else
                    pRenderService->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, XI_ONLYONETEX_FVF, 2, pV,
                                                    sizeof(XI_ONLYONETEX_VERTEX), pImg->sTechniqueName);
            }
        }
        pImg = pImg->next;
    }
    pRenderService->SetRenderState(D3DRS_TEXTUREFACTOR, oldTFactor);

    DrawNode(m_pNodes, Delta_Time, 81, 90);

    if (m_nStringQuantity > 0)
    {
        auto *tmpAttr = core.Entity_GetAttributeClass(g_idInterface, "strings");

        if (tmpAttr != nullptr)
            for (auto i = 0; i < m_nStringQuantity; i++)
                if (m_stringes[i].bUsed)
                {
                    pRenderService->ExtPrint(m_stringes[i].fontNum, m_stringes[i].dwColor, 0, m_stringes[i].eAlignment,
                                             true, m_stringes[i].fScale, dwScreenWidth, dwScreenHeight, m_stringes[i].x,
                                             m_stringes[i].y, "%s", static_cast<const char*>(tmpAttr->GetAttribute(m_stringes[i].sStringName)));
                }
    }

    DrawNode(m_pNodes, Delta_Time, 91, 65536);

    if (m_pCurToolTipNode)
        m_pCurToolTipNode->ShowToolTip();

    if (m_pEditor)
        if (m_pEditor->IsShowMode())
            m_pEditor->Render();
        else
            m_pEditor->DrawSizeBox();

    // Mouse pointer show
    if (m_bShowMouse && !cameraControl_
#ifdef STORM_TOUCH_UI
        // no pointer of the original interface over a touch UI
        && !storm::android::legacyDrawRefused("interface cursor")
#endif
    )
    {
        pRenderService->TextureSet(0, m_idTex);
        pRenderService->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, XI_ONLYONETEX_FVF, 2, vMouse, sizeof(XI_ONLYONETEX_VERTEX),
                                        "iMouseCurShow");
    }

    ShowContextHelp();

    if (pRenderService->TechniqueExecuteStart("iExitTechnique"))
        while (pRenderService->TechniqueExecuteNext())
            ;
    pRenderService->SetRenderState(D3DRS_FOGENABLE, dwFogFlag);

    pRenderService->SetTransform(D3DTS_VIEW, storm::math::d3dMatrix(moldv));
    pRenderService->SetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(moldp));
#ifdef STORM_TOUCH_UI
    MobileSettle();
#endif
}

int32_t oldCurNum = -1L;

uint64_t XINTERFACE::ProcessMessage(MESSAGE &message)
{
    auto cod = message.Long();
#ifdef STORM_TOUCH_UI
    // A message may change a node's state: the interface model is collected again. The queries below
    // change nothing (some scripts ask for the current node every frame).
    switch (cod)
    {
    case MSG_INTERFACE_GET_SELECTABLE:
    case MSG_INTERFACE_GET_CURRENT_NODE:
    case MSG_INTERFACE_GET_LANGUAGE_STRING:
    case MSG_INTERFACE_CHECK_QRECORD:
    case MSG_INTERFACE_GET_STRWIDTH:
    case MSG_INTERFACE_CLICK_STATUS:
    case MSG_INTERFACE_GET_SAVE_DATA:
    case MSG_INTERFACE_FILENAME2DATASTR:
    case MSG_INTERFACE_GETTIME:
    case MSG_INTERFACE_IS_READY_LOAD:
    case MSG_INTERFACE_GET_FREE_SPACE:
        break;
    default:
        ++mobileChanges_;
    }
#endif

    switch (cod)
    {
    case MSG_INTERFACE_MSG_TO_NODE: {
        const std::string &param = message.String();
        if (m_pNodes != nullptr)
        {
            auto *pNode = m_pNodes->FindNode(param.c_str());
            if (pNode != nullptr)
            {
                auto msgCode = message.Long();
                if (msgCode == -1)
                {
                    msgCode = message.Long();
                    return pNode->CINODE::MessageProc(msgCode, message);
                }
                return pNode->MessageProc(msgCode, message);
            }
        }
    }
    break;
    case MSG_INTERFACE_SETHELPSTRING: {
        const std::string &param = message.String();
        if (m_pContHelp != nullptr)
            static_cast<CXI_CONTEXTHELP *>(m_pContHelp)->SetTempHelp(param.c_str());
    }
    break;
    case MSG_INTERFACE_SET_CURRENT_NODE: {
        auto *pNewCurNode = (CINODE *)message.Pointer();
        if (pNewCurNode != nullptr)
            SetCurNode(pNewCurNode);
    }
    break;
    case MSG_INTERFACE_NEW_CURRENT_NODE: {
        const std::string &param = message.String();
        auto *pNewCurNode = (m_pNodes != nullptr ? m_pNodes->FindNode(param.c_str()) : nullptr);
        if (pNewCurNode != nullptr)
            SetCurNode(pNewCurNode);
    }
    break;

    case MSG_INTERFACE_SET_NODE_USING: {
        const std::string &param = message.String();
        int nUsingCode = message.Long();
        auto *pTmpNod = (m_pNodes != nullptr ? m_pNodes->FindNode(param.c_str()) : nullptr);
        if (pTmpNod != nullptr)
            pTmpNod->SetUsing(nUsingCode != 0);
    }
    break;

    case MSG_INTERFACE_SCROLL_CHANGE: {
        const std::string &sNodeName = message.String();
        auto nItemNum = message.Long();

        auto *pScrollNode = (m_pNodes != nullptr ? m_pNodes->FindNode(sNodeName.c_str()) : nullptr);
        if (pScrollNode != nullptr)
        {
            if (pScrollNode->m_nNodeType == NODETYPE_SCROLLIMAGE)
                static_cast<CXI_SCROLLIMAGE *>(pScrollNode)->ChangeScroll(nItemNum);
            if (pScrollNode->m_nNodeType == NODETYPE_VIMGSCROLL)
                static_cast<CXI_VIMAGESCROLL *>(pScrollNode)->ChangeScroll(nItemNum);
        }
    }
    break;

    case MSG_INTERFACE_FOURIMAGE_CHANGE: {
        const std::string &sNodeName = message.String();
        auto nItemNum = message.Long();

        CINODE *pNode = (m_pNodes != nullptr ? m_pNodes->FindNode(sNodeName.c_str()) : nullptr);
        if (pNode != nullptr && pNode->m_nNodeType == NODETYPE_FOURIMAGE)
        {
            static_cast<CXI_FOURIMAGE *>(pNode)->ChangeItem(nItemNum);
        }
    }
    break;

    case MSG_INTERFACE_INIT: {
        const std::string &param = message.String();
        const auto started = std::chrono::steady_clock::now();
        ReleaseOld();
        const auto released = std::chrono::steady_clock::now();
        const std::string extended = LoadDialog(param.c_str());
#ifdef STORM_TOUCH_UI
        const auto loaded = std::chrono::steady_clock::now();
        storm::android::showMobileScreen(param, std::chrono::duration<double, std::milli>(released - started).count(),
                                         std::chrono::duration<double, std::milli>(loaded - released).count());
        storm::android::tutorialSkip.set(false); // a choice of another screen does not carry over
        storm::ScriptStateForget(); // the new interface's adapters say what they read
        inventoryEquipCapability.invalidate();
        storm::mobile::ResetImages();
#endif
        m_bUse = true;
        bDisableControl = true;
        // The nodes exist, the screen's own script has not filled them yet.
        if (!extended.empty())
            core.Event("ScreenExtended", "s", extended.c_str());
    }
    break;

    case MSG_INTERFACE_ENABLE_STRING: {
        const std::string &param = message.String();
        for (int i = 0; i < m_nStringQuantity; i++)
            if (m_stringes[i].sStringName != nullptr && storm::iEquals(param, m_stringes[i].sStringName))
            {
                m_stringes[i].bUsed = true;
                break;
            }
    }
    break;

    case MSG_INTERFACE_DISABLE_STRING: {
        const std::string &param = message.String();
        for (int i = 0; i < m_nStringQuantity; i++)
            if (m_stringes[i].sStringName != nullptr && storm::iEquals(param, m_stringes[i].sStringName))
            {
                m_stringes[i].bUsed = false;
                break;
            }
    }
    break;

    case MSG_INTERFACE_RELEASE: {
#ifdef STORM_TOUCH_UI
        MobileScreenEnded();
#endif
        ReleaseOld();
        m_bUse = false;
        bDisableControl = true;
    }
    break;

    case MSG_INTERFACE_SET_EVENT: {
        const std::string &param = message.String();
        const std::string &nodeName = message.String();
        int32_t nCommand = message.Long();
        m_events.Add({param, nodeName,
                      nCommand >= 0 && nCommand < COMMAND_QUANTITY ? pCommandsList[nCommand].code : -1});
    }
    break;

    case MSG_INTERFACE_CREATE_STRING: {
        const std::string &param = message.String();

        int l;
        for (l = 0; l < m_nStringQuantity; l++)
        {
            if (m_stringes[l].sStringName != nullptr && storm::iEquals(m_stringes[l].sStringName, param))
                break;
        }
        if (l == m_nStringQuantity)
        {
            m_nStringQuantity++;
            m_stringes.resize(m_nStringQuantity);

            const auto len = param.size() + 1;
            m_stringes[l].sStringName = new char[len];
            if (m_stringes[l].sStringName == nullptr)
                throw std::runtime_error("allocate memory error");
            memcpy(m_stringes[l].sStringName, param.c_str(), len);
        }
        else
        {
            FONT_RELEASE(pRenderService, m_stringes[l].fontNum);
        }

        const std::string &param2 = message.String();
        m_stringes[l].fontNum = pRenderService->LoadFont(param2.c_str());
        m_stringes[l].dwColor = static_cast<uint32_t>(message.Long());

        m_stringes[l].bUsed = true;
        m_stringes[l].x = message.Long() + GlobalRect.left;
        m_stringes[l].y = message.Long() + GlobalRect.top;
        switch (message.Long())
        {
        case SCRIPT_ALIGN_RIGHT:
            m_stringes[l].eAlignment = PR_ALIGN_RIGHT;
            break;
        case SCRIPT_ALIGN_CENTER:
            m_stringes[l].eAlignment = PR_ALIGN_CENTER;
            break;
        case SCRIPT_ALIGN_LEFT:
            m_stringes[l].eAlignment = PR_ALIGN_LEFT;
            break;
        }
        m_stringes[l].fScale = message.Float();
    }
    break;
    case MSG_INTERFACE_DELETE_STRING: {
        const std::string &param = message.String();
        for (int i = 0; i < m_nStringQuantity; i++)
        {
            if (m_stringes[i].sStringName != nullptr && storm::iEquals(m_stringes[i].sStringName, param))
            {
                delete[] m_stringes[i].sStringName;
                m_stringes[i].sStringName = nullptr;
                FONT_RELEASE(pRenderService, m_stringes[i].fontNum);
                m_nStringQuantity--;
                m_stringes[i].sStringName = m_stringes[m_nStringQuantity].sStringName;
                m_stringes[i].fontNum = m_stringes[m_nStringQuantity].fontNum;
                break;
            }
        }
    }
    break;
    case MSG_INTERFACE_CHANGE_STR_COLOR: {
        const std::string &param = message.String();
        for (int i = 0; i < m_nStringQuantity; i++)
        {
            if (m_stringes[i].sStringName != nullptr && storm::iEquals(m_stringes[i].sStringName, param))
            {
                m_stringes[i].dwColor = message.Long();
                break;
            }
        }
    }
    break;
    case MSG_INTERFACE_PLACE_IMAGE: {
        const std::string &param = message.String();
        IMAGE_Entity *pImg = m_imgLists;
        while (pImg != nullptr)
        {
            if (pImg->sImageName != nullptr && storm::iEquals(pImg->sImageName, param))
                break;
            pImg = pImg->next;
        }
        bool bGlobRect = message.Long() != 0;
        if (pImg != nullptr)
        {
            pImg->position.left = message.Long();
            pImg->position.top = message.Long();
            pImg->position.right = message.Long();
            pImg->position.bottom = message.Long();

            if (bGlobRect)
            {
                pImg->position.left += GlobalRect.left;
                pImg->position.top += GlobalRect.top;
                pImg->position.right += GlobalRect.left;
                pImg->position.bottom += GlobalRect.top;
            }
        }
    }
    break;
    case MSG_INTERFACE_SET_SELECTABLE: // "lsl"
    {
        const std::string &param = message.String();
        bool bSelectable = message.Long() != 0;
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr)
            pNod->m_bSelected = bSelectable;
    }
    break;
    case MSG_INTERFACE_GET_SELECTABLE: // ls
    {
        const std::string &param = message.String();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr)
            return (pNod->m_bSelected && pNod->m_bUse);
    }
    break;
    case MSG_INTERFACE_DEL_SCROLLIMAGE: {
        const std::string &param = message.String();
        int32_t imgNum = message.Long();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr)
        {
            if (pNod->m_nNodeType == NODETYPE_SCROLLIMAGE)
                static_cast<CXI_SCROLLIMAGE *>(pNod)->DeleteImage(imgNum);
            if (pNod->m_nNodeType == NODETYPE_VIMGSCROLL)
                static_cast<CXI_VIMAGESCROLL *>(pNod)->DeleteImage(imgNum);
        }
    }
    break;
    case MSG_INTERFACE_GET_CURRENT_NODE: // "le"
    {
        if (m_pCurNode != nullptr && m_pCurNode->m_nodeName != nullptr)
            message.ScriptVariablePointer()->Set(m_pCurNode->m_nodeName);
        else
            message.ScriptVariablePointer()->Set("");
    }
    break;
    case MSG_INTERFACE_REFRESH_SCROLL: // "ls"
    {
        const std::string &param = message.String();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr)
        {
            if (pNod->m_nNodeType == NODETYPE_SCROLLIMAGE)
                static_cast<CXI_SCROLLIMAGE *>(pNod)->RefreshScroll();
            if (pNod->m_nNodeType == NODETYPE_VIMGSCROLL)
                static_cast<CXI_VIMAGESCROLL *>(pNod)->RefreshScroll();
        }
    }
    break;
    case MSG_INTERFACE_GET_LANGUAGE_STRING: {
        const char *lngStr;
        message.ScriptVariablePointer()->Get(lngStr);
        message.ScriptVariablePointer()->Set(pStringService->GetString(lngStr));
    }
    break;
    case MSG_INTERFACE_SET_TITLE_STRINGS: {
        const std::string &param = message.String();
        ATTRIBUTES *pA = message.AttributePointer();
        int tn = message.Long();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr && pNod->m_nNodeType == NODETYPE_QTITLE)
            static_cast<CXI_QUESTTITLE *>(pNod)->SetNewTopQuest(pA, tn);
    }
    break;
    case MSG_INTERFACE_CHECK_QRECORD: {
        ATTRIBUTES *pA = message.AttributePointer();
        if (pA == nullptr)
            break;
        const std::string &param = message.String();
        const char *pText = pA->GetAttribute("Text");
        if (pText == nullptr)
            break;
        char subText[256];
        const char *pCur = pText;
        while (true)
        {
            subText[0] = 0;
            sscanf(pCur, "%[^,]", subText);
            int subSize = strlen(subText);
            if (storm::iEquals(subText, param))
                return 1;
            pCur += subSize;
            if (*pCur == ',')
                pCur++;
            if (subSize == 0 || *pCur == 0)
                break;
        }
    }
    break;
    case MSG_INTERFACE_INIT_QTEXT_SHOW: {
        const std::string &param = message.String();
        ATTRIBUTES *pA = message.AttributePointer();
        int qn = message.Long();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr && pNod->m_nNodeType == NODETYPE_QTEXTS)
            static_cast<CXI_QUESTTEXTS *>(pNod)->StartQuestShow(pA, qn);
    }
    break;
    case MSG_INTERFACE_SET_SCROLLER: {
        const std::string &param = message.String();
        float spos = message.Float();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr && pNod->m_nNodeType == NODETYPE_SCROLLER)
            static_cast<CXI_SCROLLER *>(pNod)->SetRollerPos(spos);
    }
    break;

    case MSG_INTERFACE_DO_SAVE_DATA: {
        const std::string &param1 = message.String();
        const std::string &param2 = message.String();
        return SFLB_DoSaveFileData(param1.c_str(), param2.c_str()); // whether the save is written
    }
    case MSG_INTERFACE_GET_SAVE_DATA: {
        // seadogs.c LoadGame drops a load without a word when this is empty (save_description.hpp).
        const std::string &record = message.String();
        char description[256];
        description[0] = 0;
        // The record of a watched load is about to cost the game its world (LoadGame runs
        // DeleteEntities right after this guard): a record whose state cannot be loaded is
        // refused here, while the menu or the game is still there to come back to.
        const storm::LoadProblem problem =
            storm::loadWatch().Watching(record) ? core.StateFileProblem(record.c_str()) : storm::LoadProblem{};
        if (!problem.empty())
        {
            spdlog::error("Save '{}' cannot be loaded: {}", record, problem.text);
            message.ScriptVariablePointer()->Set("");
            storm::loadWatch().Refused(record, "the record cannot be read: " + problem.text, problem.kind);
        }
        else if (storm::ReadSaveDescription(record.c_str(), sizeof(description), description) && strlen(description) > 0)
        {
            message.ScriptVariablePointer()->Set(description);
        }
        else if (const auto undescribed = storm::UndescribedRecordDescription(
                     std::filesystem::u8path(fio->ConvertPathResource(record.c_str())), record))
        {
            static std::set<std::string> reported;
            if (reported.insert(record).second)
                spdlog::warn("Save '{}' has no description (written without one by an older build, "
                             "e.g. a background autosave); it is described by its file name '{}'",
                             record, *undescribed);
            message.ScriptVariablePointer()->Set(undescribed->c_str());
        }
        else
        {
            message.ScriptVariablePointer()->Set("");
            storm::loadWatch().Refused(record, "the record has no readable description",
                                       storm::LoadRefusal::NoDescription);
        }
    }
    break;
    case MSG_INTERFACE_SAVE_FILE_FIND: {
        char param[256];
        int32_t saveNum = message.Long();
        int32_t nSaveFileSize;
        char *sSaveName = SaveFileFind(saveNum, param, sizeof(param), nSaveFileSize);
        if (sSaveName != nullptr)
        {
            message.ScriptVariablePointer()->Set(sSaveName);
            message.ScriptVariablePointer()->Set(nSaveFileSize);
            return 1;
        }
    }
    break;
    case MSG_INTERFACE_NEW_SAVE_FILE_NAME: {
        const std::string &param = message.String();
        if (NewSaveFileName(param.c_str()))
            return 0;
        return 1;
    }
    break;
    case MSG_INTERFACE_DELETE_SAVE_FILE: {
        const std::string &param = message.String();
        DeleteSaveFile(param.c_str());
    }
    break;
    case MSG_INTERFACE_AUTOSAVE_RECORD: {
        const std::string &profile = message.String();
        message.ScriptVariablePointer()->Set(NextAutosaveRecord(profile).c_str());
    }
    break;
    case MSG_INTERFACE_SET_FORMATEDTEXT: {
        const std::string &param = message.String();
        CINODE *pNod = m_pNodes ? m_pNodes->FindNode(param.c_str()) : nullptr;
        const std::string &param2 = message.String();
        if (pNod && pNod->m_nNodeType == NODETYPE_FORMATEDTEXTS && !pNod->m_bInProcessingMessageForThisNode)
        {
            pNod->m_bInProcessingMessageForThisNode = true;
            static_cast<CXI_FORMATEDTEXT *>(pNod)->SetFormatedText(param2.c_str());
            pNod->m_bInProcessingMessageForThisNode = false;
        }
    }
    break;
    case MSG_INTERFACE_SET_BLIND: {
        const std::string &param = message.String();
        IMAGE_Entity *pImg = m_imgLists;
        while (pImg != nullptr)
        {
            if (pImg->sImageName != nullptr && storm::iEquals(pImg->sImageName, param))
                break;
            pImg = pImg->next;
        }
        if (pImg != nullptr)
        {
            pImg->doBlind = message.Long() != 0;
            pImg->argbBlindMin = message.Long();
            pImg->argbBlindMax = message.Long();
        }
    }
    break;
    case MSG_INTERFACE_GET_STRWIDTH: {
        const std::string &param = message.String();
        const std::string &param2 = message.String();
        float fScale = message.Float();
        int tmpFontID = pRenderService->LoadFont(param2.c_str());
        int retVal = pRenderService->StringWidth(param.c_str(), tmpFontID, fScale);
        pRenderService->UnloadFont(tmpFontID);
        return retVal;
    }
    break;
    case MSG_INTERFACE_CLICK_STATUS: {
        const std::string &param = message.String();
        if (m_pNodes == nullptr)
            break;
        CINODE *pNod = m_pNodes->FindNode(param.c_str());
        if (pNod != nullptr)
            return pNod->GetClickState();
    }
    break;
    case MSG_INTERFACE_LOCK_NODE: {
        if (!m_bUse)
            break;
        int32_t lockNode = message.Long();
        CINODE *pnod = nullptr;
        if (lockNode > 0)
        {
            const std::string &param = message.String();
            pnod = m_pNodes->FindNode(param.c_str());
        }
        switch (lockNode)
        {
        case 0:
            ExitFromExclusive();
            break;
        case 1:
            SetExclusiveNode(pnod);
            break;
        case 2:
            AddExclusiveNode(pnod);
            break;
        }
    }
    break;
    case MSG_INTERFACE_DELETE_PICTURE: {
        if (!m_bUse)
            break;
        const std::string &param = message.String();
        ReleaseDinamicPic(param.c_str());
    }
    break;
    case MSG_INTERFACE_GET_FREE_SPACE: {
        int32_t retVal = 0;
    }
    break;

    case MSG_INTERFACE_GET_QUEST_NAME: {
        const std::string quest = message.String();
        const std::string record = message.String();
        std::string title;
        pQuestService->GetQuestTitle(quest, record, title);
        message.ScriptVariablePointer()->Set(title);
    }
    break;

    case MSG_INTERFACE_GET_QUEST_TEXT: {
        const std::string quest = message.String();
        const std::string text = message.String();
        const std::string userData = message.String();
        message.ScriptVariablePointer()->Set(pQuestService->GetRecordText(quest, text, userData));
    }
    break;

    case MSG_INTERFACE_LOAD_STRINGS_INI_FILE: {
        const std::string file = message.String();
        pStringService->MergeCommonStrings(file.c_str());
    }
    break;

    case MSG_INTERFACE_SAVE_STRINGS_TO_FILE: {
        const std::string file = message.String();
        const std::string section = message.String();
        const std::string key = message.String();
        const std::string value = message.String();
        WriteStringsFile(file, section, key, value);
    }
    break;

    case MSG_INTERFACE_READ_STRINGS_FROM_FILE: {
        const std::string file = message.String();
        const std::string section = message.String();
        const std::string key = message.String();
        message.ScriptVariablePointer()->Set(ReadStringsFile(file, section, key));
    }
    break;

    case MSG_INTERFACE_SAVEOPTIONS: {
        const std::string &param = message.String();
        ATTRIBUTES *pA = message.AttributePointer();
        SaveOptionsFile(param.c_str(), pA);
    }
    break;

    case MSG_INTERFACE_LOADOPTIONS: {
        const std::string &param = message.String();
        ATTRIBUTES *pA = message.AttributePointer();
        LoadOptionsFile(param, pA);
    }
    break;

    case MSG_INTERFACE_LAUNCH_DASHBOARD: {
    }
    break;

    case MSG_INTERFACE_FILENAME2DATASTR: {
        const std::string &param = message.String();
        VDATA *pvdat = message.ScriptVariablePointer();
        int i = 0;
        int nStrLen = param.size();
        if (pvdat)
            pvdat->Set(&param[i]);
    }
    break;

    case MSG_INTERFACE_GETTIME: {
        const std::string &param = message.String();
        std::time_t systTime;
        if (param[0] == 0)
        {
            systTime = std::time(nullptr);
        }
        else
        {
            if (!fio->_FileOrDirectoryExists(param.c_str()))
            {
                systTime = std::time(nullptr);
            }
            else
            {
                systTime = fio->_ToTimeT(fio->_GetLastWriteTime(param.c_str()));
            }
        }
        const auto locTime = std::localtime(&systTime);
        char param2[1024];
        std::strftime(param2, sizeof(param2), "%H:%M:%S", locTime);
        VDATA *pvdat = message.ScriptVariablePointer();
        if (pvdat)
        {
            pvdat->Set(param2);
        }

        if (message.GetFormat() == "lsee") 
        {
            std::strftime(param2, sizeof(param2), "%d.%m.%Y", locTime);
            pvdat = message.ScriptVariablePointer();
            if (pvdat)
            {
                pvdat->Set(param2);
            }
        }
    }
    break;

    case MSG_INTERFACE_CHECK_AGAIN:
        Assert(0);
        break;

    case MSG_INTERFACE_IS_READY_LOAD:
        return LoadIsExist();
        break;

    case MSG_INTERFACE_SET_TOOLTIP: {
        if (message.GetFormat() == "lssssslllllllll")
        {
            RichTooltip tooltip;
            tooltip.header = message.String();
            tooltip.text = message.String();
            tooltip.texture = message.String();
            tooltip.group = message.String();
            tooltip.picture = message.String();
            tooltip.picture_width = message.Long();
            tooltip.picture_height = message.Long();
            tooltip.windrose = message.Long() != 0;
            tooltip.node.left = message.Long();
            tooltip.node.top = message.Long();
            tooltip.node.right = message.Long();
            tooltip.node.bottom = message.Long();
            tooltip.min_width = message.Long();
            tooltip.max_width = message.Long();
            SetRichTooltip(tooltip);
            break;
        }
        if (message.GetFormat() != "lsslslslslsssll")
        {
            spdlog::error("MSG_INTERFACE_SET_TOOLTIP: unsupported format {}", message.GetFormat());
            break;
        }
        const char *pcHeader = message.StringPointer();
        const char *pcText1 = message.StringPointer();
        int32_t dwTextColor1 = message.Long();
        const char *pcText2 = message.StringPointer();
        int32_t dwTextColor2 = message.Long();
        const char *pcText3 = message.StringPointer();
        int32_t dwTextColor3 = message.Long();
        const char *pcText4 = message.StringPointer();
        int32_t dwTextColor4 = message.Long();
        const char *pcPicTextureName = message.StringPointer();
        const char *pcPicGroupName = message.StringPointer();
        const char *pcPicImageName = message.StringPointer();
        int32_t nPicWidth = message.Long();
        int32_t nPicHeight = message.Long();
        SetTooltip(pcHeader, pcText1, dwTextColor1, pcText2, dwTextColor2, pcText3, dwTextColor3, pcText4, dwTextColor4,
                   pcPicTextureName, pcPicGroupName, pcPicImageName, nPicWidth, nPicHeight);
    }
    break;
    }

    return 0;
}

static const char *RESOURCE_FILENAME = "resource\\ini\\interfaces\\interfaces.ini";

void XINTERFACE::LoadIni()
{
    char section[256];

    auto ini = fio->OpenIniFile(RESOURCE_FILENAME);
    if (!ini)
        throw std::runtime_error("ini file not found!");

    auto windowSize = core.GetWindow()->GetWindowSize();

    fScale = 1.0f;
    const auto screenSize = core.GetScreenSize();
    dwScreenHeight = screenSize.height;
    dwScreenWidth = windowSize.width * dwScreenHeight / windowSize.height;
    if (dwScreenWidth < screenSize.width)
        dwScreenWidth = screenSize.width;
    GlobalScreenRect.top = 0;
    GlobalScreenRect.bottom = screenSize.height;
    GlobalScreenRect.left = (dwScreenWidth - screenSize.width) / 2;
    GlobalScreenRect.right = screenSize.width + GlobalScreenRect.left;

    char platform[23];
    {
        storm::xi::ScreenSectionPick pick(static_cast<float>(windowSize.width) / static_cast<float>(windowSize.height));
        if (ini->GetSectionName(platform, sizeof(platform) - 1))
            do
                pick.Offer(platform);
            while (ini->GetSectionNameNext(platform, sizeof(platform) - 1));
        strcpy_s(platform, pick.Section().c_str());
    }
    core.Trace("Using %s parameters", platform);
    sprintf_s(section, "COMMON");

    if (ini->GetInt(platform, "bDynamicScaling", 0) == 0)
    {
        const auto &canvas_size = core.GetScreenSize();
        fScale = ini->GetFloat(platform, "fScale", 1.f);
        if (fScale < MIN_SCALE || fScale > MAX_SCALE)
            fScale = 1.f;
        dwScreenWidth = ini->GetInt(platform, "wScreenWidth", canvas_size.width);
        dwScreenHeight = ini->GetInt(platform, "wScreenHeight", canvas_size.height);
        GlobalScreenRect.left = ini->GetInt(platform, "wScreenLeft", 0);
        GlobalScreenRect.top = ini->GetInt(platform, "wScreenTop", canvas_size.height);
        GlobalScreenRect.right = ini->GetInt(platform, "wScreenRight", canvas_size.width);
        GlobalScreenRect.bottom = ini->GetInt(platform, "wScreenDown", 0);
    }

    m_fpMouseOutZoneOffset.x = ini->GetFloat(section, "mouseOutZoneWidth", 0.f);
    m_fpMouseOutZoneOffset.y = ini->GetFloat(section, "mouseOutZoneHeight", 0.f);
    m_nMouseLastClickTimeMax = ini->GetInt(section, "mouseDblClickInterval", 300);

    glm::mat4 oldmatp;
    pRenderService->GetTransform(D3DTS_PROJECTION, (D3DMATRIX *)&oldmatp);
    GlobalRect.left = GlobalScreenRect.left;
    GlobalRect.top = GlobalScreenRect.top;
    GlobalRect.right = GlobalScreenRect.right;
    GlobalRect.bottom = GlobalScreenRect.bottom;

    matp[0][0] = 2.f / dwScreenWidth * fScale;
    matp[1][1] = -2.f / dwScreenHeight * fScale;
    matp[2][2] = 1.0003f;
    matp[2][3] = 1.f;
    matp[3][2] = 0.f;
    matp[3][3] = 0.f;
    matp[3][2] = -1.f;

    matv[3][0] = -(GlobalScreenRect.left + GlobalScreenRect.right) / 2.f;
    matv[3][1] = -(GlobalScreenRect.top + GlobalScreenRect.bottom) / 2.f;

    m_nMaxPressDelay = ini->GetInt(section, "RepeatDelay", 500);

    char param[256];
    ini->ReadString(section, "MousePointer", param, sizeof(param) - 1, "");
    char param2[256];
    sscanf(param, "%[^,],%d,size:(%d,%d),pos:(%d,%d)", param2, &m_lMouseSensitive, &MouseSize.x, &MouseSize.y,
           &m_lXMouse, &m_lYMouse);
    m_idTex = pRenderService->TextureCreate(param2);
    core.GetWindow()->WarpMouseInWindow(windowSize.width / 2, windowSize.height / 2);
    fXMousePos = static_cast<float>(dwScreenWidth / 2);
    fYMousePos = static_cast<float>(dwScreenHeight / 2);
    for (int i = 0; i < 4; i++)
        vMouse[i].pos.z = 1.f;
    vMouse[0].tu = vMouse[1].tu = 0.f;
    vMouse[2].tu = vMouse[3].tu = 1.f;
    vMouse[0].tv = vMouse[2].tv = 0.f;
    vMouse[1].tv = vMouse[3].tv = 1.f;

    m_fBlindSpeed = ini->GetFloat(section, "BlindTime", 1.f);
    if (m_fBlindSpeed <= 0.0001f)
        m_fBlindSpeed = 1.f;
    m_fBlindSpeed = 0.002f / m_fBlindSpeed;

    m_nColumnQuantity = ini->GetInt(section, "columnQuantity", m_nColumnQuantity);
    m_fWaveAmplitude = ini->GetFloat(section, "waveAmplitude", m_fWaveAmplitude);
    m_fWavePhase = ini->GetFloat(section, "wavePhase", m_fWavePhase);
    m_fWaveSpeed = ini->GetFloat(section, "waveSpeed", m_fWaveSpeed);
    m_nBlendStepMax = ini->GetInt(section, "waveStepQuantity", m_nBlendStepMax);
    m_nBlendSpeed = ini->GetInt(section, "blendSpeed", m_nBlendSpeed);

    oldKeyState.dwKeyCode = -1;
    DoControl();
}

namespace
{
std::string ReadSettingsFile(const storm::layers::Layer &layer, const std::string &file)
{
    auto text = layer.read(file);
    if (!text)
        throw std::runtime_error("Cannot read " + layer.where(file));
    return std::move(*text);
}

// The descriptions of the settings layer, one per layout of a screen; none without the layer.
std::vector<storm::xi::ScreenAdditions> ReadScreenAdditions()
{
    std::vector<storm::xi::ScreenAdditions> read;
    if (const auto &layer = storm::storage::folders().layers.gameSettings)
        for (const std::string &file : layer->files())
            if (file.starts_with("screens/"))
                read.push_back(storm::xi::ParseScreenAdditions(file, ReadSettingsFile(*layer, file)));
    return read;
}

// The words of our settings in the game's language, where the added nodes and their script look strings up. Merged at
// every opening of an extended screen: the game drops them when it changes the language.
void AddSettingsWords(VSTRSERVICE &strings)
{
    using Words = std::map<std::string, std::map<std::string, std::string>>; // language -> string name -> text
    static const Words all =
        nlohmann::json::parse(ReadSettingsFile(*storm::storage::folders().layers.gameSettings, "words.json")).get<Words>();
    const char *language = strings.GetLanguage();
    auto words = all.find(storm::AsciiLower(language ? language : ""));
    if (words == all.end())
    {
        spdlog::warn("interface: our settings have no words in '{}', they are in English", language ? language : "");
        words = all.find("english");
    }
    for (const auto &[name, text] : words->second)
        strings.MergeCommonString(name, text);
}

// The screen's ini with the additions of the first description its layout fits, named in `extended`; nullptr: the screen
// opens as the game has it, for no description names it or, said loudly, none fits.
std::unique_ptr<INIFILE> OpenExtendedScreen(const char *file, std::string &extended)
{
    static const std::vector<storm::xi::ScreenAdditions> all = ReadScreenAdditions();
    if (!all.empty() && !core.GetScriptVariable("GameSettings_Screen"))
        return nullptr; // our script fits none of this game's (script_segments has said why): the rows would be dead
    std::string ini, unfit;
    for (const storm::xi::ScreenAdditions &additions : all)
    {
        if (additions.screen != storm::ResourceKey(file))
            continue;
        if (ini.empty())
        {
            char *bytes = nullptr;
            uint32_t size = 0;
            if (!fio->LoadFile(file, &bytes, &size))
                return nullptr; // the caller says so
            const std::unique_ptr<char[]> held(bytes);
            ini.assign(bytes, size);
        }
        storm::xi::ExtendedScreen screen = storm::xi::ExtendScreen(ini, additions);
        if (screen.differences.empty())
        {
            spdlog::info("interface {}: extended by {}", file, additions.name);
            extended = additions.name;
            return fio->OpenIniText(file, std::move(screen.text));
        }
        unfit += "\n" + additions.name + ":";
        for (const std::string &difference : screen.differences)
            unfit += "\n  " + difference;
    }
    if (!unfit.empty())
        spdlog::error("interface {}: nothing is added, the game's screen is not one that is described:{}", file, unfit);
    return nullptr;
}
} // namespace

std::string XINTERFACE::LoadDialog(const char *sFileName)
{
    char section[255];
    char skey[255];
    char param[255];
    int i;

    if (m_pEditor)
        m_pEditor->ReCreate();

    m_sDialogFileName = sFileName;
    std::string extended;
    auto ini = OpenExtendedScreen(sFileName, extended);
    if (ini)
        AddSettingsWords(*pStringService);
    else
        ini = fio->OpenIniFile(sFileName);
    if (!ini)
    {
        core.Trace("ini file %s not found!", sFileName);
        core.PostEvent("exitCancel", 1, nullptr);
        return {};
    }
    auto ownerIni = fio->OpenIniFile("RESOURCE\\INI\\INTERFACES\\defaultnode.ini");

    sprintf_s(section, "MAIN");

    CINODE *curnod = m_pNodes;
    int keyNum = 1;
    char nodeName[sizeof(param)];

    auto findName = "item";
    if (ini->ReadString(section, findName, skey, sizeof(skey) - 1, ""))
        while (true)
        {
            int priority;
            char *tmpStr = skey;
            tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
            if ((priority = atoi(param)) > 0)
                tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
            else
                priority = 80;
            if (storm::iEquals(param, "PC") || storm::iEquals(param, "XBOX") || storm::iEquals(param, "LANG"))
            {
                const bool bThisXBOX = false;
                if (storm::iEquals(param, "PC"))
                {
                    if (bThisXBOX)
                        param[0] = 0;
                    tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
                }
                else if (storm::iEquals(param, "XBOX"))
                {
                    if constexpr (!bThisXBOX)
                        param[0] = 0;
                    else
                        tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
                }
                else if (storm::iEquals(param, "LANG"))
                {
                    tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
                    char *strLangName = pStringService->GetLanguage();
                    if (strLangName == nullptr || !storm::iEquals(param, strLangName))
                        param[0] = 0;
                    else
                        tmpStr = XI_ParseStr(tmpStr, param, sizeof(param));
                }
            }
            tmpStr = XI_ParseStr(tmpStr, nodeName, sizeof(nodeName));
            if (param[0])
                SFLB_CreateNode(ownerIni.get(), ini.get(), param, nodeName, priority);

            i = 0;
            if (findName && storm::iEquals(findName, "item"))
            {
                ini->ReadString(section, findName, skey, sizeof(skey) - 1);
                for (; i < keyNum; i++)
                    if (!ini->ReadStringNext(section, findName, skey, sizeof(skey) - 1))
                        break;
            }

            if (i < keyNum)
            {
                // not more items
                if (findName && storm::iEquals(findName, "item"))
                {
                    findName = "glow";
                    if (m_pGlowCursorNode == nullptr)
                    {
                        if (!ini->ReadString(section, findName, skey, sizeof(skey) - 1, "GLOWCURSOR,GLOWCURSOR"))
                        {
                            if (ownerIni && !ownerIni->ReadString("LIST", "glow_cursor", skey, sizeof(skey) - 1,
                                                                  "GLOWCURSOR,GLOWCURSOR"))
                                printf(skey, "GLOWCURSOR,GLOWCURSOR");
                        }
                        continue;
                    }
                }
                break;
            }
            keyNum++;
        }

    if (m_pContHelp != nullptr)
    {
        HELPEntity *pHlist = static_cast<CXI_CONTEXTHELP *>(m_pContHelp)->m_pHelpList;
        const int32_t nListSize = static_cast<CXI_CONTEXTHELP *>(m_pContHelp)->m_helpQuantity;
        for (int n = 0; n < nListSize; n++)
            pHlist[n].pNode = m_pNodes->FindNode(pHlist[n].nodeName);
    }

    if (m_pNodes == nullptr)
        m_pCurNode = nullptr;
    else
    {
        if (!ini->ReadString(section, "start", param, sizeof(param) - 1, ""))
            m_pCurNode = nullptr;
        else if ((m_pCurNode = m_pNodes->FindNode(param)) == nullptr)
            m_pCurNode = GetActivingNode(m_pNodes);

        if (m_pEditor)
        {
            if (!ini->ReadString(section, "editnode", param, sizeof(param) - 1, ""))
                m_pEditor->SetEditNode(nullptr);
            m_pEditor->SetEditNode(m_pNodes->FindNode(param));
        }
    }
    if (ini->ReadString(section, "DefaultHelp", param, sizeof(param) - 1, ""))
    {
        const auto len = strlen(param) + 1;
        m_strDefHelpTextureFile = new char[len];
        if (m_strDefHelpTextureFile)
            memcpy(m_strDefHelpTextureFile, param, len);
    }
    m_frectDefHelpTextureUV = FXYRECT(0.f, 0.f, 1.f, 1.f);
    if (ini->ReadString(section, "DefaultHelpUV", param, sizeof(param) - 1, ""))
    {
        CINODE::GetDataStr(param, "ffff", &m_frectDefHelpTextureUV.left, &m_frectDefHelpTextureUV.top,
                           &m_frectDefHelpTextureUV.right, &m_frectDefHelpTextureUV.bottom);
    }
    return extended;
}

void XINTERFACE::CreateNode(const char *sFileName, const char *sNodeType, const char *sNodeName, int32_t priority)
{
#ifdef STORM_TOUCH_UI
    ++mobileChanges_; // a node's state may change: the interface model is collected again
#endif
    // there is already such a node
    if (m_pNodes && m_pNodes->FindNode(sNodeName))
        return;

    std::unique_ptr<INIFILE> ini;
    if (sFileName && sFileName[0])
    {
        ini = fio->OpenIniFile(sFileName);
        if (!ini)
        {
            core.Trace("ini file %s not found!", sFileName);
            return;
        }
    }
    auto ownerIni = fio->OpenIniFile("RESOURCE\\INI\\INTERFACES\\defaultnode.ini");

    SFLB_CreateNode(ownerIni.get(), ini.get(), sNodeType, sNodeName, priority);
}

void XINTERFACE::SFLB_CreateNode(INIFILE *pOwnerIni, INIFILE *pUserIni, const char *sNodeType, const char *sNodeName,
                                 int32_t priority)
{
    if (!sNodeType || !sNodeType[0])
    {
        core.Trace("Warning! Interface: Can`t create node with null type.");
        return;
    }

    if (!sNodeName)
        sNodeName = "?";

    char param[1024];
    if (!pOwnerIni->ReadString(sNodeType, "class", param, sizeof(param) - 1, ""))
        sprintf_s(param, "%s", sNodeType);

    CINODE *pNewNod = nullptr;
    pNewNod = NewNode(param);
    if (pNewNod)
    {
        pNewNod->ptrOwner = this;
        pNewNod->pPictureService = pPictureService;
        pNewNod->pStringService = pStringService;
        pNewNod->SetPriority(priority);
        XYPOINT xypScreenSize;
        xypScreenSize.x = dwScreenWidth;
        xypScreenSize.y = dwScreenHeight;
        const auto len = strlen(sNodeName) + 1;
        pNewNod->m_nodeName = new char[len];
        if (!pNewNod->m_nodeName)
            throw std::runtime_error("allocate memory error");
        memcpy(pNewNod->m_nodeName, sNodeName, len);
        if (!pNewNod->Init(pUserIni, sNodeName, pOwnerIni, sNodeType, pRenderService, GlobalRect, xypScreenSize))
        {
            delete pNewNod;
            pNewNod = nullptr;
        }
        else
        {
            AddNodeToList(pNewNod, priority);
        }

        pNewNod->m_bBreakPress = pNewNod->GetIniBool(pUserIni, sNodeName, pOwnerIni, sNodeType, "bBreakCommand", false);
        if (pNewNod->GetIniBool(pUserIni, sNodeName, pOwnerIni, sNodeType, "moveMouseDoSelect", false))
            pNewNod->m_bMouseSelect = true;
        // The commands are the node's own, else its type's, as every other key: a node a script makes from a type
        // (XI_MakeNode) has no section of its own.
        INIFILE *usedini = pUserIni;
        const char *commandSection = pNewNod->m_nodeName;
        if (!usedini || !usedini->ReadString(commandSection, "command", param, sizeof(param) - 1, ""))
        {
            usedini = pOwnerIni;
            commandSection = sNodeType;
        }
        if (usedini && usedini->ReadString(commandSection, "command", param, sizeof(param) - 1, ""))
            do
            {
                char stmp[sizeof(param)];
                sscanf(param, "%[^,]", stmp);
                const int nComNum = FindCommand(stmp);
                if (nComNum == -1)
                    continue;

                pNewNod->m_bSelected = true;
                pNewNod->m_bClickable = true;
                pNewNod->m_pCommands[nComNum].bUse = true;
                // command sequence
                size_t nFirstChar = strlen(stmp) + 1;
                while (nFirstChar < strlen(param))
                {
                    sscanf(&param[nFirstChar], "%[^,]", stmp);
                    nFirstChar += strlen(stmp) + 1;

                    // redirect control
                    if (!strncmp(stmp, "select:", 7))
                    {
                        DublicateString(pNewNod->m_pCommands[nComNum].sRetControl, &stmp[7]);
                        continue;
                    }

                    // subnodes control
                    if (!strncmp(stmp, "com:", 4))
                    {
                        char sSubNodName[sizeof(param)];
                        int nSubCommand;
                        char sSubCommand[sizeof(param)];
                        sscanf(stmp, "com:%[^:]:%[^,]", sSubCommand, sSubNodName);
                        if ((nSubCommand = FindCommand(sSubCommand)) == -1)
                            continue;

                        auto *pHead = new CINODE::COMMAND_REDIRECT{};
                        if (pHead == nullptr)
                            throw std::runtime_error("allocate memory error");
                        pHead->next = pNewNod->m_pCommands[nComNum].pNextControl;
                        pNewNod->m_pCommands[nComNum].pNextControl = pHead;
                        DublicateString(pHead->sControlName, sSubNodName);
                        pHead->command = pCommandsList[nSubCommand].code;

                        continue;
                    }

                    if (!strncmp(stmp, "event:", 6))
                    {
                        char sEventName[sizeof(param)];
                        sscanf(stmp, "event:%[^,]", sEventName);
                        DublicateString(pNewNod->m_pCommands[nComNum].sEventName, sEventName);
                        continue;
                    }

                    if (!strncmp(stmp, "delay:", 6))
                    {
                        sscanf(stmp, "delay:%d", &pNewNod->m_pCommands[nComNum].nActionDelay);
                        continue;
                    }

                    if (!strncmp(stmp, "sound:", 6))
                    {
                        sscanf(stmp, "sound:%d", &pNewNod->m_pCommands[nComNum].nSound);
                    }
                }
            } while (usedini->ReadStringNext(commandSection, "command", param, sizeof(param) - 1));
    }

    if (m_pEditor && pNewNod)
        m_pEditor->AddNode(pNewNod);
}

CINODE *XINTERFACE::NewNode(const char *pcNodType)
{
    if (!pcNodType)
        return nullptr;
    CINODE *pNewNod = nullptr;
    if (storm::iEquals(pcNodType, "BUTTON"))
        pNewNod = new CXI_BUTTON;
    else if (storm::iEquals(pcNodType, "VIDEO"))
        pNewNod = new CXI_VIDEO;
    else if (storm::iEquals(pcNodType, "SCROLLIMAGE"))
        pNewNod = new CXI_SCROLLIMAGE;
    else if (storm::iEquals(pcNodType, "IMAGECOLLECTION"))
        pNewNod = new CXI_IMGCOLLECTION;
    else if (storm::iEquals(pcNodType, "STRINGCOLLECTION"))
        pNewNod = new CXI_STRCOLLECTION;
    else if (storm::iEquals(pcNodType, "FOURIMAGES"))
        pNewNod = new CXI_FOURIMAGE;
    else if (storm::iEquals(pcNodType, "RECTANGLE"))
        pNewNod = new CXI_RECTANGLE;
    else if (storm::iEquals(pcNodType, "BOUNDER"))
        pNewNod = new CXI_BOUNDER;
    else if (storm::iEquals(pcNodType, "TITLE"))
        pNewNod = new CXI_TITLE;
    else if (storm::iEquals(pcNodType, "TEXTBUTTON"))
        pNewNod = new CXI_TEXTBUTTON;
    else if (storm::iEquals(pcNodType, "SCROLLBAR"))
        pNewNod = new CXI_SCROLLBAR;
    else if (storm::iEquals(pcNodType, "LINECOLLECTION"))
        pNewNod = new CXI_LINECOLLECTION;
    else if (storm::iEquals(pcNodType, "STATUSLINE"))
        pNewNod = new CXI_STATUSLINE;
    else if (storm::iEquals(pcNodType, "CHANGER"))
        pNewNod = new CXI_CHANGER;
    else if (storm::iEquals(pcNodType, "PICTURE"))
        pNewNod = new CXI_PICTURE;
    else if (storm::iEquals(pcNodType, "GLOWS"))
        pNewNod = new CXI_GLOWER;
    else if (storm::iEquals(pcNodType, "LRCHANGER"))
        pNewNod = new CXI_LRCHANGER;
    else if (storm::iEquals(pcNodType, "TWO_PICTURE"))
        pNewNod = new CXI_TWOPICTURE;
    else if (storm::iEquals(pcNodType, "SCROLLER"))
        pNewNod = new CXI_SCROLLER;
    else if (storm::iEquals(pcNodType, "QUESTTITLE"))
        pNewNod = new CXI_QUESTTITLE;
    else if (storm::iEquals(pcNodType, "QUESTTEXT"))
        pNewNod = new CXI_QUESTTEXTS;
    else if (storm::iEquals(pcNodType, "SLIDEPICTURE"))
        pNewNod = new CXI_SLIDEPICTURE;
    else if (storm::iEquals(pcNodType, "FORMATEDTEXT"))
        pNewNod = new CXI_FORMATEDTEXT;
    else if (storm::iEquals(pcNodType, "EDITBOX"))
        pNewNod = new CXI_EDITBOX;
    else if (storm::iEquals(pcNodType, "SLIDER"))
        pNewNod = new CXI_SLIDELINE;
    else if (storm::iEquals(pcNodType, "KEYCHOOSER"))
        pNewNod = new CXI_KEYCHANGER;
    else if (storm::iEquals(pcNodType, "VIDEORECTANGLE"))
        pNewNod = new CXI_VIDEORECT;
    else if (storm::iEquals(pcNodType, "VIMAGESCROLL"))
        pNewNod = new CXI_VIMAGESCROLL;
    else if (storm::iEquals(pcNodType, "PCEDITBOX"))
        pNewNod = new CXI_PCEDITBOX;
    else if (storm::iEquals(pcNodType, "SCROLLEDPICTURE"))
        pNewNod = new CXI_SCROLLEDPICTURE;
    else if (storm::iEquals(pcNodType, "WINDOW"))
        pNewNod = new CXI_WINDOW;
    else if (storm::iEquals(pcNodType, "CHECKBUTTON"))
        pNewNod = new CXI_CHECKBUTTONS;
    else if (storm::iEquals(pcNodType, "TABLE"))
        pNewNod = new CXI_TABLE;
    else if (storm::iEquals(pcNodType, "FRAME"))
        pNewNod = new CXI_BORDER;
    else if (storm::iEquals(pcNodType, "CONTEXTHELP"))
        m_pContHelp = pNewNod = new CXI_CONTEXTHELP;
    else if (storm::iEquals(pcNodType, "GLOWCURSOR"))
        m_pGlowCursorNode = pNewNod = new CXI_GLOWCURSOR;
    else if (storm::iEquals(pcNodType, "TEXT"))
        pNewNod = new CXI_TEXT;
    else if (storm::iEquals(pcNodType, "TRIGGER"))
        m_pTriggerNode = pNewNod = new CXI_TRIGGER;
    else if (storm::iEquals(pcNodType, "WINDROSE"))
        pNewNod = new CXI_WINDROSE;
    else
        core.Trace("Not supported node type:\"%s\"", pcNodType);
    return pNewNod;
}

void XINTERFACE::DeleteNode(const char *pcNodeName)
{
#ifdef STORM_TOUCH_UI
    ++mobileChanges_; // a node's state may change: the interface model is collected again
#endif
    if (!pcNodeName)
        return;
    // looking for a node by name
    CINODE *pPrevNod = nullptr;
    CINODE *pNod;
    for (pNod = m_pNodes; pNod; pNod = pNod->m_next)
    {
        if (pNod->m_nodeName && storm::iEquals(pNod->m_nodeName, pcNodeName))
            break;
        pPrevNod = pNod;
    }
    // found?
    if (pNod)
    {
        // checking pointers to a reference to a deleted node
        if (m_pCurNode == pNod)
            m_pCurNode = nullptr;
        if (m_pContHelp == pNod)
            m_pContHelp = nullptr;
        if (m_pGlowCursorNode == pNod)
            m_pGlowCursorNode = nullptr;
        if (m_pTriggerNode == pNod)
            m_pTriggerNode = nullptr;
        if (m_pMouseNode == pNod)
            m_pMouseNode = nullptr;
        if (m_pCurToolTipNode == pNod)
            m_pCurToolTipNode = nullptr;
        for (auto &locks : m_aLocksArray)
            std::erase(locks.aNode, pNod);
        // remove the found node from the list
        if (pPrevNod)
            pPrevNod->m_next = pNod->m_next;
        else
            m_pNodes = pNod->m_next;
        if (m_pEditor)
            m_pEditor->DelNode(pNod);
        delete pNod;
    }
}

// The tooltip of nodes made from the templates TOOLTIP_FRAME_SHADOW, _BACK, _FRAME, _TITLERECT, _TITLE (TEXT),
// _TITLEORN, _PICTURE and _TEXT (TEXT); the geometry is tooltip_layout.hpp.
void XINTERFACE::SetRichTooltip(const RichTooltip &tooltip)
{
    std::string missing;
    const auto node = [&](const char *name, int type) {
        CINODE *found = FindNode(name, nullptr);
        if (!found || found->m_nNodeType != type)
        {
            missing += missing.empty() ? name : fmt::format(", {}", name);
            return static_cast<CINODE *>(nullptr);
        }
        return found;
    };
    CINODE *shadow = node("tooltip_shadow", NODETYPE_BORDER);
    CINODE *back = node("tooltip_back", NODETYPE_PICTURE);
    CINODE *frame = node("tooltip_frame", NODETYPE_BORDER);
    CINODE *titleRect = node("tooltip_titlerect", NODETYPE_VIDEO);
    auto *title = static_cast<CXI_TEXT *>(node("tooltip_title", NODETYPE_TEXT));
    CINODE *ornament = node("tooltip_ornament", NODETYPE_PICTURE);
    auto *picture = static_cast<CXI_PICTURE *>(node("tooltip_picture", NODETYPE_PICTURE));
    auto *text = static_cast<CXI_TEXT *>(node("tooltip_text1", NODETYPE_TEXT));
    // the ship's speed instead of the picture
    CINODE *windrose = tooltip.windrose ? node("tooltip_windrose", NODETYPE_WINDROSE) : nullptr;
    if (!missing.empty())
    {
        spdlog::error("MSG_INTERFACE_SET_TOOLTIP: no node {}", missing);
        return;
    }

    const auto rect = [](const XYRECT &r) { return storm::xi::TooltipRect{r.left, r.top, r.right, r.bottom}; };
    const XYRECT backAt = back->m_rect, shadowAt = shadow->m_rect, frameAt = frame->m_rect;
    const XYRECT titleRectAt = titleRect->m_rect, titleAt = title->m_rect, ornamentAt = ornament->m_rect;
    storm::xi::TooltipInput in;
    in.back = rect(backAt);
    in.text = rect(text->m_rect);
    in.picture_top = windrose ? windrose->m_rect.top : picture->m_rect.top;
    in.title_height = titleRectAt.bottom - titleRectAt.top;
    in.ornament_height = ornamentAt.bottom - ornamentAt.top;

    if (!tooltip.texture.empty())
        picture->SetNewPicture(false, tooltip.texture.c_str());
    if (!tooltip.group.empty() && !tooltip.picture.empty())
        picture->SetNewPictureByGroup(tooltip.group.c_str(), tooltip.picture.c_str());
    if (windrose)
    {
        in.picture_width = tooltip.picture_width;
        in.picture_height = tooltip.picture_height;
    }
    else if (picture->HasPicture())
    {
        // a picture without a size is shown 128 units square, as the original engine does
        in.picture_width = tooltip.picture_width > 0 ? tooltip.picture_width : 128;
        in.picture_height = tooltip.picture_height > 0 ? tooltip.picture_height : 128;
    }
    in.header = !tooltip.header.empty();
    text->SetText(tooltip.text);
    title->SetText(tooltip.header);
    if (in.header)
        in.title_width = static_cast<int32_t>(title->Measure(static_cast<float>(titleAt.right - titleAt.left)).first);
    in.node = rect(tooltip.node);
    in.min_width = tooltip.min_width;
    in.max_width = tooltip.max_width;
    in.screen_width = static_cast<int32_t>(dwScreenWidth);
    in.screen_height = static_cast<int32_t>(dwScreenHeight);
    in.measure = [text](float width) { return text->Measure(width); };
    const auto layout = storm::xi::LayoutTooltip(in);

    const auto at = [](CINODE *part, XYRECT r) { part->ChangePosition(r); };
    const auto xy = [](const storm::xi::TooltipRect &r) { return XYRECT{r.left, r.top, r.right, r.bottom}; };
    const XYRECT b = xy(layout.back);
    // the back's frame and shadow keep their distances from its sides
    const auto around = [&](const XYRECT &r) {
        return XYRECT{b.left + r.left - backAt.left, b.top + r.top - backAt.top, b.right + r.right - backAt.right,
                      b.bottom + r.bottom - backAt.bottom};
    };
    at(back, b);
    at(shadow, around(shadowAt));
    at(frame, around(frameAt));
    // the title's back keeps its distances from the back's top and sides and its height; the title sits in it
    const int32_t titleTop = b.top + titleRectAt.top - backAt.top;
    const XYRECT titleRectNow{b.left + titleRectAt.left - backAt.left, titleTop, b.right + titleRectAt.right - backAt.right,
                              titleTop + in.title_height};
    at(titleRect, titleRectNow);
    at(title, {titleRectNow.left + titleAt.left - titleRectAt.left, titleRectNow.top + titleAt.top - titleRectAt.top,
               titleRectNow.right + titleAt.right - titleRectAt.right,
               titleRectNow.bottom + titleAt.bottom - titleRectAt.bottom});
    const int32_t ornamentTop = b.top + ornamentAt.top - backAt.top;
    at(ornament, {ornamentAt.left + layout.shift, ornamentTop, ornamentAt.right + layout.shift,
                  ornamentTop + in.ornament_height});
    for (CINODE *part : {titleRect, static_cast<CINODE *>(title), ornament})
        part->m_bUse = in.header;
    picture->m_bUse = !windrose && in.picture_width > 0;
    if (in.picture_width > 0 && in.picture_height > 0)
        at(windrose ? windrose : picture, xy(layout.picture));
    at(text, xy(layout.text));
}

void XINTERFACE::SetTooltip(const char *pcHeader, const char *pcText1, uint32_t dwTextColor1, const char *pcText2,
                            uint32_t dwTextColor2, const char *pcText3, uint32_t dwTextColor3, const char *pcText4,
                            uint32_t dwTextColor4, const char *pcPicTextureName, const char *pcPicGroupName,
                            const char *pcPicImageName, int32_t nPicWidth, int32_t nPicHeight)
{
    CINODE *pTmpNod;
    pTmpNod = FindNode("tooltip_frame", nullptr);
    CXI_BORDER *pNodFrame =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_BORDER ? static_cast<CXI_BORDER *>(pTmpNod) : nullptr : nullptr;
    pTmpNod = FindNode("tooltip_titlerect", nullptr);
    CXI_RECTANGLE *pNodTitleRect =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_RECTANGLE ? static_cast<CXI_RECTANGLE *>(pTmpNod) : nullptr
                : nullptr;
    pTmpNod = FindNode("tooltip_picture", nullptr);
    CXI_PICTURE *pNodPic =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_PICTURE ? static_cast<CXI_PICTURE *>(pTmpNod) : nullptr : nullptr;
    pTmpNod = FindNode("tooltip_textborder2", nullptr);
    CINODE *pNodTextFrame2 = pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_RECTANGLE ? pTmpNod : nullptr : nullptr;
    pTmpNod = FindNode("tooltip_textborder4", nullptr);
    CINODE *pNodTextFrame4 = pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_RECTANGLE ? pTmpNod : nullptr : nullptr;
    pTmpNod = FindNode("tooltip_titile", nullptr);
    CXI_STRCOLLECTION *pNodTitle =
        pTmpNod
            ? pTmpNod->m_nNodeType == NODETYPE_STRINGCOLLECTION ? static_cast<CXI_STRCOLLECTION *>(pTmpNod) : nullptr
            : nullptr;
    pTmpNod = FindNode("tooltip_text1", nullptr);
    CXI_FORMATEDTEXT *pNodText1 =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_FORMATEDTEXTS ? static_cast<CXI_FORMATEDTEXT *>(pTmpNod) : nullptr
                : nullptr;
    pTmpNod = FindNode("tooltip_text2", nullptr);
    CXI_FORMATEDTEXT *pNodText2 =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_FORMATEDTEXTS ? static_cast<CXI_FORMATEDTEXT *>(pTmpNod) : nullptr
                : nullptr;
    pTmpNod = FindNode("tooltip_text3", nullptr);
    CXI_FORMATEDTEXT *pNodText3 =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_FORMATEDTEXTS ? static_cast<CXI_FORMATEDTEXT *>(pTmpNod) : nullptr
                : nullptr;
    pTmpNod = FindNode("tooltip_text4", nullptr);
    CXI_FORMATEDTEXT *pNodText4 =
        pTmpNod ? pTmpNod->m_nNodeType == NODETYPE_FORMATEDTEXTS ? static_cast<CXI_FORMATEDTEXT *>(pTmpNod) : nullptr
                : nullptr;
    if (!pNodFrame || !pNodTitleRect || !pNodPic || !pNodTextFrame2 || !pNodTextFrame4 || !pNodTitle || !pNodText1 ||
        !pNodText2 || !pNodText3 || !pNodText4)
    {
        core.Trace("Warning! Interface::SetTooltip - no precreated node");
        return;
    }
    pNodTitle->ChangeString(0, pcHeader);
    if (pcPicTextureName && pcPicTextureName[0])
        pNodPic->SetNewPicture(false, (char *)pcPicTextureName);
    if (pcPicGroupName && pcPicImageName && pcPicGroupName[0] && pcPicImageName[0])
        pNodPic->SetNewPictureByGroup((char *)pcPicGroupName, (char *)pcPicImageName);
    pNodPic->SetPictureSize(nPicWidth, nPicHeight);
    if (pcText1 && pcText1[0])
    {
        pNodText1->SetFormatedText((char *)pcText1);
        pNodText1->SetColor(dwTextColor1);
    }
    if (pcText2 && pcText2[0])
    {
        pNodText2->SetFormatedText((char *)pcText2);
        pNodText2->SetColor(dwTextColor2);
    }
    if (pcText3 && pcText3[0])
    {
        pNodText3->SetFormatedText((char *)pcText3);
        pNodText3->SetColor(dwTextColor3);
    }
    if (pcText4 && pcText4[0])
    {
        pNodText4->SetFormatedText((char *)pcText4);
        pNodText4->SetColor(dwTextColor4);
    }

    XYRECT rTitle, rPic, rTex1, rTex2Rect, rTex2, rTex3, rTex4Rect, rTex4;
    rTitle = pNodTitleRect->m_rect;
    rPic = pNodPic->m_rect;
    rTex1 = pNodText1->m_rect;
    rTex2 = pNodText2->m_rect;
    rTex3 = pNodText3->m_rect;
    rTex4 = pNodText4->m_rect;
    rTex2Rect = pNodTextFrame2->m_rect;
    rTex4Rect = pNodTextFrame4->m_rect;

    int32_t nAllHeight = TT_TITLE_OFFSET + TT_TITLE_HEIGHT;
    rTitle.top = TT_TITLE_OFFSET;
    rTitle.bottom = TT_TITLE_HEIGHT;

    if (nPicHeight > 0)
    {
        rPic.top = nAllHeight + TT_PIC_UP_OFFSET;
        rPic.bottom = nPicHeight;
        nAllHeight = rPic.top + rPic.bottom + TT_PIC_DOWN_OFFSET;
    }
    else
    {
        pNodPic->m_bUse = false;
    }

    int32_t nTmpH = pNodText1->GetAllHeight();
    if (nTmpH > 0)
    {
        rTex1.top = nAllHeight + TT_TEX1_UP_OFFSET;
        rTex1.bottom = nTmpH;
        nAllHeight = rTex1.top + rTex1.bottom + TT_TEX1_DOWN_OFFSET;
    }
    else
    {
        pNodText1->m_bUse = false;
    }

    nTmpH = pNodText2->GetAllHeight();
    if (nTmpH > 0)
    {
        rTex2Rect.top = nAllHeight + TT_TEX2RECT_UP_OFFSET;
        rTex2.top = rTex2Rect.top + TT_TEX2_UP_OFFSET;
        rTex2.bottom = nTmpH;
        rTex2Rect.bottom = rTex2.top - rTex2Rect.top + rTex2.bottom + TT_TEX2_DOWN_OFFSET;
        nAllHeight = rTex2Rect.top + rTex2Rect.bottom + TT_TEX2RECT_DOWN_OFFSET;
    }
    else
    {
        pNodTextFrame2->m_bUse = false;
        pNodText2->m_bUse = false;
    }

    nTmpH = pNodText3->GetAllHeight();
    if (nTmpH > 0)
    {
        rTex3.top = nAllHeight + TT_TEX3_UP_OFFSET;
        rTex3.bottom = nTmpH;
        nAllHeight = rTex3.top + rTex3.bottom + TT_TEX3_DOWN_OFFSET;
    }
    else
    {
        pNodText3->m_bUse = false;
    }

    nTmpH = pNodText4->GetAllHeight();
    if (nTmpH > 0)
    {
        rTex4Rect.top = nAllHeight + TT_TEX4RECT_UP_OFFSET;
        rTex4.top = rTex4Rect.top + TT_TEX4_UP_OFFSET;
        rTex4.bottom = nTmpH;
        rTex4Rect.bottom = rTex4.top - rTex4Rect.top + rTex4.bottom + TT_TEX4_DOWN_OFFSET;
        nAllHeight = rTex4Rect.top + rTex4Rect.bottom + TT_TEX4RECT_DOWN_OFFSET;
    }
    else
    {
        pNodTextFrame4->m_bUse = false;
        pNodText4->m_bUse = false;
    }

    nAllHeight += TT_FRAME_DOWN_OFFSET;

    // frame
    XYRECT rFrame = pNodFrame->m_rect;
    rFrame.top = (rFrame.top + rFrame.bottom - nAllHeight) / 2;
    rFrame.bottom = rFrame.top + nAllHeight;
    pNodFrame->ChangePosition(rFrame);
    // title
    rTitle.top += rFrame.top;
    rTitle.bottom += rTitle.top;
    pNodTitleRect->ChangePosition(rTitle);
    XYPOINT newTitlePnt;
    newTitlePnt.x = (rTitle.left + rTitle.right) / 2;
    newTitlePnt.y = rTitle.top + TT_TITLE_STRING_OFFSET;
    pNodTitle->ChangeStringPos(0, newTitlePnt);
    // pic
    rPic.top += rFrame.top;
    rPic.bottom += rPic.top;
    pNodPic->ChangePosition(rPic);
    // text 1
    rTex1.top += rFrame.top;
    rTex1.bottom += rTex1.top;
    pNodText1->ChangePosition(rTex1);
    // text 2 rect
    rTex2Rect.top += rFrame.top;
    rTex2Rect.bottom += rTex2Rect.top;
    pNodTextFrame2->ChangePosition(rTex2Rect);
    // text 2
    rTex2.top += rFrame.top;
    rTex2.bottom += rTex2.top;
    pNodText2->ChangePosition(rTex2);
    // text 3
    rTex3.top += rFrame.top;
    rTex3.bottom += rTex3.top;
    pNodText3->ChangePosition(rTex3);
    // text 4 rect
    rTex4Rect.top += rFrame.top;
    rTex4Rect.bottom += rTex4Rect.top;
    pNodTextFrame4->ChangePosition(rTex4Rect);
    // text 4
    rTex4.top += rFrame.top;
    rTex4.bottom += rTex4.top;
    pNodText4->ChangePosition(rTex4);
}

void XINTERFACE::ShowWindow(const char *pcWindowName, bool bShow)
{
#ifdef STORM_TOUCH_UI
    ++mobileChanges_; // a node's state may change: the interface model is collected again
#endif
    if (!m_pNodes)
        return;
    CINODE *pNod = m_pNodes->FindNode(pcWindowName);
    if (!pNod)
        return;
    if (pNod->m_nNodeType != NODETYPE_WINDOW)
        return;

    static_cast<CXI_WINDOW *>(pNod)->SetShow(bShow);
}

void XINTERFACE::DisableWindow(const char *pcWindowName, bool bDisable)
{
#ifdef STORM_TOUCH_UI
    ++mobileChanges_; // a node's state may change: the interface model is collected again
#endif
    if (!m_pNodes)
        return;
    CINODE *pNod = m_pNodes->FindNode(pcWindowName);
    if (!pNod)
        return;
    if (pNod->m_nNodeType != NODETYPE_WINDOW)
        return;

    static_cast<CXI_WINDOW *>(pNod)->SetActive(!bDisable);
}

void XINTERFACE::AddNodeToWindow(const char *pcNodeName, const char *pcWindowName)
{
#ifdef STORM_TOUCH_UI
    ++mobileChanges_; // a node's state may change: the interface model is collected again
#endif
    if (!m_pNodes)
    {
        core.Trace("Warning! Interface::AddNodeToWindow(%s,%s) : Empty node list", pcNodeName, pcWindowName);
        return;
    }

    CINODE *pNod = m_pNodes->FindNode(pcWindowName);
    if (!pNod || pNod->m_nNodeType != NODETYPE_WINDOW)
    {
        core.Trace("Warning! Interface::AddNodeToWindow(%s,%s) : Window not found", pcNodeName, pcWindowName);
        return;
    }

    static_cast<CXI_WINDOW *>(pNod)->AddNode(pcNodeName);
}

CXI_WINDOW *XINTERFACE::FindWindow(const char *pcWindowName)
{
    CINODE *pNod = m_pNodes->FindNode(pcWindowName);
    if (pNod && pNod->m_nNodeType == NODETYPE_WINDOW)
        return static_cast<CXI_WINDOW *>(pNod);
    return nullptr;
}

bool XINTERFACE::IsWindowActive(const char *pcWindowName)
{
    CINODE *pNod = m_pNodes->FindNode(pcWindowName);
    if (pNod && pNod->m_nNodeType == NODETYPE_WINDOW)
        return static_cast<CXI_WINDOW *>(pNod)->GetActive();
    return false;
}

void XINTERFACE::RegistryExitKey(const char *pcKeyName)
{
    m_asExitKey.push_back(pcKeyName);
}

int32_t XINTERFACE::StoreNodeLocksWithOff()
{
    m_aLocksArray.push_back(LocksInfo{});
    int32_t nStoreCode;
    for (nStoreCode = 0; nStoreCode < 1000; nStoreCode++)
    {
        int32_t n;
        for (n = 0; n < m_aLocksArray.size(); n++)
            if (m_aLocksArray[n].nSaveCode == nStoreCode)
                break;
        if (n == m_aLocksArray.size())
            break;
    }
    m_aLocksArray.back().nSaveCode = nStoreCode;
    for (CINODE *pNod = m_pNodes; pNod; pNod = pNod->m_next)
        if (!pNod->m_bLockedNode)
        {
            m_aLocksArray.back().aNode.push_back(pNod);
            pNod->m_bLockedNode = true;
        }
    return nStoreCode;
}

void XINTERFACE::RestoreNodeLocks(int32_t nStoreCode)
{
    int32_t n;
    for (n = 0; n < m_aLocksArray.size(); n++)
        if (m_aLocksArray[n].nSaveCode == nStoreCode)
            break;
    if (n == m_aLocksArray.size())
        return;
    for (int32_t i = 0; i < m_aLocksArray[n].aNode.size(); i++)
    {
        m_aLocksArray[n].aNode[i]->m_bLockedNode = false;
    }
    m_aLocksArray.erase(m_aLocksArray.begin() + n);
}

void XINTERFACE::DrawNode(CINODE *nod, uint32_t Delta_Time, int32_t startPrior, int32_t endPrior) const
{
    for (; nod != nullptr; nod = nod->m_next)
    {
        if (nod->GetPriority() < startPrior)
            continue;
        if (nod->GetPriority() > endPrior)
            break;
        if (nod->m_bUse)
        {
            if (nod == m_pGlowCursorNode)
            {
                nod->Draw(false, 0);
                continue;
            }
            if (nod == m_pCurNode)
            {
                if (m_pGlowCursorNode && m_pGlowCursorNode->m_bUse)
                    m_pGlowCursorNode->Draw(false, Delta_Time);
            }
            nod->Draw(nod == m_pCurNode, Delta_Time);
        }
        else
            nod->NotUsingTime(Delta_Time);
        DrawNode(nod->m_list, Delta_Time);
    }
}

#ifdef STORM_TOUCH_UI
// Answers a widget action: applied now or, when it queued script events, once they have run (MobileApplyActions runs
// them next), so that the model the UI gets next shows its result; refused after that model (MobileModelFrame): the
// screen draws a refusal at once, and an action before it in the same frame may have changed what its model was made of.
void XINTERFACE::MobileAnswer(uint64_t request, const storm::mobile::ActionOutcome &outcome, bool queuedEvents)
{
    if (outcome.state == storm::mobile::ActionOutcome::Deferred)
        return;
    if (outcome.state == storm::mobile::ActionOutcome::Refused)
        mobileRefusals_.emplace_back(request, outcome.reason);
    else if (queuedEvents)
        mobileHeldAnswers_.push_back(request);
    else
        storm::android::ui::answer(request, true, outcome.reason);
}

void XINTERFACE::MobileScreenEnded()
{
    MobileFlushAnswers(); // actions whose events released the interface took effect
    MobileFlushRefusals();
    storm::ScriptStateForget(); // no interface, no cached facts: gameplay writes are not looked at
    storm::android::showMobileScreen("");
    inventoryEquipCapability.invalidate();
    storm::mobile::ResetImages();
}

// The script events of the actions held in mobileHeldAnswers_ have run (or never will: the interface
// was released by them): they are applied.
void XINTERFACE::MobileFlushAnswers()
{
    for (const uint64_t request : mobileHeldAnswers_)
        storm::android::ui::answer(request, true, {});
    mobileHeldAnswers_.clear();
}

void XINTERFACE::MobileFlushRefusals()
{
    for (const auto &[request, reason] : mobileRefusals_)
        storm::android::ui::answer(request, false, reason);
    mobileRefusals_.clear();
}

// One widget action of the touch UI on the open interface (DoControl): applied, refused with a reason,
// or deferred (the save list retries it while its thumbnails load).
storm::mobile::ActionOutcome XINTERFACE::MobileApplyAction(const storm::ui::Action &action)
{
    using Outcome = storm::mobile::ActionOutcome;
    const auto refused = [](const char *reason) { return Outcome{Outcome::Refused, reason}; };
    const Outcome applied{Outcome::Applied, {}}, superseded{Outcome::Applied, "superseded by a newer value"},
        deferred{Outcome::Deferred, {}};
    if(action.screen=="goodstransfer"&&action.node=="ANDROID_GOODS_ORDER"){
        return MobileApplyGoodsTransfer(action)?applied:refused("the goods order does not apply now");
    }
    if(action.screen=="alchemy"&&action.node=="ANDROID_ALCHEMY_RECIPE"){
        return MobileApplyAlchemy(action)?applied:refused("the alchemy step does not apply now");
    }
    if(action.screen=="itemsbox"&&action.node=="ANDROID_TAKE_ALL"){
        return MobileApplyItemsBoxTakeAll(action)?applied:refused("take-all does not apply now");
    }
    if(action.screen=="colonycapture"&&action.node=="ANDROID_LOOT"){
        return MobileApplyColonyLoot(action)?applied:refused("the loot does not apply now");
    }
    
    DropDeferredSave("another action came first");
    if (action.screen == "selectcharacter" && action.node == "ANDROID_TUTORIAL_SKIP")
    {
        if (action.index != 0 || !storm::android::TutorialSkipSupported())
            return refused("no tutorial skip here");
        if (!storm::android::tutorialSkip.apply(action.value))
            return refused("the tutorial switch takes 1 or 0");
        return applied;
    }

    if (action.screen == "mainmenu" && action.node == "ANDROID_CONTINUE")
    {
        // «Продолжить» (main:Continue): the record the title names is loaded directly, with no save list in
        // between. The app's mainmenu.c AndroidContinue closes the title and posts evntLoad as save_load.c
        // ProcessLoad does; watched until the record is applied (load_watch.hpp).
        const auto record = storm::mobile::ContinueRecord(storm::android::mobileScreenRevision);
        if (!record)
        {
            spdlog::error("title: «Продолжить» asked, but there is no record to continue");
            return refused("no record to continue");
        }
        const std::string path = "SAVE\\" + record->profile + "\\" + record->file;
        VDATA *answer = core.Event(storm::app::script_event::AndroidContinue, "ss", record->profile.c_str(), record->file.c_str());
        int32_t started = 0;
        if (!answer || !answer->Get(started) || started != 1)
        {
            spdlog::error("title: no AndroidContinue script handler loaded '{}': «Продолжить» did nothing", path);
            return refused("no AndroidContinue script handler");
        }
        spdlog::info("load watch: '{}' asked for", path);
        storm::loadWatch().Requested(path);
        return applied;
    }
    if (action.screen == "save_load" && action.node == "ANDROID_SAVE_LIST")
    {
        auto *window = FindNode("MAIN_WINDOW", nullptr);
        const auto state = storm::mobile::ReadSaveList();
        if (!window || window->m_nNodeType != NODETYPE_WINDOW || !static_cast<CXI_WINDOW *>(window)->GetActive() || !state) return refused("the save list is not shown");
        const auto target = storm::mobile::saveListCapability.accept(*state, action.index, action.verb, action.value);
        if (!target) return refused("the save record is no longer listed");
        if (!storm::mobile::SelectSaveTarget(*target, OpenSaveSlots()))
        {
            // The original script populates thumbnails asynchronously and
            // temporarily makes newly paged slots unselectable. Retry the
            // identity-bound request while that cache loads, never a raw index.
            deferredSaveAction = target;
            deferredSaveRequest = action.request;
            deferredSaveDeadline = std::chrono::steady_clock::now() + kDeferredSaveWait;
            return deferred;
        }
        storm::mobile::saveListCapability.pending = target;
        storm::mobile::ActOnSaveTarget(*target, OpenSaveSlots());
        return applied;
    }
    if (action.screen == "save_load" && (action.node == "CONFIRM_YES" || action.node == "CUSTOM_SAVE_BTN_OK"))
    {
        const auto &pending = storm::mobile::saveListCapability.pending;
        if (pending && pending->owner.revision == storm::android::mobileScreenRevision)
        {
            if (!storm::mobile::RestoreSaveTarget(*pending, OpenSaveSlots()))
            {
                spdlog::warn("save_load: {} refused: the chosen record is no longer where the game lists it", action.node);
                return refused("the chosen record moved");
            }
            if (action.node == "CONFIRM_YES")
            {
                auto *mode = static_cast<VDATA *>(core.GetScriptVariable("g_nConfirmMode"));
                int32_t actual = -1;
                const int expected = pending->verb == "delete" ? 2 : pending->owner.saving ? 3 : 4;
                if (!mode || !mode->Get(actual) || actual != expected)
                {
                    spdlog::error("save_load: CONFIRM_YES refused: the game asks question {} instead of {}", actual, expected);
                    return refused("the game asks another question");
                }
                // The player's load: save_load.c ProcessLoad closes the interface and posts
                // evntLoad. Watched until the record is applied (load_watch.hpp).
                const auto index = static_cast<size_t>(pending->index);
                if (expected == 4 && index < pending->owner.records.size())
                {
                    const std::string record = "SAVE\\" + pending->owner.records[index].profile + "\\" +
                                               pending->owner.records[index].file;
                    spdlog::info("load watch: '{}' asked for", record);
                    storm::loadWatch().Requested(record);
                }
            }
            else if (!pending->owner.saving)
            {
                spdlog::error("save_load: CUSTOM_SAVE_BTN_OK refused: the chosen record is not a save");
                return refused("the chosen record is not a save");
            }
        }
    }
    const bool guardedEquip = action.node == "EQUIP_BUTTON" && action.verb == "press" && !action.value.empty();
    if (!guardedEquip)
        inventoryEquipCapability.invalidate();
    const auto find = [&](const auto &self, CINODE *node, const std::string &target) -> CINODE * {
        for (; node; node = node->m_next)
        {
            if (!node->m_bUse || node->m_bLockedNode) continue;
            if (node->m_nodeName && target == node->m_nodeName) return node;
            if (auto *child = self(self, node->m_list, target)) return child;
        }
        return nullptr;
    };
    auto *node = find(find, m_pNodes, action.node);
    if (node && (node->m_nNodeType == NODETYPE_PCEDITBOX || node->m_nNodeType == NODETYPE_EDITBOX))
    {
        // A quantity drag sends its amount as an ordered pair per step (zero, then the amount),
        // and every text waits a frame for its script event: a fast drag queued steps behind
        // each other and the amount trailed the finger. A text with a whole later pair for the
        // same box behind it is superseded: only the newest pair is applied.
        const auto later = std::count_if(storm::android::uiWidgetActions.begin(), storm::android::uiWidgetActions.end(),
                                         [&](const auto &next) { return next.screen == action.screen && next.node == action.node; });
        if (later >= 2)
            return superseded;
    }
    // A map's "release" ends the right-button hold while the window the hold opened has
    // locked the map (CXI_SCROLLEDPICTURE::MobileApply).
    if (!node && action.verb == "release")
        if (auto *map = FindNode(action.node.c_str(), nullptr); map && map->m_bUse && map->m_nNodeType == NODETYPE_SCROLLEDPICTURE)
            node = map;
    if (!node) return refused("no such node in use");
    if (!action.guard.empty())
    {
        bool still = false;
        if (action.screen == "hirecrew") {
            auto *owner = find(find, m_pNodes, "SHIPS_SCROLL");
            still = owner && owner->m_nNodeType == NODETYPE_SCROLLIMAGE &&
                    static_cast<CXI_SCROLLIMAGE *>(owner)->MobileHireCrewGuard(action.guard);
        } else still = storm::mobile::CommerceQuantityGuard(action.screen, action.node, AttributesPointer, action.guard);
        if (!still) return refused("the guarded row changed");
    }
    if (guardedEquip)
    {
        if (action.index != -1 || !node->m_bSelected || !node->m_bClickable || node->m_bLockStatus)
            return refused("the button cannot be pressed now");
        const int code = node->CheckCommandUsed(ACTION_MOUSECLICK) ? ACTION_MOUSECLICK : ACTION_ACTIVATE;
        if (!node->CheckCommandUsed(code))
            return refused("the button has no command");
        auto *table = core.Entity_GetAttributeClass(g_idInterface, "TABLE_ITEMS");
        auto *characters = core.Entity_GetAttributeClass(g_idInterface, "CHARACTERS_SCROLL");
        auto *tableNode = FindNode("TABLE_ITEMS", nullptr);
        const bool tableEnabled = tableNode && tableNode->m_bUse && tableNode->m_bClickable &&
                                  !tableNode->m_bLockedNode && !tableNode->m_bLockStatus;
        if (!inventoryEquipCapability.consume(action.value, storm::android::mobileScreenRevision,
                                             storm::mobile::InventorySelectedRowId(table, characters), tableEnabled))
            return refused("the equip offer is not current");
        bool stop = false;
        if (auto *next = node->DoAction(code, stop, true)) SetCurNode(next);
        return applied;
    }
    if (node->MobileApply(action))
        return applied;
    if (action.index == -1 && action.verb == "press" && node->m_bSelected && node->m_bClickable)
    {
        const int code = node->CheckCommandUsed(ACTION_MOUSECLICK) ? ACTION_MOUSECLICK : ACTION_ACTIVATE;
        if (node->CheckCommandUsed(code))
        {
            bool stop = false;
            if (auto *next = node->DoAction(code, stop, true)) SetCurNode(next);
                return applied;
        }
    }
    if (!node->mobileRefusal_.empty())
        return Outcome{Outcome::Refused, "the node did not take it: " + node->mobileRefusal_};
    return refused("the node did not take it");
}
#endif

// No interface is open. The touch UI still draws the one that closed until it hears that no other follows: the
// scripts open the next section or menu some frames after they closed the last (interface.c ILaunchAfterFrame:
// the posted event LaunchIAfterFrame counts frames down and then launches it). Without that event posted nothing
// follows, and the UI shows the game again in this frame. A load the player asked for follows too (save_load.c
// ProcessLoad closes the interface and posts evntLoad for the next frame): the screen stays until the load's cover is
// up (EngineUi::Loading) or the load fails, else the HUD flashed over the old scene for that frame.
void XINTERFACE::MobileInterfaceGone()
{
#ifdef STORM_TOUCH_UI
    if (!m_bUse && !core.EventPosted("LaunchIAfterFrame") && !storm::loadWatch().Armed())
        storm::android::ui::interfaceGone();
#endif
}

// The script events the nodes queued (MSG_INTERFACE_SET_EVENT), newest first.
void XINTERFACE::RunNodeEvents()
{
    m_events.Run([](const storm::xi::NodeEvents::Event &event) {
        core.Event(event.name, "ls", event.command, event.node.c_str());
    });
}

#ifdef STORM_TOUCH_UI
storm::mobile::ActionOutcome XINTERFACE::MobileAskReach(const storm::ui::Action &action)
{
    return storm::mobile::AskReach(
        action,
        [&](const std::string &text) {
            storm::ui::Action edit = action;
            edit.verb = "edit";
            edit.value = text;
            const auto outcome = MobileApplyAction(edit);
            RunNodeEvents();
            return outcome;
        },
        [&] {
            auto *field = core.Entity_GetAttributeClass(g_idInterface, action.node.c_str());
            return field ? static_cast<int>(field->GetAttributeAsDword("str", 0)) : 0;
        },
        mobileReach_);
}

// The touch UI's actions queued so far, in the order the player made them. The script events an action queued run
// before the next action is applied and before the model goes out (mobile_action_frame.hpp): the UI draws the game's
// answer in the frame of the tap. The scripts' own posted events keep their time.
void XINTERFACE::MobileApplyActions()
{
    while (!storm::android::uiWidgetActions.empty() && m_bUse)
    {
        auto action = storm::android::uiWidgetActions.front();
        storm::android::uiWidgetActions.pop_front();
        if (const char *misdirected = storm::mobile::ActionMisdirected(action, storm::android::mobileScreen,
                                                                       storm::android::mobileScreenRevision))
        {
            spdlog::info("UI action {} {}[{}] {} of opening {} refused: {} ({} #{})", action.screen, action.node,
                         action.index, action.verb, action.opening, misdirected, storm::android::mobileScreen,
                         storm::android::mobileScreenRevision);
            storm::android::ui::answer(action.request, false, misdirected);
            continue;
        }
        // Whatever it does, the model is collected again and goes out (unchanged, it is the answer).
        ++mobileChanges_;
        mobileModelResend_ = true;
        const storm::mobile::UiAction::Scope programmatic(storm::mobile::uiAction); // silent: the UI clicked for the press
        const uint64_t eventsBefore = m_events.Added();
        if (action.node != mobileReach_.node)
            mobileReach_ = {};
        const auto outcome = action.verb == "reach" ? MobileAskReach(action) : MobileApplyAction(action);
        if (outcome.state == storm::mobile::ActionOutcome::Refused)
            spdlog::info("UI action {} {}[{}] {} '{}' refused: {}", action.screen, action.node, action.index, action.verb, action.value, outcome.reason);
        const bool queued = m_events.Added() != eventsBefore;
        MobileAnswer(action.request, outcome, queued);
        if (queued)
        {
            RunNodeEvents();
            MobileFlushAnswers();
        }
    }
}
#endif

void XINTERFACE::DoControl()
{
    int32_t nExitKey;
    CONTROL_STATE cs;
    if (!m_bUse)
        return;

#ifdef STORM_TOUCH_UI
    if (deferredSaveAction)
    {
        const auto state = storm::mobile::ReadSaveList();
        auto *window = FindNode("MAIN_WINDOW", nullptr);
        if (!state || !storm::mobile::SaveListCapability::current(*deferredSaveAction, *state) || !window ||
            window->m_nNodeType != NODETYPE_WINDOW || !static_cast<CXI_WINDOW *>(window)->GetActive())
            DropDeferredSave("the save list changed");
        else if (std::chrono::steady_clock::now() >= deferredSaveDeadline)
            DropDeferredSave("the save record stayed unselectable");
        else if (storm::mobile::SelectSaveTarget(*deferredSaveAction, OpenSaveSlots()))
        {
            const auto target = *deferredSaveAction;
            const uint64_t request = deferredSaveRequest;
            deferredSaveAction.reset();
            deferredSaveRequest = 0;
            storm::mobile::saveListCapability.pending = target;
            storm::mobile::ActOnSaveTarget(target, OpenSaveSlots());
            MobileAnswer(request, {}, true);
        }
    }
    MobileApplyActions();
    if (!m_bUse) return;
#endif
    core.Controls->GetControlState("IContextHelp", cs);

    if (m_nInterfaceMode == CONTEXTHELP_IMODE)
    {
        if (cs.state == CST_ACTIVATED || cs.state == CST_INACTIVATED)
            ReleaseContextHelpData();
        return;
    }

    if (cs.state == CST_ACTIVATED)
    {
        GetContextHelpData();
        return;
    }

    if (m_pEditor && m_pEditor->ProcessControl())
        return;

    if (bDisableControl)
    {
        core.Controls->GetControlState(INTERFACE_CONTROL_RIGHT, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_LEFT, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_UP, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_DOWN, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_LSHIFT, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_RSHIFT, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_ENTER, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_BACK, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_BREAK, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_LCLICK, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState(INTERFACE_CONTROL_RCLICK, cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState("IStartButton", cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState("IUp2", cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState("IDown2", cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState("IRight2", cs);
        if (cs.state != CST_INACTIVE)
            return;
        core.Controls->GetControlState("ILeft2", cs);
        if (cs.state != CST_INACTIVE)
            return;

        for (nExitKey = 0; nExitKey < m_asExitKey.size(); nExitKey++)
        {
            core.Controls->GetControlState((char *)m_asExitKey[nExitKey].c_str(), cs);
            if (cs.state != CST_INACTIVE)
                return;
        }
    }
    if (!g_bIExclusiveMode && !DiskCheck)
        return;
    bDisableControl = false;

    for (nExitKey = 0; nExitKey < m_asExitKey.size(); nExitKey++)
    {
        core.Controls->GetControlState((char *)m_asExitKey[nExitKey].c_str(), cs);
        if (cs.state == CST_ACTIVATED)
        {
            core.Event("exitCancel");
            break;
        }
    }

    int wActCode = ACTION_NOTHING;

    KEYSTATE curKS;
    curKS.dwKeyCode = 0;

    bool bDeClick = false;
    bool bWasFirst = false;
    m_bMouseClick = false;
    m_bDblMouseClick = false;
    core.Controls->GetControlState(INTERFACE_CONTROL_LCLICK, cs);
    if (cs.state == CST_ACTIVATED)
    {
        m_bMouseClick = true;
        m_idButton = MOUSE_LBUTTON;
        bWasFirst = true;
    }
    if (cs.state == CST_INACTIVATED)
    {
        bDeClick = true;
        m_idButton = MOUSE_LBUTTON;
        if (bDeClick && m_pMouseNode && m_pMouseNode->m_bMakeActionInDeclick)
        {
            MouseDeClick();
        }
    }
    if (cs.state == CST_ACTIVE)
    {
        m_bMouseClick = true;
        m_idButton = MOUSE_LBUTTON;
    }

    core.Controls->GetControlState(INTERFACE_CONTROL_RCLICK, cs);
    if (!m_bMouseClick && cs.state == CST_ACTIVATED)
    {
        m_bMouseClick = true;
        m_idButton = MOUSE_RBUTTON;
        bWasFirst = true;
        core.Event("MouseRClickDown");
    }
    if (cs.state == CST_INACTIVATED)
    {
        core.Event("MouseRClickUP");
    }
    if (!m_bMouseClick && cs.state == CST_ACTIVE)
    {
        m_bMouseClick = true;
        m_idButton = MOUSE_RBUTTON;
    }

    if (m_bMouseClick || m_bDblMouseClick)
    {
        MouseClick(bWasFirst);
    }
    else
    {
        bool bFirstPress = false;

        // right press
        core.Controls->GetControlState(INTERFACE_CONTROL_RIGHT, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.rightButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState("IRight2", cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.rightButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // left press
        core.Controls->GetControlState(INTERFACE_CONTROL_LEFT, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.leftButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState("ILeft2", cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.leftButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // up press
        core.Controls->GetControlState(INTERFACE_CONTROL_UP, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.upButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState("IUp2", cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.upButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // down press
        core.Controls->GetControlState(INTERFACE_CONTROL_DOWN, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.downButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState("IDown2", cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.downButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // left shift press
        core.Controls->GetControlState(INTERFACE_CONTROL_LSHIFT, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.shiftButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // right shift press
        core.Controls->GetControlState(INTERFACE_CONTROL_RSHIFT, cs);
        if (cs.state == CST_ACTIVE || cs.state == CST_ACTIVATED)
            curKS.shiftButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // enter button press
        core.Controls->GetControlState(INTERFACE_CONTROL_ENTER, cs);
        if (cs.state == CST_ACTIVATED) //~!~
            curKS.enterButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState("IStartButton", cs);
        if (cs.state == CST_ACTIVATED)
            curKS.enterButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        // back button press
        core.Controls->GetControlState(INTERFACE_CONTROL_BACK, cs);
        if (cs.state == CST_ACTIVATED)
            curKS.backButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;
        core.Controls->GetControlState(INTERFACE_CONTROL_BREAK, cs);
        if (cs.state == CST_ACTIVATED)
            curKS.backButton = true;
        if (cs.state == CST_ACTIVATED)
            bFirstPress = true;

        int32_t nWeel = 0;
        if (m_pMouseWeel)
            m_pMouseWeel->Get(nWeel);
        if (nWeel != 0 && m_pCurNode && m_pCurNode->IsWeelActive())
        {
            if (nWeel > 0)
                curKS.upButton = true;
            else
                curKS.downButton = true;
        }

        if (AttributesPointer)
        {
            ATTRIBUTES *pA = AttributesPointer->GetAttributeClass("KeyStates");
            if (pA)
                pA->SetAttributeUseDword("shift", curKS.shiftButton);
        }

        if (oldKeyState.dwKeyCode == -1)
            oldKeyState.dwKeyCode = curKS.dwKeyCode;

        if (oldKeyState.dwKeyCode != curKS.dwKeyCode)
        {
            // Ctrl with an arrow: ctrlleft/ctrlright where the node has those commands, else as without Ctrl
            const auto control = [&](int action) {
                return m_pCurNode && m_pCurNode->CheckCommandUsed(action) &&
                       core.Controls->GetAsyncKeyState(VK_CONTROL) < 0;
            };
            if (curKS.rightButton)
            {
                if (control(ACTION_CTRLRIGHT))
                    wActCode = ACTION_CTRLRIGHT;
                else if (curKS.shiftButton)
                    wActCode = ACTION_SPEEDRIGHT;
                else
                    wActCode = ACTION_RIGHTSTEP;
            }
            if (curKS.leftButton)
            {
                if (control(ACTION_CTRLLEFT))
                    wActCode = ACTION_CTRLLEFT;
                else if (curKS.shiftButton)
                    wActCode = ACTION_SPEEDLEFT;
                else
                    wActCode = ACTION_LEFTSTEP;
            }
            if (curKS.upButton)
            {
                if (curKS.shiftButton)
                    wActCode = ACTION_SPEEDUP;
                else
                    wActCode = ACTION_UPSTEP;
            }
            if (curKS.downButton)
            {
                if (curKS.shiftButton)
                    wActCode = ACTION_SPEEDDOWN;
                else
                    wActCode = ACTION_DOWNSTEP;
            }
            if (curKS.enterButton)
                wActCode = ACTION_ACTIVATE;
            if (curKS.backButton)
                wActCode = ACTION_DEACTIVATE;

            if (m_pCurNode == nullptr)
            {
                if (wActCode == ACTION_DEACTIVATE)
                    core.Event("exitCancel");
                return;
            }

            bool bBreakPress = false;
            if (!m_pCurNode->m_bLockStatus && wActCode != ACTION_NOTHING)
            {
                if (m_nPressDelay == 0)
                {
                    if (!m_bNotFirstPress)
                    {
                        m_nPressDelay = m_nMaxPressDelay;
                        m_bNotFirstPress = true;
                    }
                    CINODE *pNewNod = m_pCurNode->DoAction(wActCode, bBreakPress, bFirstPress);
                    if (pNewNod != nullptr)
                    {
                        SetCurNode(pNewNod);
                        bBreakPress = true;
                    }
                }
            }
            else
            {
                m_nPressDelay = 0;
                m_bNotFirstPress = false;
            }

            if (bBreakPress || curKS.dwKeyCode == 0)
                oldKeyState.dwKeyCode = curKS.dwKeyCode;
        }
        else
        {
            m_nPressDelay = 0;
            m_bNotFirstPress = false;
        }
    }
}

CINODE *XINTERFACE::GetActivingNode(CINODE *findRoot)
{
    CINODE *retVal = nullptr;

    while (findRoot)
    {
        if (findRoot->m_bClickable)
        {
            retVal = findRoot;
            break;
        }
        if ((retVal = GetActivingNode(findRoot->m_list)) != nullptr)
            break;

        findRoot = findRoot->m_next;
    }

    return retVal;
}

// The player's copy of a strings file the game writes into (MSG_INTERFACE_SAVE_STRINGS_TO_FILE): under the settings
// folder at the path the game names, which is otherwise inside the game folder.
static std::filesystem::path PlayerStringsFile(const std::string &file)
{
    return storm::storage::folders().settings / "strings" / storm::storage::slashPath(storm::AsciiLower(file));
}

void XINTERFACE::WriteStringsFile(const std::string &file, const std::string &section, const std::string &key,
                                  const std::string &value)
{
    const auto target = PlayerStringsFile(file);
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    auto ini = std::filesystem::exists(target) ? fio->OpenIniFile(target.string().c_str())
                                                : fio->CreateIniFile(target.string().c_str(), false);
    if (!ini)
    {
        spdlog::error("strings file {}: cannot write {}", file, target.string());
        return;
    }
    ini->WriteString(section.c_str(), key.c_str(), value.c_str());
    ini->Flush();
}

std::string XINTERFACE::ReadStringsFile(const std::string &file, const std::string &section, const std::string &key)
{
    const auto copy = PlayerStringsFile(file);
    auto ini = std::filesystem::exists(copy) ? fio->OpenIniFile(copy.string().c_str()) : fio->OpenIniFile(file.c_str());
    char value[1024]{};
    if (ini)
        ini->ReadString(section.c_str(), key.c_str(), value, sizeof(value) - 1, "");
    return value;
}

void XINTERFACE::UpdateMouseEffects()
{
    const float x = fXMousePos + m_lXMouse, y = fYMousePos + m_lYMouse;
    for (CINODE *node = m_pNodes; node != nullptr; node = node->m_next)
    {
        if (!node->m_bUseMouseEffect || !node->m_nodeName)
            continue;
        const bool on = node->m_bUse && x >= node->m_rect.left && x <= node->m_rect.right && y >= node->m_rect.top &&
                        y <= node->m_rect.bottom;
        if (on == node->m_bMouseEffectOn)
            continue;
        node->m_bMouseEffectOn = on;
        core.Event("Event_NodeMouseEffect", "sl", node->m_nodeName, on ? 1 : 0);
    }
}

// the first node under the mouse whose hover trigger is on
void XINTERFACE::HoverTriggerNode()
{
    const float x = fXMousePos + m_lXMouse, y = fYMousePos + m_lYMouse;
    for (CINODE *node = m_pNodes ? m_pNodes->FindNode(x, y) : nullptr; node != nullptr;
         node = node->m_next ? node->m_next->FindNode(x, y) : nullptr)
        if (node->m_bUse && node->m_bUseTrigger && node->m_nodeName)
        {
            auto *const table = node->m_nNodeType == NODETYPE_TABLE ? static_cast<CXI_TABLE *>(node) : nullptr;
            if (table && !table->TriggersAt(FXYPOINT(x, y)))
                continue;
            const auto part = table ? table->TriggerPart(FXYPOINT(x, y)) : storm::xi::HoverTrigger::Part{};
            static_cast<CXI_TRIGGER *>(m_pTriggerNode)->Hover(node->m_nodeName, part);
            return;
        }
    static_cast<CXI_TRIGGER *>(m_pTriggerNode)->Hover({}, {});
}

void XINTERFACE::MouseMove()
{
    if (m_nInterfaceMode == CONTEXTHELP_IMODE)
        return;
    CONTROL_STATE csv, csh;
    core.Controls->GetControlState(INTERFACE_MOUSE_VERT, csv);
    core.Controls->GetControlState(INTERFACE_MOUSE_HORZ, csh);

    float fOutX = 0.f;
    float fOutY = 0.f;

    CINODE *pNod = nullptr;

    if (csv.lValue != 0 || csh.lValue != 0)
    {
        m_nMouseLastClickTimeCur = 0;

        fYMousePos -= csv.fValue;
        fXMousePos += csh.fValue;

        if (fYMousePos < 0)
        {
            fOutY = fYMousePos;
            fYMousePos = 0.f;
        }
        if (fYMousePos > dwScreenHeight)
        {
            fOutY = fYMousePos - dwScreenHeight;
            fYMousePos = static_cast<float>(dwScreenHeight);
        }

        if (fXMousePos < 0)
        {
            fOutX = fXMousePos;
            fXMousePos = 0.f;
        }
        if (fXMousePos > dwScreenWidth)
        {
            fOutX = fXMousePos - dwScreenWidth;
            fXMousePos = static_cast<float>(dwScreenWidth);
        }

        // an interface screen takes the system pointer where it is (controls InterfacePointer)
        if (const auto pointer = core.Controls->InterfacePointer())
        {
            fOutX = fOutY = 0.f;
            fXMousePos = pointer->first * dwScreenWidth;
            fYMousePos = pointer->second * dwScreenHeight;
        }

        m_bShowMouse = true;
        vMouse[0].pos.x = vMouse[1].pos.x = fXMousePos - MouseSize.x / 2;
        vMouse[2].pos.x = vMouse[3].pos.x = fXMousePos + MouseSize.x / 2;
        vMouse[0].pos.y = vMouse[2].pos.y = fYMousePos - MouseSize.y / 2;
        vMouse[1].pos.y = vMouse[3].pos.y = fYMousePos + MouseSize.y / 2;

        m_pCurToolTipNode = nullptr;
        pNod = m_pNodes ? m_pNodes->FindNode(fXMousePos + m_lXMouse, fYMousePos + m_lYMouse) : nullptr;
        while (pNod != nullptr)
        {
            if (pNod->m_bUse)
            {
                if (!m_pCurToolTipNode && pNod->CheckByToolTip(fXMousePos + m_lXMouse, fYMousePos + m_lYMouse))
                    m_pCurToolTipNode = pNod;
                if (!pNod->m_bLockedNode)
                {
                    if (pNod->m_bSelected)
                        pNod->MouseThis(fXMousePos + m_lXMouse, fYMousePos + m_lYMouse);
                    if (pNod->m_bMouseSelect && pNod->m_bSelected)
                    {
                        SetCurNode(pNod);
                        break;
                    }
                }
            }
            if (pNod->m_next == nullptr)
                break;
            pNod = pNod->m_next->FindNode(fXMousePos + m_lXMouse, fYMousePos + m_lYMouse);
        }
        if (m_pTriggerNode)
            HoverTriggerNode();
        UpdateMouseEffects();
    }
    else
    {
        if (m_pCurToolTipNode)
            m_pCurToolTipNode->CheckByToolTip(fXMousePos + m_lXMouse, fYMousePos + m_lYMouse);
    }

    ATTRIBUTES *pA = AttributesPointer->GetAttributeClass("mousepos");
    if (!pA)
        pA = AttributesPointer->CreateSubAClass(AttributesPointer, "mousepos");
    if (pA)
    {
        pA->SetAttributeUseFloat("x", fXMousePos + m_lXMouse);
        pA->SetAttributeUseFloat("y", fYMousePos + m_lYMouse);
    }

    if (fXMousePos < m_fpMouseOutZoneOffset.x)
        fOutX += fXMousePos - m_fpMouseOutZoneOffset.x;
    if (fXMousePos > dwScreenWidth - m_fpMouseOutZoneOffset.x)
        fOutX += fXMousePos - dwScreenWidth + m_fpMouseOutZoneOffset.x;

    if (fYMousePos < m_fpMouseOutZoneOffset.y)
        fOutY += fYMousePos - m_fpMouseOutZoneOffset.y;
    if (fYMousePos > dwScreenHeight - m_fpMouseOutZoneOffset.y)
        fOutY += fYMousePos - dwScreenHeight + m_fpMouseOutZoneOffset.y;

    if (fOutX != 0.f || fOutY != 0.f)
    {
        for (pNod = m_pNodes; pNod != nullptr; pNod = pNod->m_next)
        {
            pNod->MoveMouseOutScreen(fOutX, fOutY);
        }
    }
}

void XINTERFACE::MouseClick(bool bFirstClick)
{
    if (!bFirstClick && m_nPressDelay > 0)
        return;
    CINODE *clickNod =
        GetClickNode(m_pNodes, static_cast<int32_t>(fXMousePos) + m_lXMouse, static_cast<int32_t>(fYMousePos) + m_lYMouse);
    if (!clickNod)
    {
        if (bFirstClick)
            m_pMouseNode = nullptr;
        return;
    }
    if (!m_bNotFirstPress)
    {
        m_nPressDelay = m_nMaxPressDelay;
        m_bNotFirstPress = true;
    }

    if (bFirstClick && m_nMouseLastClickTimeCur > 0 && clickNod->CheckCommandUsed(ACTION_MOUSEDBLCLICK))
    {
        m_bDblMouseClick = true;
    }
    m_nMouseLastClickTimeCur = m_nMouseLastClickTimeMax;

    if (clickNod != nullptr) //~!~
        if (m_pCurNode == nullptr || !m_pCurNode->m_bLockStatus)
        {
            if (bFirstClick)
                m_pMouseNode = clickNod;
            else if (m_pMouseNode != clickNod)
                return;

            if (m_idButton == MOUSE_LBUTTON && clickNod->m_bMakeActionInDeclick)
            {
                clickNod->MakeLClickPreaction();
            }
            else
            {
                bool bBreakPress;
                CINODE *pNewNod;

                if (m_bDblMouseClick)
                    if (m_idButton == MOUSE_LBUTTON)
                        pNewNod = clickNod->DoAction(ACTION_MOUSEDBLCLICK, bBreakPress, bFirstClick);
                    else
                        pNewNod = clickNod->DoAction(ACTION_MOUSERDBLCLICK, bBreakPress, bFirstClick);
                else if (m_idButton == MOUSE_LBUTTON)
                    pNewNod = clickNod->DoAction(ACTION_MOUSECLICK, bBreakPress, bFirstClick);
                else
                    pNewNod = clickNod->DoAction(ACTION_MOUSERCLICK, bBreakPress, bFirstClick);

                if (pNewNod != nullptr)
                {
                    if (pNewNod != m_pCurNode)
                        m_bNotFirstPress = false;
                    SetCurNode(pNewNod);
                }
                if (bBreakPress)
                {
                    m_bNotFirstPress = false;
                    m_bMouseClick = false;
                }
                m_bDblMouseClick = false;
            }
        }
}

void XINTERFACE::MouseDeClick()
{
    if (!m_pMouseNode || !m_pMouseNode->m_bMakeActionInDeclick)
        return;

    bool bBreakPress = true;
    CINODE *pNewNod = nullptr;
    if (m_idButton == MOUSE_LBUTTON)
        pNewNod = m_pMouseNode->DoAction(ACTION_MOUSECLICK, bBreakPress, true);

    if (pNewNod != nullptr)
    {
        if (pNewNod != m_pCurNode)
            m_bNotFirstPress = false;
        SetCurNode(pNewNod);
    }
    if (bBreakPress)
    {
        m_bNotFirstPress = false;
        m_bMouseClick = false;
    }
}

CINODE *XINTERFACE::GetClickNode(CINODE *searchNod, int32_t xPos, int32_t yPos) const
{
    CINODE *findNod = nullptr;

    while (searchNod != nullptr)
    {
        if (searchNod->m_bUse && !searchNod->m_bLockedNode)
        {
            if (searchNod->m_bSelected && searchNod->m_bClickable && searchNod->CheckCommandUsed(ACTION_MOUSECLICK))
            {
                if (searchNod->IsClick(m_idButton, xPos, yPos))
                    findNod = searchNod;
            }
            if (searchNod->m_list != nullptr)
            {
                CINODE *tmpNod = GetClickNode(searchNod, xPos, yPos);
                if (tmpNod != nullptr)
                    findNod = tmpNod;
            }
        }

        searchNod = searchNod->m_next;
    }

    return findNod;
}

void XINTERFACE::SetCameraControl(bool enabled)
{
    if (cameraControl_ == enabled)
        return;
    cameraControl_ = enabled;
    cameraControlArmed_ = false;
    m_bMouseClick = false;
    m_bDblMouseClick = false;
    m_nMouseLastClickTimeCur = 0;
    if (AttributesPointer)
        AttributesPointer->SetAttributeUseDword("cameraControl", enabled ? 1 : 0);
}

void XINTERFACE::DoCameraControl()
{
    CONTROL_STATE confirm, cancel, rightClick;
    core.Controls->GetControlState("XI_CameraConfirm", confirm);
    core.Controls->GetControlState("XI_CameraCancel", cancel);
    core.Controls->GetControlState("IRClick", rightClick);
    if (!cameraControlArmed_)
    {
        cameraControlArmed_ =
            confirm.state == CST_INACTIVE && cancel.state == CST_INACTIVE && rightClick.state == CST_INACTIVE;
        return;
    }
    if (cancel.state == CST_ACTIVATED || rightClick.state == CST_ACTIVATED)
        core.Event("XI_CameraCancel");
    else if (confirm.state == CST_ACTIVATED)
        core.Event("XI_CameraConfirm");
}

void XINTERFACE::ReleaseOld()
{
    SetCameraControl(false);
    if (m_pEditor)
        m_pEditor->ReCreate();

    ReleaseContextHelpData();
    delete[] m_strDefHelpTextureFile;
    m_strDefHelpTextureFile = nullptr;

    oldKeyState.dwKeyCode = 0;
    for (int i = 0; i < m_nStringQuantity; i++)
    {
        delete[] m_stringes[i].sStringName;
        m_stringes[i].sStringName = nullptr;
        FONT_RELEASE(pRenderService, m_stringes[i].fontNum);
    }
    m_nStringQuantity = 0;

    m_events.Clear();

    while (m_pNodes != nullptr)
    {
        m_pNodes->ReleaseAll();
        CINODE *pNod = m_pNodes;
        m_pNodes = m_pNodes->m_next;
        delete pNod;
    }
    m_pCurNode = nullptr;
    m_pContHelp = nullptr;
    m_pGlowCursorNode = nullptr;
    m_pTriggerNode = nullptr;
    m_pCurToolTipNode = nullptr;
    m_aLocksArray.clear();

    while (m_imgLists != nullptr)
    {
        PICTURE_TEXTURE_RELEASE(pPictureService, m_imgLists->sImageListName, m_imgLists->idTexture);
        delete[] m_imgLists->sImageListName;
        m_imgLists->sImageListName = nullptr;
        delete[] m_imgLists->sImageName;
        m_imgLists->sImageName = nullptr;
        delete[] m_imgLists->sPicture;
        m_imgLists->sPicture = nullptr;
        IMAGE_Entity *pCur = m_imgLists;
        m_imgLists = m_imgLists->next;
        delete pCur;
    }

    m_asExitKey.clear();

    m_bUse = false;
    m_pMouseNode = nullptr;
}

bool XINTERFACE::SetCurNode(CINODE *pNod)
{
    if (m_pCurNode == pNod)
        return false;
    m_pCurNode = pNod;

    if (m_pContHelp != nullptr)
        static_cast<CXI_CONTEXTHELP *>(m_pContHelp)->ChangeNode(pNod);

    return true;
}

uint32_t XINTERFACE::AttributeChanged(ATTRIBUTES *patr)
{
    if (patr != nullptr && patr->GetParent() != nullptr && patr->GetParent()->GetParent() != nullptr)
    {
        const char *sParentName = patr->GetParent()->GetParent()->GetThisName();
        if (sParentName == nullptr || !storm::iEquals(sParentName, "pictures"))
            return 0;
        const char *sImageName = patr->GetParent()->GetThisName();
        if (sImageName == nullptr)
            return 0;
        IMAGE_Entity *pImList = m_imgLists;
        while (pImList != nullptr)
        {
            if (pImList->sImageName != nullptr && storm::iEquals(pImList->sImageName, sImageName))
                break;
            pImList = pImList->next;
        }
        // no this picture / create new
        if (pImList == nullptr)
        {
            pImList = new IMAGE_Entity;
            if (pImList == nullptr)
            {
                throw std::runtime_error("Allocation memory error");
            }
            *pImList = {};
            const auto len = strlen(sImageName) + 1;
            if ((pImList->sImageName = new char[len]) == nullptr)
            {
                throw std::runtime_error("Allocate memory error");
            }
            memcpy(pImList->sImageName, sImageName, len);
            pImList->next = m_imgLists;
            m_imgLists = pImList;
        }
        if (patr->GetThisName() == nullptr)
            return 0;
        if (storm::iEquals(patr->GetThisName(), "pic"))
        {
            delete[] pImList->sPicture;
            pImList->sPicture = nullptr;
            if (patr->HasValue())
            {
                const auto len = strlen(patr->GetThisAttr()) + 1;
                if ((pImList->sPicture = new char[len]) == nullptr)
                {
                    throw std::runtime_error("Allocate memory error");
                }
                memcpy(pImList->sPicture, patr->GetThisAttr(), len);
            }
            if (pImList->sImageListName == nullptr)
                return 0;
            pImList->imageID = pPictureService->GetImageNum(pImList->sImageListName, pImList->sPicture);
        }
        if (storm::iEquals(patr->GetThisName(), "tex"))
        {
            if (pImList->sImageListName != nullptr)
                pPictureService->ReleaseTextureID(pImList->sImageListName);
            delete[] pImList->sImageListName;
            pImList->sImageListName = nullptr;
            if (patr->HasValue())
            {
                const auto len = strlen(patr->GetThisAttr()) + 1;
                if ((pImList->sImageListName = new char[len]) == nullptr)
                {
                    throw std::runtime_error("Allocate memory error");
                }
                memcpy(pImList->sImageListName, patr->GetThisAttr(), len);
            }
            pImList->idTexture = pPictureService->GetTextureID(pImList->sImageListName);
            pImList->imageID = pPictureService->GetImageNum(pImList->sImageListName, pImList->sPicture);
        }
    }
    return 0;
}

bool XINTERFACE::SFLB_DoSaveFileData(const char *saveName, const char *gameSaveData) const
{
    if (saveName == nullptr || gameSaveData == nullptr || !*gameSaveData)
        return false;
    // The save list names a record "<hero> · <location>": the description gets the hero and
    // the location of the game in progress (mobile_save_list.hpp SaveFacts). The game's own
    // parser (save_load.c ParseSaveData) reads its five fields and ignores what follows.
    const std::string described = storm::save::DescribeSave(gameSaveData);
    const char *saveData = described.c_str();
    const int32_t slen = strlen(saveData) + 1;
    if (slen <= 1)
        return false;

    // Without a screenshot (no surface: an autosave while the app goes to the background; no
    // screen shooter entity) the save is still written, with its data and without a thumbnail
    // (SurfaceDataSize 0): seadogs.c LoadGame refuses a record without a description.
    const entid_t ei = core.GetEntityId("SCRSHOTER");
    const int32_t textureId = ei ? static_cast<int32_t>(core.Send_Message(ei, "l", MSG_SCRSHOT_MAKE)) : -1;
    const bool shot = textureId != -1;
    if (!shot)
        spdlog::warn("Save '{}' is written without a thumbnail: {}", saveName, ei ? "no screenshot" : "no screen shooter");

    D3DSURFACE_DESC dscr{};
    if (shot)
        pRenderService->TextureLevelDesc(textureId, 0, dscr);

    auto pdat = static_cast<char *>(malloc(sizeof(SAVE_DATA_HANDLE) + slen));
    if (pdat == nullptr)
    {
        throw std::runtime_error("allocate memory error");
    }

    ((SAVE_DATA_HANDLE *)pdat)->StringDataSize = slen;
    ((SAVE_DATA_HANDLE *)pdat)->SurfaceDataSize = 0;
    memcpy(&pdat[sizeof(SAVE_DATA_HANDLE)], saveData, slen);

    int32_t ssize = 0;
    if (shot && dscr.Height > 0)
    {
        D3DLOCKED_RECT lockRect;
        if (pRenderService->TextureLock(textureId, 0, lockRect, D3DLOCK_READONLY))
        {
            ssize = lockRect.Pitch * dscr.Height;
            pdat = static_cast<char *>(realloc(pdat, sizeof(SAVE_DATA_HANDLE) + slen + ssize));
            ((SAVE_DATA_HANDLE *)pdat)->SurfaceDataSize = ssize;
            memcpy(&pdat[sizeof(SAVE_DATA_HANDLE) + slen], lockRect.pBits, ssize);
            pRenderService->TextureUnlock(textureId, 0);
        }
        else
            core.Trace("Can`t lock screenshot texture");
    }

    const bool saved = core.SetSaveData(saveName, pdat, sizeof(SAVE_DATA_HANDLE) + slen + ssize);
    free(pdat);
    return saved;
}

void XINTERFACE::ReleaseSaveFindList()
{
    while (m_pSaveFindRoot)
    {
        SAVE_FIND_DATA *p = m_pSaveFindRoot;
        m_pSaveFindRoot = m_pSaveFindRoot->next;
        delete[] p->save_file_name;
        p->save_file_name = nullptr;
        STORM_DELETE(p);
    }
}

void XINTERFACE::AddFindData(std::filesystem::path filePath)
{
    auto *p = new SAVE_FIND_DATA;
    if (p)
    {
        const auto sSaveFileName = filePath.filename().u8string();
        p->time = std::filesystem::last_write_time(filePath);
        p->file_size = 0; // original code always passed 0 to file_size
        p->next = m_pSaveFindRoot;
        m_pSaveFindRoot = p;
        const auto len = sSaveFileName.size() + 1;
        p->save_file_name = new char[len];
        if (p->save_file_name)
        {
            memcpy(p->save_file_name, sSaveFileName.c_str(), len);
        }
    }
}

void XINTERFACE::Sorting_FindData()
{
    if (!m_pSaveFindRoot)
    {
        return; // do nothing (empty list)
    }
    bool bMakeSorting = true;
    while (bMakeSorting)
    {
        bMakeSorting = false;
        SAVE_FIND_DATA *pprev = nullptr;
        for (SAVE_FIND_DATA *pcur = m_pSaveFindRoot; pcur->next; pcur = pcur->next)
        {
            if (pcur->next->time > pcur->time)
            {
                bMakeSorting = true;
                SAVE_FIND_DATA *p1 = pcur;
                SAVE_FIND_DATA *p2 = pcur->next;
                p1->next = p2->next;
                p2->next = p1;
                if (pprev)
                    pprev->next = p2;
                else
                    m_pSaveFindRoot = p2;
                pcur = p2;
            }
            pprev = pcur;
        }
    }
}

XINTERFACE::SAVE_FIND_DATA *XINTERFACE::GetSaveDataByIndex(int n) const
{
    SAVE_FIND_DATA *p = m_pSaveFindRoot;
    for (int i = 0; i < n; i++)
        if (p)
            p = p->next;
    return p;
}

char *XINTERFACE::SaveFileFind(int32_t saveNum, char *buffer, size_t bufSize, int32_t &fileSize)
{
    if (!m_pSaveFindRoot) // create save file list
    {
        // get file name for searching (whith full path)
        const char *sSavePath = AttributesPointer->GetAttribute("SavePath");
        if (sSavePath != nullptr)
        {
            fio->_CreateDirectory(sSavePath);
        }

        const auto vFilePaths = fio->_GetFsPathsByMask(sSavePath, nullptr, true);
        for (std::filesystem::path filePath : vFilePaths)
        {
            AddFindData(filePath);
        }
        // common part
        Sorting_FindData();
    }

    // default setting for finded file
    fileSize = 0;
    if (buffer)
        buffer[0] = 0;
    // get data for save file by his index
    SAVE_FIND_DATA *pSFD = GetSaveDataByIndex(saveNum);
    if (!pSFD)
    {
        ReleaseSaveFindList();
        return nullptr;
    }
    fileSize = pSFD->file_size;
    if (pSFD->save_file_name)
    {
        int q = strlen(pSFD->save_file_name);
        if (q >= static_cast<int>(bufSize))
            q = bufSize - 1;
        if (q > 0)
            strncpy_s(buffer, bufSize, pSFD->save_file_name, q);
        if (q >= 0)
            buffer[q] = 0;
    }
    return buffer;
}

bool XINTERFACE::NewSaveFileName(const char *fileName) const
{
    if (fileName == nullptr)
    {
        return false;
    }
    // The autosave records' names are taken for good: a record of the player never gets one,
    // so an autosave never replaces it (save_autosave.hpp). The game then tries its next name.
    if (storm::save::AutosaveRecordNumber(fileName) != 0)
    {
        return false;
    }

    // Save names come from player input; no fixed-size buffer.
    const char *sSavePath = AttributesPointer->GetAttribute("SavePath");
    const std::string param = sSavePath == nullptr ? std::string(fileName) : std::string(sSavePath) + "\\" + fileName;

    return !(fio->_FileOrDirectoryExists(param.c_str()));
}

std::string XINTERFACE::NextAutosaveRecord(const std::string &profile) const
{
    const std::string folder = "SAVE\\" + profile;
    fio->_CreateDirectory(folder.c_str());
    storm::save::AutosaveRotation<std::filesystem::file_time_type> rotation;
    int present = 0;
    for (const std::filesystem::path &file : fio->_GetFsPathsByMask(folder.c_str(), nullptr, true))
    {
        const auto utf8 = file.filename().u8string();
        const std::string name(utf8.begin(), utf8.end());
        if (storm::save::AutosaveRecordNumber(name) == 0)
            continue;
        std::error_code error;
        const auto written = std::filesystem::last_write_time(file, error);
        if (error)
        {
            // Unreadable: treated as written longest ago, so it is the one replaced.
            spdlog::error("Autosave record '{}': cannot read its time: {}", file.string(), error.message());
            rotation.Add(name, std::filesystem::file_time_type::min());
        }
        else
            rotation.Add(name, written);
        ++present;
    }
    const std::string record = storm::save::AutosaveRecordName(rotation.Next());
    spdlog::info("Autosave record for profile '{}': '{}' ({} of {} exist; {})", profile, record, present,
                 storm::save::kAutosaveRecords, present < storm::save::kAutosaveRecords ? "a free one" : "the oldest");
    return record;
}

void XINTERFACE::DeleteSaveFile(const char *fileName)
{
    if (fileName == nullptr)
    {
        return;
    }
    const char *sSavePath = AttributesPointer->GetAttribute("SavePath");
    const std::string param = sSavePath == nullptr ? std::string(fileName) : std::string(sSavePath) + "\\" + fileName;
    fio->_DeleteFile(param.c_str());
}

uint32_t XINTERFACE_BASE::GetBlendColor(uint32_t minCol, uint32_t maxCol, float fBlendFactor)
{
    int32_t ad = static_cast<int32_t>(ALPHA(maxCol)) - static_cast<int32_t>(ALPHA(minCol));
    int32_t rd = static_cast<int32_t>(RED(maxCol)) - static_cast<int32_t>(RED(minCol));
    int32_t gd = static_cast<int32_t>(GREEN(maxCol)) - static_cast<int32_t>(GREEN(minCol));
    int32_t bd = static_cast<int32_t>(BLUE(maxCol)) - static_cast<int32_t>(BLUE(minCol));
    ad = ALPHA(minCol) + static_cast<int32_t>(ad * fBlendFactor);
    rd = RED(minCol) + static_cast<int32_t>(rd * fBlendFactor);
    gd = GREEN(minCol) + static_cast<int32_t>(gd * fBlendFactor);
    bd = BLUE(minCol) + static_cast<int32_t>(bd * fBlendFactor);
    return ARGB(ad, rd, gd, bd);
}

void XINTERFACE::AddNodeToList(CINODE *nod, int32_t priority)
{
    if (nod == nullptr)
        return;
    if (m_pNodes == nullptr || m_pNodes->GetPriority() > priority)
    {
        nod->m_next = m_pNodes;
        m_pNodes = nod;
        return;
    }
    CINODE *pnod;
    for (pnod = m_pNodes; pnod->m_next != nullptr; pnod = pnod->m_next)
        if (pnod->GetPriority() <= priority && pnod->m_next->GetPriority() > priority)
            break;
    nod->m_next = pnod->m_next;
    pnod->m_next = nod;
}

void XINTERFACE::SetExclusiveNode(CINODE *nod)
{
    g_bIExclusiveMode = true;
    for (CINODE *pnod = m_pNodes; pnod != nullptr; pnod = pnod->m_next)
        pnod->m_bLockedNode = true;
    if (nod != nullptr)
        nod->m_bLockedNode = false;
}

void XINTERFACE::AddExclusiveNode(CINODE *nod)
{
    if (nod != nullptr)
        nod->m_bLockedNode = false;
}

void XINTERFACE::ExitFromExclusive()
{
    g_bIExclusiveMode = false;
    for (CINODE *pnod = m_pNodes; pnod != nullptr; pnod = pnod->m_next)
        pnod->m_bLockedNode = false;
}

void XINTERFACE::ReleaseDinamicPic(const char *sPicName)
{
    if (sPicName == nullptr)
        return;

    IMAGE_Entity *prevImg = nullptr;
    IMAGE_Entity *findImg;
    for (findImg = m_imgLists; findImg != nullptr; findImg = findImg->next)
    {
        if (findImg->sImageName != nullptr && storm::iEquals(findImg->sImageName, sPicName))
            break;
        prevImg = findImg;
    }
    if (findImg == nullptr)
        return;

    PICTURE_TEXTURE_RELEASE(pPictureService, findImg->sImageListName, findImg->idTexture);
    delete[] findImg->sImageListName;
    findImg->sImageListName = nullptr;
    delete[] findImg->sImageName;
    findImg->sImageName = nullptr;
    delete[] findImg->sPicture;
    findImg->sPicture = nullptr;
    if (prevImg == nullptr)
        m_imgLists = findImg->next;
    else
        prevImg->next = findImg->next;
}

int32_t FindMaxStrForWidth(VRenderer *pVR, int nW, char *str, int nFontID, float fScale)
{
    if (!pVR || !str || str[0] == '\0')
        return 0;
    int nPrev = -1;
    for (int curLen = strlen(str); curLen >= 0; curLen--)
    {
        if (str[curLen] == 32 || curLen == 0)
        {
            int nFirst = curLen;
            if (curLen != 0)
                nFirst++;
            if (pVR->StringWidth(&str[nFirst], nFontID, fScale) < nW)
            {
                nPrev = nFirst;
            }
            else
            {
                if (nPrev == -1)
                    nPrev = nFirst;
                break;
            }
            if (curLen == 0)
                break;
        }
    }
    return nPrev;
}

int32_t XINTERFACE::PrintIntoWindow(int32_t wl, int32_t wr, int32_t idFont, uint32_t dwFCol, uint32_t dwBCol, int32_t align,
                                 bool shadow, float scale, int32_t sxs, int32_t sys, int32_t left, int32_t top, const char *str,
                                 int nWidthForScaleCorrecting, int nSplit)
{
    if (!str)
        return 0;
    int32_t strWidth = pRenderService->StringWidth(str, idFont, scale);

    if (nWidthForScaleCorrecting > 0 && strWidth > nWidthForScaleCorrecting)
    {
        if (nSplit == 0)
        {
            // Do not split the line, but reduce the font scale
            scale *= static_cast<float>(nWidthForScaleCorrecting) / strWidth;
            strWidth = pRenderService->StringWidth(str, idFont, scale);
        }
        else
        {
            // Split the line with advancement by a given number
            int maxWidth = 0;
            const int nPrev = -1;
            char strLocTmp[1024];
            strcpy_s(strLocTmp, str);
            while (true) //~!~
            {
                int nStart = FindMaxStrForWidth(pRenderService, nWidthForScaleCorrecting, strLocTmp, idFont, scale);
                const int curWidth = PrintIntoWindow(wl, wr, idFont, dwFCol, dwBCol, align, shadow, scale, sxs, sys,
                                                     left, top, &strLocTmp[nStart]);
                if (curWidth > maxWidth)
                    maxWidth = curWidth;
                if (nStart == 0)
                    break;
                while (nStart > 0 && strLocTmp[nStart - 1] == 0x20)
                    nStart--;
                strLocTmp[nStart] = '\0';
                top += nSplit;
            }
            return maxWidth;
        }
    }

    int32_t strLeft = left;
    if (align == PR_ALIGN_RIGHT)
        strLeft = left - strWidth;
    if (align == PR_ALIGN_CENTER)
        strLeft = left - strWidth / 2;
    int32_t strRight = strLeft + strWidth;

    if (strLeft >= wl && strRight <= wr)
    {
        return pRenderService->ExtPrint(idFont, dwFCol, dwBCol, align, shadow, scale, sxs, sys, left, top, "%s", str);
    }

    char *newStr = const_cast<char *>(str); // TODO: Rewrite this code so the string is not (temporarily) modified
    while (strLeft < wl && newStr != nullptr && newStr[0] != 0)
    {
        newStr += utf8::u8_inc(newStr);
        strWidth = pRenderService->StringWidth(newStr, idFont, scale);
        strLeft = strRight - strWidth;
    }
    if (newStr != nullptr)
    {
        strRight = strLeft + strWidth;
        int32_t nEnd = strlen(newStr);
        while (nEnd > 0 && strRight > wr)
        {
            nEnd -= utf8::u8_dec(newStr + nEnd);
            const char chOld = newStr[nEnd];
            newStr[nEnd] = 0;
            strWidth = pRenderService->StringWidth(newStr, idFont, scale);
            newStr[nEnd] = chOld;
            strRight = strLeft + strWidth;
        }
        if (nEnd > 0)
        {
            const char chOld = newStr[nEnd];
            newStr[nEnd] = 0;
            strWidth = pRenderService->ExtPrint(idFont, dwFCol, dwBCol, PR_ALIGN_LEFT, shadow, scale, sxs, sys, strLeft,
                                                top, "%s", newStr);
            newStr[nEnd] = chOld;
            return strWidth;
        }
        return 0;
    }

    return pRenderService->ExtPrint(idFont, dwFCol, dwBCol, PR_ALIGN_LEFT, shadow, scale, sxs, sys, strLeft, top, "%s",
                                    newStr);
}

void XINTERFACE::IncrementGameTime(uint32_t dwDeltaTime)
{
    bool bYesChange = false;
    m_dwCurDeltaTime += dwDeltaTime;

    while (m_dwCurDeltaTime >= 1000)
    {
        m_dwGameTimeSec++;
        m_dwCurDeltaTime -= 1000;
        bYesChange = true;
    }

    while (m_dwGameTimeSec >= 60)
    {
        m_dwGameTimeMin++;
        m_dwGameTimeSec -= 60;
    }

    while (m_dwGameTimeMin >= 60)
    {
        m_dwGameTimeHour++;
        m_dwGameTimeMin -= 60;
    }

    if (bYesChange && m_bUse)
        core.Event("ievent_SetGameTime", "lll", m_dwGameTimeHour, m_dwGameTimeMin, m_dwGameTimeSec);
}

char *AddAttributesStringsToBuffer(char *inBuffer, char *prevStr, ATTRIBUTES *pAttr)
{
    size_t prevLen = 0;
    if (prevStr != nullptr)
        prevLen = strlen(prevStr) + std::size(".") - 1;

    const int q = pAttr->GetAttributesNum();
    for (int k = 0; k < q; k++)
    {
        ATTRIBUTES *pA = pAttr->GetAttributeClass(k);
        if (pA == nullptr)
            continue;

        const char *attrVal = pA->GetThisAttr();
        const char *attrName = pA->GetThisName();
        if (attrName && attrVal && attrVal[0])
        {
            int nadd = std::size("\n") - 1 + strlen(attrName) + std::size("=") - 1 + strlen(attrVal) + 1;
            nadd += prevLen;
            if (inBuffer != nullptr)
                nadd += strlen(inBuffer);

            auto pNew = new char[nadd];
            if (pNew == nullptr)
                continue;
            pNew[0] = 0;

            if (inBuffer)
            {
                strcat_s(pNew, nadd, inBuffer);
                strcat_s(pNew, nadd, "\n");
            }

            if (prevStr)
            {
                strcat_s(pNew, nadd, prevStr);
                strcat_s(pNew, nadd, ".");
            }

            strcat_s(pNew, nadd, attrName);
            strcat_s(pNew, nadd, "=");
            strcat_s(pNew, nadd, attrVal);

            delete[] inBuffer;
            inBuffer = pNew;
        }

        if (pA->GetAttributesNum() != 0)
        {
            char param[512];
            param[0] = 0;
            if (prevStr)
                sprintf_s(param, "%s.", prevStr);
            strcat_s(param, pA->GetThisName());
            inBuffer = AddAttributesStringsToBuffer(inBuffer, param, pA);
        }
    }

    return inBuffer;
}

void XINTERFACE::SaveOptionsFile(const char *fileName, ATTRIBUTES *pAttr)
{
    if (!fileName || !pAttr) return;
    const auto target = std::filesystem::u8path(fio->ConvertPathResource(fileName));
#ifdef STORM_TOUCH_UI
    auto pending=target;
    pending += ".storm-tmp";
#else
    const auto &pending=target;
#endif
    std::error_code error;
    if(!target.parent_path().empty())std::filesystem::create_directories(target.parent_path(),error);
    bool saved=false;
    if(!error) {
        auto file=fio->_CreateFile(pending.string().c_str(),std::ios::binary|std::ios::out|std::ios::trunc);
        if(file.is_open()) {
            std::unique_ptr<char[]> buffer(AddAttributesStringsToBuffer(nullptr,nullptr,pAttr));
            const bool written=!buffer || fio->_WriteFile(file,buffer.get(),static_cast<std::streamsize>(strlen(buffer.get())));
            fio->_FlushFileBuffers(file);
            fio->_CloseFile(file);
            saved=written && !file.fail();
#ifdef STORM_TOUCH_UI
            if(saved) {std::filesystem::rename(pending,target,error);saved=!error;}
#endif
        }
    }
    if(!saved) {
        core.Trace("Could not save options '%s' (resolved '%s'), filesystem error=%d: %s",fileName,target.string().c_str(),error.value(),error.message().c_str());
#ifdef STORM_TOUCH_UI
        storm::android::ui::alert("settings.notSaved"); // the UI's one toast place, the top edge
        std::error_code cleanup;
        std::filesystem::remove(pending,cleanup);
#endif
    }
}

void XINTERFACE::LoadOptionsFile(std::string_view fileName, ATTRIBUTES *pAttr)
{
    constexpr const unsigned int OPTION_NAME_MAX_LENGTH = 512;
    constexpr const unsigned int OPTION_VALUE_MAX_LENGTH = 1024;

    if (fileName.empty() || pAttr == nullptr)
    {
        return;
    }

    auto fileS = fio->_CreateFile(fileName.data(), std::ios::binary | std::ios::in);
    if (!fileS.is_open())
    {
        return;
    }

    const uint32_t fileSize = fio->_GetFileSize(fileName.data());
    if (fileSize == 0)
    {
        core.Event("evntOptionsBreak");
        fio->_CloseFile(fileS);
        return;
    }

    std::string buffer(fileSize + 1, '\0'); // + 1 for '\0'
    fio->_ReadFile(fileS, buffer.data(), fileSize);
    if (pAttr) //~!~
    {
        storm::removeCarriageReturn(buffer);
        storm::parseOptions(buffer, *pAttr);
    }

    fio->_CloseFile(fileS);
}

void XINTERFACE::GetContextHelpData()
{
    ReleaseContextHelpData();

    const char *texName = nullptr;

    if (m_pCurNode)
    {
        texName = m_pCurNode->m_strHelpTextureFile;
        m_frectHelpTextureUV = m_pCurNode->m_frectHelpTextureUV;
        if (texName == nullptr)
        {
            VDATA *pvdat = core.Event("ievntGetHelpTexture", "s", m_pCurNode->m_nodeName);
            if (pvdat != nullptr)
                pvdat->Get(texName);
            if (texName != nullptr && strlen(texName) < 1)
                texName = nullptr;
        }
    }
    if (!texName)
    {
        texName = m_strDefHelpTextureFile;
        m_frectHelpTextureUV = m_frectDefHelpTextureUV;
    }

    if (texName != nullptr)
        m_idHelpTexture = pRenderService->TextureCreate(texName);
    if (m_idHelpTexture != -1)
        m_nInterfaceMode = CONTEXTHELP_IMODE;
}

void XINTERFACE::ReleaseContextHelpData()
{
    TEXTURE_RELEASE(pRenderService, m_idHelpTexture);
    m_nInterfaceMode = DEFAULT_IMODE;
}

void XINTERFACE::ShowContextHelp()
{
    if (m_nInterfaceMode != CONTEXTHELP_IMODE)
        return;
    if (m_idHelpTexture == -1)
        return;

    XI_ONLYONETEX_VERTEX pV[4];
    for (int i = 0; i < 4; i++)
        pV[i].pos.z = 1.f;

    uint32_t oldTFactor;
    pRenderService->GetRenderState(D3DRS_TEXTUREFACTOR, &oldTFactor);

    pRenderService->TextureSet(0, m_idHelpTexture);

    pV[0].pos.x = pV[2].pos.x = 0; //(float)GlobalRect.left;
    pV[0].tu = pV[2].tu = m_frectHelpTextureUV.left;

    pV[1].pos.x = pV[3].pos.x = static_cast<float>(dwScreenWidth); //(float)GlobalRect.right;
    pV[1].tu = pV[3].tu = m_frectHelpTextureUV.right;

    pV[0].pos.y = pV[1].pos.y = 0; //(float)GlobalRect.top;
    pV[0].tv = pV[1].tv = m_frectHelpTextureUV.top;

    pV[2].pos.y = pV[3].pos.y = static_cast<float>(dwScreenHeight); //(float)GlobalRect.bottom;
    pV[2].tv = pV[3].tv = m_frectHelpTextureUV.bottom;

    pRenderService->SetRenderState(D3DRS_TEXTUREFACTOR, m_dwContHelpColor);
    pRenderService->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, XI_ONLYONETEX_FVF, 2, pV, sizeof(XI_ONLYONETEX_VERTEX),
                                    "iBlindPictures");
    pRenderService->SetRenderState(D3DRS_TEXTUREFACTOR, oldTFactor);
}

int XINTERFACE::LoadIsExist()
{
    char *sCurLngName = GetStringService()->GetLanguage();
    if (sCurLngName == nullptr)
    {
        return 0;
    }

    char param[1024];
    const char *sSavePath = AttributesPointer->GetAttribute("SavePath");
    if (sSavePath != nullptr)
    {
        fio->_CreateDirectory(sSavePath);
    }

    bool bFindFile = false;
    const auto vFilenames = fio->_GetPathsOrFilenamesByMask(sSavePath, "*", true);
    for (std::string path : vFilenames)
    {
        char datBuf[512];
        if (snprintf(param, sizeof(param), "%s", path.c_str()) >= static_cast<int>(sizeof(param)))
            continue;
        if (storm::ReadSaveDescription(param, sizeof(datBuf), datBuf))
        {
            int nLen = strlen(datBuf);
            int i;
            for (i = strlen(datBuf); i >= 0 && datBuf[i] != '@'; i--)
                ;
            if (i < 0)
            {
                i = 0;
            }
            if (datBuf[i] == '@')
            {
                i++;
            }
            if (storm::iEquals(sCurLngName, &datBuf[i]))
            {
                bFindFile = true;
                break;
            }
        }
    }
    return bFindFile ? 1 : 0;
}

// controls Container
CONTROLS_CONTAINER::CONTROLS_CONTAINER()
{
    pContainers = nullptr;
}

CONTROLS_CONTAINER::~CONTROLS_CONTAINER()
{
    CONTEINER_DESCR *pCont = pContainers;
    while (pContainers)
    {
        CONTEINER_DESCR *pCont = pContainers;
        pContainers = pContainers->next;

        while (pCont->pControls)
        {
            CONTEINER_DESCR::CONTROL_DESCR *pCntrl = pCont->pControls;
            pCont->pControls = pCont->pControls->next;
            delete[] pCntrl->controlName;
            pCntrl->controlName = nullptr;
            STORM_DELETE(pCntrl);
        }

        delete[] pCont->resultName;
        pCont->resultName = nullptr;

        STORM_DELETE(pCont);
    }
}

bool CONTROLS_CONTAINER::Init()
{
    if (AttributesPointer != nullptr)
        return CreateConteinerList(AttributesPointer);
    return false;
}

void CONTROLS_CONTAINER::Execute(uint32_t delta_time)
{
    CONTEINER_DESCR *pCont = pContainers;
    while (pCont)
    {
        CONTEINER_DESCR::CONTROL_DESCR *pDescr = pCont->pControls;
        CONTROL_STATE cs;
        CONTROL_STATE csPrev;
        cs.state = CST_INACTIVE;
        cs.fValue = 0.f;
        cs.lValue = 0;
        core.Controls->GetControlState(pCont->resultName, csPrev);
        while (pDescr)
        {
            if (pDescr->controlName)
            {
                CONTROL_STATE insideCS;
                core.Controls->GetControlState(pDescr->controlName, insideCS);

                switch (insideCS.state) //~!~
                {
                case CST_ACTIVATED:
                    if (csPrev.state != CST_ACTIVE && csPrev.state != CST_ACTIVATED)
                        cs.state = CST_ACTIVATED;
                    else
                        cs.state = CST_ACTIVE;
                    break;

                case CST_INACTIVATED:
                    if (cs.state != CST_ACTIVE && cs.state != CST_ACTIVATED)
                    {
                        if (csPrev.state != CST_INACTIVE && csPrev.state != CST_INACTIVATED)
                            cs.state = CST_INACTIVATED;
                        else
                            cs.state = CST_INACTIVE;
                    }
                    break;

                case CST_ACTIVE:
                    cs.state = CST_ACTIVE;
                    break;
                }

                float fVal = insideCS.fValue * pDescr->fValLimit;
                if (fVal == 0.f)
                    fVal = insideCS.lValue * pDescr->fValLimit;
                if (cs.fValue < fVal)
                    cs.fValue = fVal;

                const int32_t lVal = insideCS.lValue;
                if (cs.lValue < lVal)
                    cs.lValue = lVal;
            }
            pDescr = pDescr->next;
        }
        //debug code
        core.Controls->SetControlState(pCont->resultName, cs);
        core.Controls->GetControlState(pCont->resultName, csPrev);
        pCont = pCont->next;
    }
}

uint64_t CONTROLS_CONTAINER::ProcessMessage(MESSAGE &message)
{
    return 0;
}

bool CONTROLS_CONTAINER::CreateConteinerList(ATTRIBUTES *pA)
{
    if (!pA)
        return false;

    const int q = pA->GetAttributesNum();
    for (int i = 0; i < q; i++)
    {
        ATTRIBUTES *pAttr = pA->GetAttributeClass(i);
        if (!pAttr)
            continue;
        const char *containerName = pAttr->GetThisName();
        if (!containerName)
            continue;
        AddContainer(containerName);
        SetContainerLimitVal(containerName, static_cast<float>(atof(pAttr->GetThisAttr())));

        const int cntSize = pAttr->GetAttributesNum();
        for (int n = 0; n < cntSize; n++)
        {
            AddControlsToContainer(containerName, pAttr->GetAttributeName(n),
                                   static_cast<float>(atof(pAttr->GetAttribute(n))));
        }
    }

    return true;
}

void CONTROLS_CONTAINER::AddContainer(const char *container)
{
    if (!container)
        return;

    CONTEINER_DESCR *pCont = FindContainer(container);
    if (pCont)
        return;

    pCont = pContainers;
    pContainers = new CONTEINER_DESCR;
    if (!pContainers)
        throw std::runtime_error("allocate memory error");
    pContainers->fMaxVal = 1.f;
    pContainers->pControls = nullptr;
    pContainers->next = pCont;

    const auto len = strlen(container) + 1;
    pContainers->resultName = new char[len];
    if (!pContainers->resultName)
        throw std::runtime_error("allocate memory error");
    memcpy(pContainers->resultName, container, len);
}

void CONTROLS_CONTAINER::SetContainerLimitVal(const char *container, float fLimitVal)
{
    CONTEINER_DESCR *pCont = FindContainer(container);
    if (!pCont)
        return;
    pCont->fMaxVal = fLimitVal;
}

void CONTROLS_CONTAINER::AddControlsToContainer(const char *container, const char *controlName, float fValLimit)
{
    if (!container || !controlName)
        return;
    CONTEINER_DESCR *pCont = FindContainer(container);

    CONTEINER_DESCR::CONTROL_DESCR *pCtrl = pCont->FindControl(controlName);
    if (pCtrl)
        return;

    pCtrl = pCont->pControls;
    pCont->pControls = new CONTEINER_DESCR::CONTROL_DESCR;
    if (!pCont->pControls)
        throw std::runtime_error("allocate memory error");

    pCont->pControls->fValLimit = fValLimit;
    pCont->pControls->next = pCtrl;

    const auto len = strlen(controlName) + 1;
    pCont->pControls->controlName = new char[len];
    if (!pCont->pControls->controlName)
        throw std::runtime_error("allocate memory error");
    memcpy(pCont->pControls->controlName, controlName, len);
}

CONTROLS_CONTAINER::CONTEINER_DESCR *CONTROLS_CONTAINER::FindContainer(const char *sContainer)
{
    if (!sContainer)
        return nullptr;
    CONTEINER_DESCR *pCont = pContainers;
    while (pCont)
        if (pCont->resultName != nullptr && storm::iEquals(pCont->resultName, sContainer))
            return pCont;
    return nullptr;
}

CONTROLS_CONTAINER::CONTEINER_DESCR::CONTROL_DESCR *CONTROLS_CONTAINER::CONTEINER_DESCR::FindControl(
    const char *cntrlName)
{
    if (!cntrlName)
        return nullptr;

    CONTROL_DESCR *pCtrl = pControls;
    while (pCtrl)
    {
        if (pCtrl->controlName && storm::iEquals(pCtrl->controlName, cntrlName))
            return pCtrl;
        pCtrl = pCtrl->next;
    }

    return nullptr;
}
