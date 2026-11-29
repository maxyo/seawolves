#pragma once

// The panel of the ship (or fort) the player's cannons are on, under the ship sign at ShipIcon.targetpaneltop
// (Caribbean Legend): the scripts' BI_GetTargetPanelData(character index) answers what the spyglass tells of it -
// type and name, hull and sails, crew, distance, speed, cannons and their charge, nation, the captain's portrait,
// name, skills, perk and readiness to surrender. The answer is asked again a quarter of a second after the last
// one or as soon as the target changes. Laid out on a 508-unit wide strip centred on the screen, scaled with the
// screen width and the flagship sign's size.

#include "bi_defines.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class ATTRIBUTES;

class BITargetPanel
{
  public:
    struct Style
    {
        int32_t sailorFont = -1; // the crew, captain and title lines (the name font when the scripts give none)
        uint32_t sailorColor = 0;
        float sailorScale = 1.f; // the flagship sign's crew text scale
        int32_t nameFont = -1;   // every other text
        uint32_t nameColor = 0;
        float nameScale = 1.f;
        float iconSize = 0.f; // the flagship sign's ship picture width: no panel without it
        float top = 0.f;      // ShipIcon.targetpaneltop, in pixels
    };

    BITargetPanel(VRenderer *rs, const Style &style);
    ~BITargetPanel();
    BITargetPanel(const BITargetPanel &) = delete;
    BITargetPanel &operator=(const BITargetPanel &) = delete;

    void Draw();

  private:
    int32_t Texture(const std::string &name);
    void Quad(int32_t texture, const FRECT &uv, float x, float y, float w, float h, uint32_t color) const;
    void Icon(int32_t texture, const FRECT &uv, float x, float y, float w, float h, uint32_t color) const;
    void Text(const std::string &text, float x, float y, float maxWidth, float height, uint32_t color, int align,
              bool fit) const;
    void Lines(const std::vector<std::string> &lines, float x, float width, int align) const;
    void Bar(float x, float value, float max, float step) const;
    void Stat(int column, const FRECT &uv, const std::string &text, bool known, float shift) const;
    std::string FitLine(std::string text, float width) const;
    std::vector<std::string> WrapLines(const std::string &text, float width) const;

    VRenderer *rs_;
    Style style_;
    std::map<std::string, int32_t> textures_;

    ATTRIBUTES *data_ = nullptr; // the scripts' last answer
    int32_t index_ = -1;         // the character it is about
    float refresh_ = 0.f;        // seconds until it is asked again

    // this frame's layout
    float x0_ = 0.f, y0_ = 0.f, scale_ = 1.f, zoom_ = 1.f;
    float nameHeight_ = 1.f; // the name font's character height
    int32_t lineFont_ = -1;
    float lineScale_ = 1.f, lineHeight_ = 1.f;
    float rowTop_ = 0.f; // the stats row under the title and captain lines
    float barTop_ = 0.f; // the hull and sail bars
    float statTextHeight_ = 0.f;
    int32_t charState_ = -1, equip_ = -1;
};
