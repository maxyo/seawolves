#include "press_repeat.hpp"

#include <catch2/catch.hpp>

using storm::xi::PressActs;

namespace
{
// A press held for `frames` calls: how often it acts on the node.
int Acts(bool oncePerPress, int action, int frames)
{
    int acts = 0;
    for (int frame = 0; frame < frames; frame++)
        acts += PressActs(oncePerPress, action, frame == 0);
    return acts;
}
} // namespace

TEST_CASE("press_repeat.a_held_press_changes_a_check_box_once")
{
    for (const int action : {ACTION_MOUSECLICK, ACTION_ACTIVATE, ACTION_LEFTSTEP, ACTION_RIGHTSTEP})
        CHECK(Acts(true, action, 8) == 1);
}

TEST_CASE("press_repeat.the_keys_go_on_past_it")
{
    CHECK(Acts(true, ACTION_UPSTEP, 8) == 8);
    CHECK(Acts(true, ACTION_DOWNSTEP, 8) == 8);
}

TEST_CASE("press_repeat.other_nodes_repeat_as_the_games_expect")
{
    CHECK(Acts(false, ACTION_MOUSECLICK, 8) == 8);
    CHECK(Acts(false, ACTION_RIGHTSTEP, 8) == 8);
}
