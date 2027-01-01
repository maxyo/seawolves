#pragma once

#include "storm_ui/hud_state.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

// The lines of a list of tasks as the game's scripts lay them out on the screen, read as a list. The scripts say
// nothing of which line is what; the layout does: the heading is a centred line above the others, a count stands at
// the right end of its step, and a finished step is written half transparent.
struct GameTaskLine
{
    enum class Place
    {
        Left,
        Center,
        Right
    };
    std::string text;
    int32_t y = 0;
    Place place = Place::Left;
    uint32_t color = 0xFFFFFFFF; // argb
};

inline storm::ui::hud::GameTask ReadGameTask(std::vector<GameTaskLine> lines)
{
    storm::ui::hud::GameTask task;
    std::erase_if(lines, [](const GameTaskLine &line) { return line.text.empty(); });
    std::ranges::stable_sort(lines, {}, &GameTaskLine::y);
    if (lines.size() > 1 && lines.front().place == GameTaskLine::Place::Center)
    {
        task.title = lines.front().text;
        lines.erase(lines.begin());
    }
    std::vector<int32_t> rows;
    for (const GameTaskLine &line : lines)
        if (line.place != GameTaskLine::Place::Right)
        {
            task.steps.push_back({line.text, "", (line.color >> 24) != 0xFF});
            rows.push_back(line.y);
        }
    // A count is written a little off its step's line (its letters are larger): it goes to the nearest one.
    for (const GameTaskLine &line : lines)
        if (line.place == GameTaskLine::Place::Right && !rows.empty())
        {
            const auto nearest = std::ranges::min_element(rows, {}, [&](int32_t y) { return std::abs(y - line.y); });
            task.steps[static_cast<size_t>(nearest - rows.begin())].count = line.text;
        }
    return task;
}

// A quest the player follows as a list of tasks: each line of its plain text is a step of its own (the HUD lays a
// step's words out without their line breaks).
inline storm::ui::hud::GameTask ReadTrackedQuest(std::string title, const std::string &text)
{
    storm::ui::hud::GameTask task;
    task.title = std::move(title);
    task.tracked = true;
    for (size_t at = 0; at <= text.size();)
    {
        const size_t end = std::min(text.find('\n', at), text.size());
        if (std::string line = text.substr(at, end - at); line.find_first_not_of(" \r\t") != std::string::npos)
            task.steps.push_back({std::move(line), "", false});
        at = end + 1;
    }
    return task;
}
