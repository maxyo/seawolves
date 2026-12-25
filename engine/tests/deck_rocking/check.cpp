// A deck location's ride on its sea (src/libs/location/src/deck_rocking): it takes the water's plane, slowly, within
// its limits, and without water it comes to rest.
#include "deck_rocking.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

using storm::location::DeckRocking;
using storm::math::transformPoint;

namespace
{
constexpr float kFrame = 1.0f / 60.0f;

template <class Water> void Run(DeckRocking &deck, float seconds, const Water &water)
{
    for (float t = 0.0f; t < seconds; t += kFrame)
        deck.Update(kFrame, water);
}
float Height(const DeckRocking &deck, float x, float z)
{
    return transformPoint(deck.Frame(), {x, 0.0f, z}).y;
}
} // namespace

TEST_CASE("the deck settles on the plane of the water under it")
{
    DeckRocking deck;
    const auto water = [](float x, float z) { return 0.3f + 0.04f * x - 0.02f * z; };
    Run(deck, 15.0f, water);
    for (const auto &[x, z] : {std::pair{0.0f, 0.0f}, {5.0f, 0.0f}, {-5.0f, 15.0f}, {0.0f, -15.0f}})
    {
        INFO(x << ", " << z);
        CHECK(Height(deck, x, z) == Approx(water(x, z)).margin(0.005));
    }
}

TEST_CASE("the deck follows slowly and does not swing past the water")
{
    DeckRocking deck;
    const auto water = [](float, float) { return 0.5f; };
    Run(deck, 0.25f, water);
    CHECK(Height(deck, 0.0f, 0.0f) > 0.0f);
    CHECK(Height(deck, 0.0f, 0.0f) < 0.05f);
    float highest = 0.0f;
    for (int i = 0; i < 600; i++)
    {
        deck.Update(kFrame, water);
        highest = std::max(highest, Height(deck, 0.0f, 0.0f));
    }
    CHECK(highest == Approx(0.5f).margin(0.002));
}

TEST_CASE("a storm's water moves the deck no further than its limits")
{
    DeckRocking deck;
    Run(deck, 20.0f, [](float x, float z) { return 3.0f + 0.5f * x + 0.5f * z; });
    const glm::mat4 frame = deck.Frame();
    CHECK(frame[3].y == Approx(0.6f).margin(0.002));
    CHECK(std::asin(frame[2].y) == Approx(0.05236f).margin(0.001)); // 3 degrees along
    CHECK(std::asin(frame[0].y) == Approx(0.08727f).margin(0.001)); // 5 degrees across
}

TEST_CASE("a paused game holds the deck, and without water it comes to rest")
{
    DeckRocking deck;
    Run(deck, 10.0f, [](float x, float) { return 0.4f + 0.03f * x; });
    const glm::mat4 held = deck.Frame();
    deck.Update(0.0f, [](float, float) { return -0.4f; });
    CHECK(deck.Frame() == held);
    for (int i = 0; i < 900; i++)
        deck.Update(kFrame, {});
    CHECK(Height(deck, 5.0f, 0.0f) == Approx(0.0f).margin(0.002));
}
