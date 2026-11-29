#pragma once
#include <algorithm>
#include <cmath>

// The open-sea detail belongs to the graphics preset (the settings screen does not offer «Детализация моря»). The
// renderer writes the preset's value into the game's own option state, which the game's scripts already apply:
// InterfaceStates.SeaDetails (0..1, SetSeaSettings turns it into the open sea's grid step when a sea is made). The sync
// looks once a second and writes only what differs, so the game's options loader, a loaded save and a preset change
// all end at the preset's value. The grass takes its preset share from the game's own quality (location
// grass_quality.hpp).
namespace storm::render
{
struct SceneDetail
{
    float sea; // InterfaceStates.SeaDetails
};

// «Низкая» coarsens the open sea for weak phones; «Средняя» and «Высокая» keep the game's finest sea.
inline SceneDetail PresetSceneDetail(int preset)
{
    constexpr SceneDetail kDetail[3] = {{0.5f}, {1.0f}, {1.0f}};
    return kDetail[std::clamp(preset, 0, 2)];
}

inline bool SameSeaDetail(float a, float b)
{
    return std::fabs(a - b) < 1e-3f;
}
} // namespace storm::render
