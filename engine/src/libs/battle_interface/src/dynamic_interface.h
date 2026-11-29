#pragma once

// DynamicInterfaceService: the interface groups a game's scripts describe in attribute trees and register by name
// (UI_GROUP_REGISTER "sall": name, root, hosts, update mode). The message ids and host bits are the game's own
// #defines. A group is drawn by the battle interfaces it names as hosts (land, sea, world map, and the log, which
// exists in every mode), each in its own realize: its images, then its texts, then its rich texts.

#include "entity.h"
#include "image/img_render.h"
#include "../../xinterface/src/rich_text.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class ATTRIBUTES;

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

    // Draws the groups of `host`, in the order of their `layer`; `except` names a group the host draws not.
    static void Draw(Host host, const char *except = nullptr);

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
    struct RichText
    {
        std::vector<storm::xi::RichItem> items;
        std::vector<storm::xi::RichLine> lines;
        std::string font;
        float scale = 1.0f;
        uint32_t color = 0xFFFFFFFF;
        RECT pos{};
        int32_t align = 0;
        int32_t valign = 0; // top, center, bottom
    };
    struct Group
    {
        ATTRIBUTES *root = nullptr;
        uint32_t hosts = 0;
        bool every_frame = false;
        bool refresh = true; // read the tree before the next draw
        std::unique_ptr<BIImageRender> images;
        std::vector<Text> texts;
        std::vector<RichText> rich_texts;
    };

    void DrawHost(uint32_t host, const char *except);
    void Build(Group &group);
    void BuildRichText(RichText &out, ATTRIBUTES *element);
    void DrawRichText(const RichText &text) const;
    int32_t Font(const std::string &name);

    static DynamicInterfaceService *instance_;
    VRenderer *rs_ = nullptr;
    int32_t register_ = 0, refresh_ = 0, remove_ = 0, exists_ = 0;
    uint32_t host_bits_[4]{};
    std::map<std::string, Group> groups_;
    std::map<std::string, int32_t> fonts_;
    std::set<std::string> reported_;
};
