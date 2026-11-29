// The preset's sea detail (src/libs/renderer/src/scene_detail.hpp).
#include "scene_detail.hpp"

#include <cstdlib>

#include <catch2/catch.hpp>

TEST_CASE("scene_detail")
{
    using namespace storm::render;
    for (int preset = -1; preset <= 3; ++preset)
        CHECK((PresetSceneDetail(preset).sea >= 0.0f && PresetSceneDetail(preset).sea <= 1.0f)); // the game's 0..1
    CHECK(SameSeaDetail(PresetSceneDetail(2).sea, 1.0f));                     // Высокая keeps the game's finest sea
    CHECK(SameSeaDetail(PresetSceneDetail(1).sea, 1.0f));                     // Средняя keeps the game's finest sea
    CHECK(PresetSceneDetail(0).sea < PresetSceneDetail(1).sea);               // Низкая is lighter than Средняя
    CHECK(SameSeaDetail(PresetSceneDetail(7).sea, PresetSceneDetail(2).sea)); // out-of-range presets clamp
    CHECK((SameSeaDetail(0.5f, 0.5004f) && !SameSeaDetail(0.5f, 0.51f))); // sea detail compares with a small tolerance
}
