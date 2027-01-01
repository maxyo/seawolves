#pragma once

// DynamicInterfaceService: the interface groups a game's scripts describe in attribute trees and register by name
// (UI_GROUP_REGISTER "sall": name, root, hosts, update mode). The message ids and host bits are the game's own
// #defines. A group is drawn by the battle interfaces it names as hosts (land, sea, world map, and the log, which
// exists in every mode), each in its own realize: its images, then its texts, then its rich texts. Every child of
// a host's own `dynamic` attribute is a group of that host too, without registration (Caribbean Legend: the ship's
// name, the cannons' state, the control hints); the scripts rewrite those without asking for a refresh, so they
// are read every frame.

#include "entity.h"
#include "bi_rich_text.h"
#include "passing_lines.hpp"
#ifdef STORM_TOUCH_UI
#include "storm_ui/hud_state.h"
#endif

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class ATTRIBUTES;
class BIQuestTracker;

class DynamicInterfaceService : public Entity
{
  public:
    enum class Host
    {
        Land,
        Sea,
        WorldMap,
        Log
    };

    ~DynamicInterfaceService() override;
    bool Init() override;
    uint64_t ProcessMessage(MESSAGE &message) override;
    void ProcessStage(Stage, uint32_t) override
    {
    }

    // Draws the groups of `host` (its own attributes `hostRoot`), in the order of their `layer`. A quest `tracker`
    // the host shows takes the place of the scripts' "tutorial" group.
    static void Draw(Host host, ATTRIBUTES *hostRoot, BIQuestTracker *tracker = nullptr);

  private:
    struct Text
    {
        std::string text;
        int32_t font = -1;
        float scale = 1.0f;
        uint32_t color = 0xFFFFFFFF;
        int32_t x = 0, y = 0;
        int32_t align = 0;
    };
    struct Group
    {
        ATTRIBUTES *root = nullptr;
        uint32_t hosts = 0;
        bool every_frame = false;
        bool refresh = true;   // read the tree before the next draw
        bool implicit = false; // a child of the host's `dynamic` attribute
        std::unique_ptr<BIImageRender> images;
        std::vector<Text> texts;
        std::vector<BIRichText> rich_texts;
#ifdef STORM_TOUCH_UI
        storm::ui::hud::GameTask task; // what the HUD shows of a TaskList in its place
#endif
    };

    void DrawHost(uint32_t host, ATTRIBUTES *hostRoot, BIQuestTracker *tracker);
    void CollectHostGroups(uint32_t host, ATTRIBUTES *hostRoot);
    void Build(Group &group);
#ifdef STORM_TOUCH_UI
    bool TaskList(const Group &group) const;
#endif

    static DynamicInterfaceService *instance_;
    VRenderer *rs_ = nullptr;
    int32_t register_ = 0, refresh_ = 0, remove_ = 0, exists_ = 0;
    uint32_t host_bits_[4]{};
    std::map<std::string, Group> groups_;
    std::set<std::string> duplicates_; // reported once
    std::unique_ptr<BIFonts> fonts_;
    PassingLines passing_; // the log host's (touch interface)
};
