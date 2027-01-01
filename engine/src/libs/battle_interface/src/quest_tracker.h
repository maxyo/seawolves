#pragma once

// The quest tracker a battle interface shows over its HUD when the scripts send BI_MSG_SET_QUEST_TRACKER with their
// tracker tree (Caribbean Legend's QuestTracker.CTA): a frame, a title bar with an icon and a line (image elements),
// the tracked quest's title and its call to action (rich text elements) from the quest book texts. Positions in the
// tree are relative to the host's offset; the frame grows or shrinks with the call to action.

#include "bi_rich_text.h"
#ifdef STORM_TOUCH_UI
#include "storm_ui/hud_state.h"
#endif

#include <array>
#include <string>

class ATTRIBUTES;
class IBIImage;

class BIQuestTracker
{
  public:
    // Reads the layout of `tree`.
    BIQuestTracker(VRenderer *rs, ATTRIBUTES *tree);

    // Whether the scripts track a quest in `tree`.
    static bool Tracks(ATTRIBUTES *tree);

    // Follows the quest the tree names (quest_id, unique_id, text_id, user_data) at the host's offset; false when
    // there is nothing to show.
    bool Update(ATTRIBUTES *tree, POINT offset);
    void Draw();
#ifdef STORM_TOUCH_UI
    // The tracked quest as a list of one task, which the HUD shows in its place instead of the plate.
    storm::ui::hud::GameTask Task() const;
#endif

  private:
    void Layout(ATTRIBUTES *tree);

    VRenderer *rs_;
    BIFonts fonts_;
    BIImageRender images_; // frame, title bar, icon, line
    BIImageRender icons_;  // the texts' [icon] pictures
    struct Element
    {
        IBIImage *image = nullptr;
        RECT pos{};
    };
    Element frame_, title_bar_, title_icon_, title_line_;
    BIRichText title_, cta_;
    std::string title_text_, cta_text_;

    POINT offset_{};
    std::array<std::string, 4> ids_; // quest_id, unique_id, text_id, user_data the texts were built for
    bool built_ = false;
};
