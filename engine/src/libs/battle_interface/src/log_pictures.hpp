// The log's pictured notifications, time-speed sign and level-up banner, laid out by a game's ILogAndActions
// attributes (PicInfo, PicInfoBack, PicInfoIcon, timespeedtext, timespeedicon, levelupback, levelupstring,
// leveluprank) and fed by LOG_ADD_PIC, LOG_REFRESH_PIC, LOG_TIME_SPEED and LOG_LEVEL_UP. A game whose log sets none
// of them sends none of the messages, and draws nothing here.
#pragma once

#include "bi_defines.h"

#include <array>
#include <cstdint>
#include <list>
#include <string>

class ATTRIBUTES;
class VRenderer;

class LogPictures
{
  public:
    // LOG_AND_ACTIONS_INIT: the time-speed sign and the level-up banner, then the notifications' layout.
    void Configure(VRenderer *rs, ATTRIBUTES *log);
    // LOG_REFRESH_PIC: the notifications' layout again (the scripts re-make it when the HUD changes).
    void Refresh(ATTRIBUTES *log);
    void AddPicture(const std::string &text, int32_t icon);
    void SetTimeSpeed(const std::string &text, bool shown);
    void LevelUp(const std::string &text, const std::string &rank);
    void Execute(uint32_t delta_time);
    void Draw();
    void Release();

  private:
    struct Text
    {
        int32_t x = 0, y = 0, font = -1;
        float scale = 1.f;
        uint32_t color = 0xffffff;
    };
    // Drawn texture x 2 x colour, as the game's grey (128) colours of these quads mean the texture as it is.
    struct Quad
    {
        int32_t texture = -1;
        BI_COLOR_VERTEX v[4]{};
        void Place(float left, float top, float right, float bottom);
        void Draw(VRenderer *rs, uint32_t color);
    };
    struct Line
    {
        std::string text;
        float offset;
        float alpha;
    };
    // A notification takes one of three rows: its back and its icon fade with it.
    struct Row
    {
        float alpha = 0.f;
        Quad back, icon;
    };

    void ReleaseTextures();
    Text ReadText(ATTRIBUTES *a, const char *left_key, int32_t left_default) const;
    int32_t ReadTexture(ATTRIBUTES *a, const char *key) const;

    VRenderer *rs_ = nullptr;

    // notifications
    int32_t width_ = 200, height_ = 128, left_ = -1, right_ = -1, up_ = 0, font_ = -1, offset_ = 24;
    float fontScale_ = 1.f, blendSpeed_ = 0.02f;
    uint32_t color_ = 0xffffff, minColor_ = 0;
    std::list<Line> lines_;
    std::array<Row, 3> rows_;
    int32_t used_ = 0; // rows taken since the list was last empty
    int32_t backTexture_ = -1, iconTexture_ = -1, horzQ_ = 1, vertQ_ = 1;
    int32_t backWidth_ = 64, backHeight_ = 64, backRight_ = 0, backTop_ = 0;
    int32_t iconWidth_ = 64, iconHeight_ = 64, iconLeft_ = 0, iconTop_ = 0;

    // time speed
    bool timeShown_ = false;
    std::string timeText_;
    Text timeTextInfo_;
    Quad timeIcon_;
    uint32_t timeIconColor_ = 0xffffff;

    // level up
    float levelAlpha_ = 0.f, levelSpeed_ = 0.05f;
    std::string levelText_, levelRank_;
    Text levelTextInfo_, levelRankInfo_;
    Quad levelBack_;
    uint32_t levelBackColor_ = 0xffffff;
};
