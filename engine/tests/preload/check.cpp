// The list behind the preloading (core/src/preload_list.hpp): what it learns from the visits, what it chooses for a
// place, and how it is kept.
#include "preload_list.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <string>

using namespace storm::preload;

namespace
{
constexpr uint64_t kMB = 1 << 20;

// The place used it, and it had to be read.
void Play(List &list, const char *name, uint64_t bytes, Kind kind = Kind::Sound)
{
    list.Used(kind, name);
    list.Read(kind, name, {bytes, 5});
}

std::string Names(const Plan &plan)
{
    std::string names;
    for (const Item &item : plan.items)
        names += (names.empty() ? "" : " ") + item.name;
    return names;
}
} // namespace

TEST_CASE("what a place read in the middle of play is chosen for it, its kind and every place by turns")
{
    List list;
    list.Begin("land/tavern/Tortuga");
    Play(list, "mug", kMB);
    CHECK(list.Choose({}, 10 * kMB).items.empty() == false);

    list.Begin("land/tavern/Havana"); // the same kind of place
    CHECK(Names(list.Choose({}, 10 * kMB)) == "mug");
    list.Begin("sea"); // nothing in common but being a place
    Play(list, "cannon", kMB);
    list.Begin("land/town/Havana");
    // One of four visits used each: both are candidates, the one this kind of place used first.
    CHECK(Names(list.Choose({}, 10 * kMB)) == "mug cannon");
    list.Begin("sea");
    CHECK(Names(list.Choose({}, 10 * kMB)) == "cannon mug");
}

TEST_CASE("what was not read while the game was played is not learnt")
{
    List list;
    list.Begin("sea");
    list.Used(Kind::Sound, "loaded with the place");
    list.Read(Kind::Sound, "a line of speech", {kMB, 5});
    list.Used(Kind::Effect, "read at once");
    list.Read(Kind::Effect, "read at once", {kMB, 0.5f});
    CHECK(list.Choose({}, 10 * kMB).items.empty());
}

TEST_CASE("the budget holds the often used and the small first, and counts what it leaves out")
{
    List list;
    for (int visit = 0; visit < 4; ++visit)
    {
        list.Begin("sea");
        Play(list, "small", kMB);
        Play(list, "large", 3 * kMB);
        if (visit == 0)
            Play(list, "rare", kMB);
    }
    list.Begin("sea");
    const Plan plan = list.Choose({}, 2 * kMB);
    CHECK(Names(plan) == "small rare");
    CHECK(plan.bytes == 2 * kMB);
    CHECK(plan.left_out == 1);
    CHECK(plan.left_out_bytes == 3 * kMB);
    CHECK(Names(list.Choose({}, 4 * kMB)) == "small large");
}

TEST_CASE("what holds a frame and what is slow to read come before the rest of its size")
{
    List list;
    list.Begin("sea");
    Play(list, "sound", kMB);
    Play(list, "effect", kMB, Kind::Effect);
    list.Used(Kind::Effect, "slow effect");
    list.Read(Kind::Effect, "slow effect", {kMB, 20});
    CHECK(Names(list.Choose({}, 10 * kMB)) == "slow effect effect sound");
}

TEST_CASE("a resource counts once a visit, however often it plays")
{
    List list;
    list.Begin("sea");
    Play(list, "often", kMB);
    for (int i = 0; i < 20; ++i)
        list.Used(Kind::Sound, "often");
    list.Begin("sea");
    list.Begin("sea");
    Play(list, "twice", kMB);
    list.Begin("sea");
    Play(list, "twice", kMB);
    list.Begin("sea");
    CHECK(Names(list.Choose({}, 10 * kMB)) == "twice often");
}

TEST_CASE("the profile's rules serve a game without a list, and the visits outweigh them")
{
    List list;
    const std::vector<Item> given = {{Kind::Sound, "never heard", {kMB, 5}}, {Kind::Sound, "shot", {kMB, 5}}};
    list.Begin("sea");
    CHECK(Names(list.Choose(given, 10 * kMB)) == "never heard shot");
    for (int visit = 0; visit < 3; ++visit)
    {
        Play(list, "mast", kMB);
        Play(list, "shot", kMB);
        list.Begin("sea");
    }
    CHECK(Names(list.Choose(given, 2 * kMB)) == "shot mast");
}

TEST_CASE("what is not used any more goes from the list")
{
    List list;
    list.Begin("sea");
    Play(list, "once", kMB);
    for (int visit = 0; visit < 40; ++visit)
        list.Begin("sea");
    CHECK(list.Choose({}, 10 * kMB).items.empty());
    Play(list, "gone from the game", kMB);
    list.Forget(Kind::Sound, "gone from the game");
    CHECK(list.Choose({}, 10 * kMB).items.empty());
}

TEST_CASE("the list is kept and read back; a damaged one or another game's is refused whole")
{
    List list;
    list.Begin("land/town/Havana");
    Play(list, "step", 1000);
    Play(list, "shot", 2000, Kind::Effect);
    CHECK(list.TakeChanged());
    CHECK_FALSE(list.TakeChanged());

    List read;
    REQUIRE(read.Parse(list.Json("legacy"), "legacy"));
    CHECK(read.Json("legacy") == list.Json("legacy"));
    read.Begin("land/town/Havana");
    CHECK(read.Choose({}, kMB).bytes == 3000);

    std::string cut = list.Json("legacy");
    cut.resize(cut.size() / 2);
    CHECK_FALSE(read.Parse(cut, "legacy"));
    read.Begin("land/town/Havana");
    CHECK(read.Choose({}, kMB).items.empty());
    CHECK_FALSE(read.Parse(R"({"version": 99, "visits": {}, "items": []})", "legacy"));
    CHECK_FALSE(read.Parse(list.Json("caribbean_legend"), "legacy"));
    CHECK_FALSE(read.Parse("", "legacy"));
    CHECK_FALSE(
        read.Parse(R"({"version": 1, "game": "legacy", "visits": {"sea": "x"}, "items": [{"kind": 7}]})", "legacy"));
}
