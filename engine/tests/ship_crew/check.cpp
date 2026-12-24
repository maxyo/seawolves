// The crew on a ship's deck: the way over the deck's points, the gun of each gunner's place, and the gunner's clips
// fitted to the gun's time.
#include "deck_way.hpp"
#include "gun_crew.hpp"

#include <catch2/catch.hpp>

using Catch::Matchers::WithinAbs;

namespace
{

void Join(DeckSteps &steps, int a, int b, float length)
{
    steps[a].push_back({b, length});
    steps[b].push_back({a, length});
}

} // namespace

TEST_CASE("The way over the deck is the shortest one, of any number of points")
{
    DeckSteps steps(112);
    for (int i = 0; i + 1 < 111; ++i)
        Join(steps, i, i + 1, 1.0f);
    CHECK(FindDeckWay(steps, 0, 110).points.size() == 111);
    CHECK(FindDeckWay(steps, 5, 5).points == std::vector<int>{5});
    CHECK(FindDeckWay(steps, 0, 111).points.empty());

    Join(steps, 0, 2, 5.0f); // fewer points, a longer way
    CHECK(FindDeckWay(steps, 0, 3).points == std::vector<int>{0, 1, 2, 3});
    Join(steps, 0, 3, 2.5f);
    const auto way = FindDeckWay(steps, 0, 4);
    CHECK(way.points == std::vector<int>{0, 3, 4});
    CHECK_THAT(way.length, WithinAbs(3.5, 1e-5));
}

TEST_CASE("Each place gets the nearest gun of its side, and no gun two")
{
    using Side = ShipGun::Side;
    const ShipGuns guns{{Side::Left, {-3.0f, 2.6f, 0.0f}},
                        {Side::Left, {-3.0f, 2.6f, 4.0f}},
                        {Side::Right, {3.0f, 2.6f, 4.0f}},
                        {Side::Front, {1.0f, 3.6f, 15.0f}},
                        {Side::Front, {-1.0f, 3.6f, 15.0f}}};
    const std::vector<GunPlace> places{{Side::Left, {-2.0f, 2.0f, 3.5f}},
                                       {Side::Left, {-2.0f, 2.0f, 3.0f}},
                                       {Side::Right, {2.0f, 2.0f, 0.0f}},
                                       {Side::Front, {-0.8f, 3.0f, 13.0f}},
                                       {Side::Back, {0.0f, 3.0f, -15.0f}}};
    CHECK(MatchGunPlaces(places, guns) == std::vector<int>{1, 0, 2, 4, -1});
}

TEST_CASE("The gunner is in cover when his gun fires")
{
    for (int cover = 0; cover < kCoverClips; ++cover)
    {
        CHECK_FALSE(TimeToTakeCover(cover, 3.0f));
        REQUIRE(TimeToTakeCover(cover, 0.5f));
        const float moment = CoverClip(cover, 1e-6f).start; // no time left: he starts in the shot itself
        CHECK(moment > 0.6f);
        for (const float seconds : {0.1f, 0.3f, 0.5f, 0.75f})
        {
            const auto clip = CoverClip(cover, seconds);
            CHECK_THAT(clip.start + clip.speed * seconds, WithinAbs(moment, 1e-3));
            CHECK(clip.speed <= 1.8f);
            CHECK(clip.fade > 0.0f);
        }
    }
}

TEST_CASE("Loading clips end with the loading")
{
    CHECK_THAT(LoadClipSpeed(4.0f, 4.4f), WithinAbs(4.0 / 4.4, 1e-5));
    CHECK_THAT(LoadClipSpeed(4.0f, 21.0f), WithinAbs(20.0 / 21.0, 1e-5));
    CHECK(LoadClipSpeed(4.0f, 1.0f) == 1.3f);
    CHECK(LoadClipSpeed(4.0f, 0.0f) == 1.0f);
}
