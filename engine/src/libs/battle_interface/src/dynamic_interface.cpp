#ifdef STORM_TOUCH_UI
#include <platform/android_hud_presenter.hpp>
#include <platform/android_ui.hpp>
#include "game_message_target.hpp"
#include "game_task.hpp"
#include "image_source.hpp"
#endif
#include "dynamic_interface.h"

#include "bi_utils.h"
#include "core.h"
#include "quest_tracker.h"
#include "string_compare.hpp"
#include "vma.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

CREATE_CLASS(DynamicInterfaceService)

namespace
{
std::string GroupName(const char *name)
{
    std::string lower = name ? name : "";
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

#ifdef STORM_TOUCH_UI
// Where the images of a drawn group lie, on the grid the HUD reads (hud_state.h GameNotes); nothing off the screen.
void AddNote(ATTRIBUTES *root, const POINT &screen, storm::ui::hud::GameNotes &out)
{
    ATTRIBUTES *images = root->GetAttributeClass("images");
    constexpr int kGrid = storm::ui::hud::GameNotes::kGrid;
    std::array<int, 4> box{kGrid, kGrid, 0, 0};
    for (uint32_t i = 0; images && i < images->GetAttributesNum(); ++i)
    {
        RECT pos{};
        BIUtils::ReadRectFromAttr(images->GetAttributeClass(i), "pos", pos, pos);
        if (pos.right <= pos.left || pos.bottom <= pos.top)
            continue;
        const auto cell = [](float value, float size) { return std::clamp(value * kGrid / size, 0.0f, 1.0f * kGrid); };
        const float width = static_cast<float>(screen.x), height = static_cast<float>(screen.y);
        box[0] = std::min(box[0], static_cast<int>(std::floor(cell(static_cast<float>(pos.left), width))));
        box[1] = std::min(box[1], static_cast<int>(std::floor(cell(static_cast<float>(pos.top), height))));
        box[2] = std::max(box[2], static_cast<int>(std::ceil(cell(static_cast<float>(pos.right), width))));
        box[3] = std::max(box[3], static_cast<int>(std::ceil(cell(static_cast<float>(pos.bottom), height))));
    }
    if (box[0] < box[2] && box[1] < box[3])
        out.boxes.push_back(box);
}

// The text of a group that is a passing line of the game (Caribbean Legend's notifications): it counts down its
// `lifetime` and says one text. The touch interface shows it as a notice of its own, as it does a line of the log.
std::optional<PassingLine> PassingLineOf(ATTRIBUTES *root)
{
    ATTRIBUTES *texts = root->GetAttribute("lifetime") ? root->GetAttributeClass("texts") : nullptr;
    const char *text =
        texts && texts->GetAttributesNum() == 1 ? texts->GetAttributeClass(0u)->GetAttribute("text") : nullptr;
    if (!text)
        return std::nullopt;
    PassingLine line{.text = text};
    ATTRIBUTES *images = root->GetAttributeClass("images");
    for (uint32_t i = 0; images && i < images->GetAttributesNum(); ++i)
    {
        ATTRIBUTES *image = images->GetAttributeClass(i);
        const char *group = image->GetAttribute("group"), *picture = image->GetAttribute("picture");
        if (storm::bi::ElementImageSource(image->GetAttribute("texture"), group, picture) ==
            storm::bi::ImageSource::Picture)
            line.picture = std::string(group) + "/" + picture;
    }
    return line;
}

// The list of tasks a group writes (Caribbean Legend's tutorial). The touch interface shows it in the HUD in its place.
storm::ui::hud::GameTask TaskOf(ATTRIBUTES *root)
{
    std::vector<GameTaskLine> lines;
    ATTRIBUTES *texts = root->GetAttributeClass("texts");
    for (uint32_t i = 0; texts && i < texts->GetAttributesNum(); ++i)
    {
        ATTRIBUTES *text = texts->GetAttributeClass(i);
        const char *value = text->GetAttribute("text");
        GameTaskLine line{.text = value ? value : "", .color = text->GetAttributeAsDword("color", 0xFFFFFFFF)};
        int32_t x = 0;
        BIUtils::ReadPosFromAttr(text, "pos", x, line.y, 0, 0);
        const int32_t align = BIUtils::GetAlignmentFromAttr(text, "align", PR_ALIGN_LEFT);
        line.place = align == PR_ALIGN_CENTER  ? GameTaskLine::Place::Center
                     : align == PR_ALIGN_RIGHT ? GameTaskLine::Place::Right
                                               : GameTaskLine::Place::Left;
        lines.push_back(std::move(line));
    }
    storm::ui::hud::GameTask task = ReadGameTask(std::move(lines));
    // How far the running step is: the one image of the group that carries a share.
    ATTRIBUTES *images = root->GetAttributeClass("images");
    for (uint32_t i = 0; images && i < images->GetAttributesNum(); ++i)
        if (ATTRIBUTES *image = images->GetAttributeClass(i); image->GetAttribute("fraction"))
            task.percent =
                static_cast<int>(std::lround(std::clamp(image->GetAttributeAsFloat("fraction"), 0.0f, 1.0f) * 100.0f));
    return task;
}
#endif

} // namespace

DynamicInterfaceService *DynamicInterfaceService::instance_ = nullptr;

DynamicInterfaceService::~DynamicInterfaceService()
{
    if (instance_ == this)
    {
        instance_ = nullptr;
#ifdef STORM_TOUCH_UI
        storm::android::publishGameNotes({});
        storm::android::publishGameTask({});
#endif
    }
    groups_.clear();
}

bool DynamicInterfaceService::Init()
{
    if (instance_)
    {
        spdlog::error("DynamicInterfaceService: a second service is created");
        return false;
    }
    rs_ = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!rs_)
        throw std::runtime_error("Can`t create render service");
    fonts_ = std::make_unique<BIFonts>(rs_);
    const auto define = [](const char *name, auto &value) {
        const auto found = core.GetScriptIntegerDefine(name);
        if (!found)
            spdlog::error("DynamicInterfaceService: the scripts define no {}", name);
        value = static_cast<std::remove_reference_t<decltype(value)>>(found.value_or(-1));
        return found.has_value();
    };
    const bool ids = define("UI_GROUP_REGISTER", register_) & define("UI_GROUP_REFRESH", refresh_) &
                     define("UI_GROUP_REMOVE", remove_) & define("UI_GROUP_EXISTS", exists_);
    const bool hosts = define("UI_GROUP_LAND", host_bits_[0]) & define("UI_GROUP_SEA", host_bits_[1]) &
                       define("UI_GROUP_WM", host_bits_[2]) & define("UI_GROUP_LOG", host_bits_[3]);
    if (!ids || !hosts)
        return false;
    instance_ = this;
    return true;
}

uint64_t DynamicInterfaceService::ProcessMessage(MESSAGE &message)
{
    const int32_t code = message.Long();
    const std::string name = GroupName(message.String().c_str());
    if (code == register_)
    {
        ATTRIBUTES *root = message.AttributePointer();
        uint32_t hosts = static_cast<uint32_t>(message.Long());
        const int32_t mode = message.Long();
        if (name.empty())
        {
            spdlog::error("DynamicInterface: cannot register group with an empty name");
            return 0;
        }
        if (!root)
        {
            spdlog::error("DynamicInterface: cannot register group '{}' without an attribute root", name);
            return 0;
        }
        if (groups_.contains(name))
        {
            spdlog::error("DynamicInterface: group '{}' is already registered", name);
            return 0;
        }
        // The log host exists in every mode, so it is the one a group with no valid host is given.
        const uint32_t all = host_bits_[0] | host_bits_[1] | host_bits_[2] | host_bits_[3];
        if (hosts == 0 || (hosts & ~all) != 0 || ((hosts & host_bits_[3]) != 0 && hosts != host_bits_[3]))
        {
            spdlog::error("DynamicInterface: invalid targets {} for group '{}'; using Log", hosts, name);
            hosts = host_bits_[3];
        }
        if (mode != 0 && mode != 1)
        {
            spdlog::error("DynamicInterface: invalid update mode {} for group '{}'", mode, name);
            return 0;
        }
        Group &group = groups_[name];
        group.root = root;
        group.hosts = hosts;
        group.every_frame = mode == 1;
        group.images = std::make_unique<BIImageRender>(rs_);
        return 1;
    }
    const auto found = groups_.find(name);
    if (code == exists_)
        return found != groups_.end();
    if (code == refresh_)
    {
        if (found != groups_.end())
            found->second.refresh = true;
        return found != groups_.end();
    }
    if (code == remove_)
    {
        if (found != groups_.end())
            groups_.erase(found);
        return 1;
    }
    spdlog::error("DynamicInterfaceService: unknown message {}", code);
    return 0;
}

void DynamicInterfaceService::Draw(Host host, ATTRIBUTES *hostRoot, BIQuestTracker *tracker)
{
    if (instance_)
        instance_->DrawHost(instance_->host_bits_[static_cast<int>(host)], hostRoot, tracker);
}

#ifdef STORM_TOUCH_UI
// A list of tasks is a group the scripts register over every gameplay and rewrite on request; what goes over the
// whole screen (announcements, notifications) they register for the log.
bool DynamicInterfaceService::TaskList(const Group &group) const
{
    const uint32_t gameplays = host_bits_[0] | host_bits_[1] | host_bits_[2];
    return !group.implicit && !group.every_frame && (group.hosts & gameplays) == gameplays &&
           group.root->GetAttributeClass("texts");
}
#endif

void DynamicInterfaceService::CollectHostGroups(uint32_t host, ATTRIBUTES *hostRoot)
{
    std::set<std::string> present;
    ATTRIBUTES *dynamic = hostRoot ? hostRoot->GetAttributeClass("dynamic") : nullptr;
    for (uint32_t i = 0; dynamic && i < dynamic->GetAttributesNum(); ++i)
    {
        ATTRIBUTES *root = dynamic->GetAttributeClass(i);
        const std::string name = GroupName(root->GetThisName());
        present.insert(name);
        const auto found = groups_.find(name);
        if (found == groups_.end())
        {
            Group &group = groups_[name];
            group.root = root;
            group.hosts = host;
            group.every_frame = true;
            group.implicit = true;
            group.images = std::make_unique<BIImageRender>(rs_);
        }
        else if (found->second.implicit && found->second.hosts == host)
            found->second.root = root;
        else if (duplicates_.insert(name).second)
            spdlog::error("DynamicInterface: duplicate group '{}' in host {}", name, host);
    }
    std::erase_if(groups_, [&](const auto &entry) {
        return entry.second.implicit && entry.second.hosts == host && !present.contains(entry.first);
    });
}

void DynamicInterfaceService::DrawHost(uint32_t host, ATTRIBUTES *hostRoot, BIQuestTracker *tracker)
{
    CollectHostGroups(host, hostRoot);
    std::vector<std::pair<int32_t, Group *>> drawn;
    for (auto &[name, group] : groups_)
        if ((group.hosts & host) != 0 && !(tracker && storm::iEquals(name, "tutorial")))
            drawn.emplace_back(static_cast<int32_t>(group.root->GetAttributeAsDword("layer", 0)), &group);
    std::ranges::stable_sort(drawn, {}, &std::pair<int32_t, Group *>::first);
#ifdef STORM_TOUCH_UI
    storm::ui::hud::GameNotes notes;
    std::vector<PassingLine> lines;
    storm::ui::hud::GameTask task;
#endif
    for (auto &[layer, group] : drawn)
    {
        if (group->root->GetAttributeAsDword("visible", 1) == 0)
            continue;
#ifdef STORM_TOUCH_UI
        if (group->implicit && storm::android::legacyDrawRefused("host dynamic groups"))
            continue;
        if (auto line = group->implicit ? std::nullopt : PassingLineOf(group->root))
        {
            lines.push_back(std::move(*line));
            continue;
        }
        if (TaskList(*group))
        {
            if (group->refresh)
                group->task = TaskOf(group->root);
            group->refresh = false;
            task = group->task;
            continue;
        }
#endif
        if (group->every_frame || group->refresh)
            Build(*group);
#ifdef STORM_TOUCH_UI
        if (!group->implicit)
            AddNote(group->root, rs_->GetScreenSize(), notes);
#endif
        group->images->Render();
        for (const Text &text : group->texts)
            rs_->ExtPrint(text.font, text.color, 0, text.align, false, text.scale, 0, 0, text.x, text.y, "%s",
                          text.text.c_str());
        for (const BIRichText &text : group->rich_texts)
            text.Draw(*rs_, *fonts_);
    }
#ifdef STORM_TOUCH_UI
    if (tracker)
        task = tracker->Task(); // the game's plate would lie over the stick
    // The log host is drawn in every mode: the notes are its groups.
    if (host == host_bits_[static_cast<int>(Host::Log)])
    {
        storm::android::publishGameNotes(notes);
        for (const PassingLine &line : passing_.Update(std::move(lines)))
            storm::android::publishGameMessage(line.text, storm::android::gameMessageTarget(),
                                               {line.picture.empty() ? "" : "atlas:" + line.picture});
    }
    else
        storm::android::publishGameTask(task); // of the gameplay whose host is drawn
#else
    if (tracker)
        tracker->Draw();
#endif
}

void DynamicInterfaceService::Build(Group &group)
{
    group.refresh = false;
    group.images->ReleaseAllImages();
    group.texts.clear();
    group.rich_texts.clear();
    const auto each = [&](const char *kind, auto &&read) {
        if (ATTRIBUTES *list = group.root->GetAttributeClass(kind))
            for (uint32_t i = 0; i < list->GetAttributesNum(); ++i)
                if (ATTRIBUTES *element = list->GetAttributeClass(i))
                    read(element);
    };
    each("images", [&](ATTRIBUTES *element) { BIUtils::CreateImageElement(*group.images, element); });
    each("texts", [&](ATTRIBUTES *element) {
        Text text;
        const char *value = element->GetAttribute("text");
        text.text = value ? value : "";
        const char *font = element->GetAttribute("font");
        text.font = fonts_->Get(font ? font : "");
        if (text.text.empty() || text.font < 0)
            return;
        text.scale = element->GetAttributeAsFloat("scale", 1.0f);
        text.color = element->GetAttributeAsDword("color", 0xFFFFFFFF);
        BIUtils::ReadPosFromAttr(element, "pos", text.x, text.y, 0, 0);
        text.align = BIUtils::GetAlignmentFromAttr(element, "align", PR_ALIGN_LEFT);
        group.texts.push_back(std::move(text));
    });
    each("richtexts", [&](ATTRIBUTES *element) {
        BIRichText text;
        if (!text.Build(*rs_, *fonts_, element, element->GetAttribute("text")))
            return;
        text.AddIcons(*group.images);
        group.rich_texts.push_back(std::move(text));
    });
}
