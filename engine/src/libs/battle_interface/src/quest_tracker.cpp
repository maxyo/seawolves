#include "quest_tracker.h"

#include "bi_utils.h"
#ifdef STORM_TOUCH_UI
#include "game_task.hpp"
#endif
#include "image/image_defines.h"
#include "../../xinterface/src/xinterface.h"

#include <spdlog/spdlog.h>

namespace
{
std::string Attribute(ATTRIBUTES *tree, const char *name)
{
    const char *value = tree->GetAttribute(name);
    return value ? value : "";
}
} // namespace

BIQuestTracker::BIQuestTracker(VRenderer *rs, ATTRIBUTES *tree) : rs_(rs), fonts_(rs), images_(rs), icons_(rs)
{
    const auto read = [&](const char *name, Element &element) {
        if (ATTRIBUTES *a = tree->GetAttributeClass(name))
        {
            element.image = BIUtils::CreateImageElement(images_, a);
            BIUtils::ReadRectFromAttr(a, "pos", element.pos, element.pos);
        }
    };
    read("frame", frame_);
    read("titleBg", title_bar_);
    read("titleIcon", title_icon_);
    read("titleLine", title_line_);
}

bool BIQuestTracker::Tracks(ATTRIBUTES *tree)
{
    return tree && !Attribute(tree, "quest_id").empty();
}

bool BIQuestTracker::Update(ATTRIBUTES *tree, POINT offset)
{
    if (!tree)
        return false;
    const std::array<std::string, 4> ids{Attribute(tree, "quest_id"), Attribute(tree, "unique_id"),
                                         Attribute(tree, "text_id"), Attribute(tree, "user_data")};
    const bool moved = offset.x != offset_.x || offset.y != offset_.y;
    offset_ = offset;
    if (built_ && ids == ids_)
    {
        if (moved)
            Layout(tree);
        return true;
    }
    ids_ = ids;
    built_ = false;
    if (ids[0].empty())
        return false;
    storm::QuestFileReader *reader = XINTERFACE::pThis ? XINTERFACE::GetQuestFileReader() : nullptr;
    if (!reader)
    {
        spdlog::error("quest tracker: no quest book texts (the interface is not created)");
        return false;
    }
    reader->GetQuestTitle(ids[0], ids[1], title_text_);
    cta_text_ = ids[2].empty() ? std::string() : reader->GetRecordText(ids[0], ids[2], ids[3]);
    if (cta_text_.c_str()[0] == 0)
    {
        if (!ids[2].empty())
            spdlog::warn("quest tracker: no quest book text {}.{}", ids[0], ids[2]);
        // As the game's own engine shows a tracked quest without a call to action.
        cta_text_ = "Coming soon...";
    }
    built_ = true;
    Layout(tree);
    return true;
}

void BIQuestTracker::Layout(ATTRIBUTES *tree)
{
    const auto place = [&](const Element &element, int32_t bottom) {
        if (element.image)
            element.image->SetPosition(element.pos.left + offset_.x, element.pos.top + offset_.y,
                                       element.pos.right + offset_.x, bottom + offset_.y);
    };
    icons_.ReleaseAllImages();
    title_ = {};
    cta_ = {};
    if (ATTRIBUTES *title = tree->GetAttributeClass("title");
        title && title_.Build(*rs_, fonts_, title, title_text_.c_str(), offset_))
        title_.AddIcons(icons_);
    int32_t frame_bottom = frame_.pos.bottom;
    if (ATTRIBUTES *cta = tree->GetAttributeClass("cta");
        cta && cta_.Build(*rs_, fonts_, cta, cta_text_.c_str(), offset_))
    {
        cta_.AddIcons(icons_);
        // The frame takes the height the call to action needs instead of its rectangle's.
        frame_bottom += static_cast<int32_t>(cta_.Height()) - (cta_.Pos().bottom - cta_.Pos().top);
    }
    place(frame_, frame_bottom);
    place(title_bar_, title_bar_.pos.bottom);
    place(title_icon_, title_icon_.pos.bottom);
    place(title_line_, title_line_.pos.bottom);
}

void BIQuestTracker::Draw()
{
    images_.Render();
    icons_.Render();
    title_.Draw(*rs_, fonts_);
    cta_.Draw(*rs_, fonts_);
}

#ifdef STORM_TOUCH_UI
storm::ui::hud::GameTask BIQuestTracker::Task() const
{
    // The unknown tags are reported by the plate's own layout.
    const auto plain = [](const std::string &text) {
        return storm::xi::RichPlainText(storm::xi::ParseRichText(text, [](std::string_view) {}));
    };
    return ReadTrackedQuest(plain(title_text_), plain(cta_text_));
}
#endif
