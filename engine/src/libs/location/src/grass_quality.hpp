// The graphics preset's share of the grass (Grass::Execute, Grass::Realize), without engine dependencies so that
// tests/grass_quality checks it. The game's own grass quality (its scripts' iGrassQuality through
// GOpt_GetGrassQuality: 0 full, 1 middle, 2 low, 3 off) is where every preset starts, because the games differ:
// Корсары: Каждому своё starts at full, Caribbean Legend at middle (the maps' middle holds about a fifth of full's
// blades, low half of middle's).
#pragma once

#include <algorithm>
#include <cstdint>

namespace grass_quality
{

struct Preset
{
    float distance; // the share of the game's visible and LOD distances
    int32_t fewer;  // quality steps below the game's own
};

// Низкая, Средняя, Высокая: Высокая keeps the game's own grass
constexpr Preset kPresets[3] = {{0.6f, 1}, {0.8f, 0}, {1.0f, 0}};

inline const Preset &ForPreset(int32_t preset)
{
    return kPresets[std::clamp(preset, 0, 2)];
}

// The quality drawn: the game's, fewer blades by the preset's steps, never past low (off stays the game's choice)
inline int32_t Drawn(int32_t game, int32_t preset)
{
    game = std::clamp(game, 0, 3);
    return game == 3 ? 3 : std::min(game + ForPreset(preset).fewer, 2);
}

} // namespace grass_quality
