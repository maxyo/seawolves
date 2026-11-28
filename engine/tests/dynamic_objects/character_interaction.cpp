// The interaction sessions and the height lock of a character, and the free spot search (location/src/
// character_interaction.cpp): what the seat scripts rely on when they sit a character down and stand it up.
#include "character_interaction.hpp"

#include <catch2/catch.hpp>

#include <cmath>

using storm::location::InteractionState;

TEST_CASE("one interaction session at a time, ended only by its own token")
{
    InteractionState state;
    const uint32_t token = state.Begin();
    REQUIRE(token != 0);
    CHECK(state.SessionActive());
    CHECK(state.Begin() == 0); // a second seat cannot take the character
    CHECK(!state.Transition(token + 1, true));
    CHECK(state.Transition(token, true));
    CHECK(state.TransitionLocked());
    CHECK(!state.End(0));
    CHECK(!state.End(token + 1));
    CHECK(state.SessionActive());
    CHECK(state.End(token));
    CHECK(!state.SessionActive());
    CHECK(!state.TransitionLocked()); // the lock goes with its session
    const uint32_t next = state.Begin();
    CHECK(next != 0);
    CHECK(next != token); // the old token no longer ends the new session
    CHECK(!state.End(token));
}

TEST_CASE("a height lock is released by its token or by 0, a newer lock outlives the older token")
{
    InteractionState state;
    CHECK(state.LockHeight(NAN) == 0);
    CHECK(!state.HeldHeight());
    const uint32_t first = state.LockHeight(1.5f);
    REQUIRE(first != 0);
    CHECK(state.HeldHeight() == 1.5f);
    const uint32_t second = state.LockHeight(2.0f);
    state.UnlockHeight(first); // the seat's old lock: the new one stays
    CHECK(state.HeldHeight() == 2.0f);
    state.UnlockHeight(second);
    CHECK(!state.HeldHeight());
    state.LockHeight(3.0f);
    state.UnlockHeight(0);
    CHECK(!state.HeldHeight());
}

TEST_CASE("a free spot: the centre first, then rings outwards starting towards the character")
{
    using storm::location::FindFreePositionNear;
    const glm::vec3 center(10.0f, 0.0f, 10.0f);
    const glm::vec3 character(10.0f, 0.0f, 20.0f); // to the north (+z)
    CHECK(FindFreePositionNear(center, 1.5f, character, [](glm::vec3 &) { return true; }) == center);
    // Only spots at least 0.4 from the centre are free: the first ring, its first sample towards the character.
    const auto spot =
        FindFreePositionNear(center, 1.5f, character, [&](glm::vec3 &p) { return glm::length(p - center) > 0.4f; });
    REQUIRE(spot);
    CHECK(std::fabs(glm::length(*spot - center) - 0.5f) < 1e-4f);
    CHECK(std::fabs(spot->x - center.x) < 1e-4f);
    CHECK(spot->z > center.z);
    CHECK(!FindFreePositionNear(center, 1.5f, character, [](glm::vec3 &) { return false; }));
    CHECK(!FindFreePositionNear(center, 3.5f, character, [](glm::vec3 &) { return true; }));
}

TEST_CASE("a timed position blend follows a smoothstep, turns the short way and ends at its target")
{
    using storm::location::BlendPose;
    using storm::location::BlendState;
    storm::location::PositionBlend blend;
    CHECK(blend.Start({}, {}, 0.0f) == 0);
    const BlendPose from{{0.0f, 0.0f, 0.0f}, 3.0f};
    const BlendPose to{{2.0f, 1.0f, 0.0f}, -3.0f}; // 6 radians apart one way, 0.28 the other
    const uint32_t id = blend.Start(from, to, 2.0f);
    REQUIRE(id != 0);
    CHECK(blend.State(id) == BlendState::running);
    const BlendPose quarter = blend.Advance(0.5f); // t = 0.25: s = 0.15625
    CHECK(std::fabs(quarter.position.x - 2.0f * 0.15625f) < 1e-5f);
    CHECK(std::fabs(quarter.position.y - 0.15625f) < 1e-5f);
    CHECK(quarter.yaw > 3.0f); // through pi, not back through 0
    const BlendPose end = blend.Advance(5.0f);
    CHECK(end.position == to.position);
    CHECK(end.yaw == to.yaw);
    CHECK(blend.State(id) == BlendState::completed);
    CHECK(!blend.Running());
    const uint32_t next = blend.Start(from, to, 1.0f);
    CHECK(next == id + 1);
    CHECK(blend.State(id) == BlendState::superseded);
    CHECK(blend.State(0) == BlendState::unknown);
    blend.Cancel(id); // an older id cancels nothing
    CHECK(blend.State(next) == BlendState::running);
    blend.Cancel(0);
    CHECK(blend.State(next) == BlendState::cancelled);
}

TEST_CASE("an aligned blend moves only inside its window of the clip and ends with the clip")
{
    using storm::location::BlendPose;
    using storm::location::BlendState;
    storm::location::PositionBlend blend;
    const BlendPose from{{0.0f, 0.0f, 0.0f}, 0.0f};
    const BlendPose to{{1.0f, 0.0f, 0.0f}, 0.0f};
    CHECK(blend.StartAligned(from, to, 0.5f, 0.5f) == 0);
    CHECK(blend.StartAligned(from, to, 0.2f, 1.5f) == 0);
    const uint32_t id = blend.StartAligned(from, to, 0.2f, 0.6f);
    REQUIRE(id != 0);
    CHECK(blend.AlignTo(0.1f).position.x == 0.0f);
    CHECK(std::fabs(blend.AlignTo(0.4f).position.x - 0.5f) < 1e-5f);
    CHECK(blend.AlignTo(0.8f).position.x == 1.0f);
    CHECK(blend.State(id) == BlendState::running); // the clip is still playing
    blend.AlignTo(1.0f);
    CHECK(blend.State(id) == BlendState::completed);
}

TEST_CASE("the next action's blend is taken once")
{
    InteractionState state;
    CHECK(!state.SetNextActionBlend(-0.1f, false));
    CHECK(!state.TakeNextActionBlend());
    REQUIRE(state.SetNextActionBlend(0.3f, true));
    const auto next = state.TakeNextActionBlend();
    REQUIRE(next);
    CHECK(next->seconds == 0.3f);
    CHECK(next->holdUntilBlendEnd);
    CHECK(!state.TakeNextActionBlend());
}
