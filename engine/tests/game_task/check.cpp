#include "game_task.hpp"

#include <catch2/catch.hpp>

using Place = GameTaskLine::Place;
using Step = storm::ui::hud::GameTask::Step;

TEST_CASE("a list of tasks is read from where its lines stand")
{
    // a count is written a little off its step's line and in its own colour; a finished step is half transparent
    const auto task = ReadGameTask({{"first", 60, Place::Left, 0xC8C8C8C8},
                                    {"heading", 6, Place::Center, 0xFFF0AF5F},
                                    {"second", 95, Place::Left, 0xFFFFFFFF},
                                    {"3/3", 56, Place::Right, 0xFF80DC80},
                                    {"0/1", 91, Place::Right, 0xFFFFFFFF},
                                    {"", 130, Place::Left, 0xFFFFFFFF}});
    CHECK(task.title == "heading");
    CHECK(task.steps == std::vector<Step>{{"first", "3/3", true}, {"second", "0/1", false}});
    CHECK(task.percent == -1);
}

TEST_CASE("a centred step under a centred heading is a step, one line alone is no heading")
{
    const auto task = ReadGameTask({{"heading", 6, Place::Center}, {"turn", 60, Place::Center}});
    CHECK(task.title == "heading");
    CHECK(task.steps == std::vector<Step>{{"turn", "", false}});
    CHECK(ReadGameTask({{"alone", 6, Place::Center}}).steps == std::vector<Step>{{"alone", "", false}});
    CHECK(ReadGameTask({}).steps.empty());
}

TEST_CASE("each line of a tracked quest is a step")
{
    const auto task = ReadTrackedQuest("quest", "see the harbour master.\nor\n\nsee the usurer.\n");
    CHECK(task.title == "quest");
    CHECK(task.steps ==
          std::vector<Step>{{"see the harbour master.", "", false}, {"or", "", false}, {"see the usurer.", "", false}});
    CHECK(task.tracked);
    CHECK(ReadTrackedQuest("quest", "one").steps == std::vector<Step>{{"one", "", false}});
}
