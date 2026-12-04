// An NPC's route around placed props (location/src/npc_navigation.cpp) on an invented flat patch with crates.
#include "npc_navigation.hpp"
#include "prop_collision.hpp"

#include <catch2/catch.hpp>

#include <glm/geometric.hpp>

#include <map>

using namespace storm::location;

namespace
{
constexpr float kRadius = 0.35f; // the character's cylinder: half its walking radius, plus the 2.5 cm of the grid
constexpr float kHeight = 1.8f;
constexpr float kStride = 0.1f; // a frame's walk

void AddBox(std::vector<PropTriangle> &out, const glm::vec3 &lo, const glm::vec3 &hi)
{
    const auto corner = [&](int i) { return glm::vec3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z); };
    constexpr int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (const auto &f : faces)
    {
        out.push_back({corner(f[0]), corner(f[1]), corner(f[2])});
        out.push_back({corner(f[0]), corner(f[2]), corner(f[3])});
    }
}

using Box = std::pair<glm::vec3, glm::vec3>;

// A square floor of half-size `extent` (one patch node) with crates on it.
struct Place
{
    float extent = 10.0f;
    PropCollision props;
    std::map<int, std::shared_ptr<RouteGraph>> graphs;
    RouteWorld world;

    explicit Place(std::initializer_list<Box> boxes, float half = 10.0f) : extent(half)
    {
        Crates(boxes);
        world.trace = [this](int32_t, const glm::vec3 &, glm::vec3 &to) {
            if (std::fabs(to.x) > extent || std::fabs(to.z) > extent)
                return -1;
            to.y = 0.0f;
            return 0;
        };
        world.clear = [this](const glm::vec3 &a, const glm::vec3 &b) { return props.Clear(a, b, kRadius, kHeight); };
        world.free = [this](const glm::vec3 &at) { return props.Free(at, kRadius, kHeight); };
        world.sight = [this](const glm::vec3 &a, const glm::vec3 &b) {
            const glm::vec3 up(0.0f, kHeight * 0.5f - 0.05f, 0.0f);
            return !props.Sweep(a + up, b + up, 0.025f, 0.1f).hit;
        };
        world.patchPath = [](const RoutePoint &, const RoutePoint &goal) { return std::vector<RoutePoint>{goal}; };
        world.graph = [this](int level) {
            auto &graph = graphs[level];
            if (!graph)
                graph = std::make_shared<RouteGraph>(RouteCell(level));
            return graph;
        };
    }
    void Crates(std::initializer_list<Box> boxes)
    {
        std::vector<std::vector<PropTriangle>> list;
        for (const auto &[lo, hi] : boxes)
            AddBox(list.emplace_back(), lo, hi);
        props.Build(list);
        graphs.clear();
    }
};

struct Walked
{
    bool arrived = false;
    bool failed = false;
    int frames = 0;
    int pending = 0;
    int pressed = 0; // frames a prop held the walk to under a quarter of the stride
    glm::vec3 end{};
};

// Walks a character along the route frame by frame, its cylinder sliding along the props as in the game.
// Searches are limited by steps only, so a run does not depend on the machine's speed.
RouteBudget Steps(int32_t steps = 4096)
{
    return {steps, std::chrono::hours(1), std::chrono::hours(1)};
}

Walked Walk(Place &place, glm::vec3 from, const glm::vec3 &goal, int32_t steps = 4096, int frames = 2000,
            float stop = 0.3f)
{
    Route route;
    Walked w;
    for (; w.frames < frames; ++w.frames)
    {
        if (glm::distance(from, goal) < stop)
        {
            w.arrived = true;
            break;
        }
        RouteBudget left = Steps(steps);
        RoutePoint next;
        const RouteAnswer answer = route.Next(place.world, {from, 0}, {goal, 0}, left, next);
        if (answer == RouteAnswer::Failed)
        {
            w.failed = true;
            break;
        }
        if (answer == RouteAnswer::Pending)
        {
            ++w.pending;
            continue;
        }
        glm::vec3 d = next.pos - from;
        const float l = glm::length(d);
        if (l > kStride)
            d *= kStride / l;
        bool hit = false;
        const glm::vec3 to = place.props.MoveAndSlide(from, from + d, kRadius - 0.025f, kHeight, hit);
        if (hit && glm::distance(to, from) < 0.25f * glm::length(d))
            ++w.pressed;
        from = to;
    }
    w.end = from;
    return w;
}
} // namespace

TEST_CASE("an NPC walks around a crate standing on the straight line to its goal")
{
    Place place({{{-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f}}});
    const Walked w = Walk(place, {-4.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f});
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
    CHECK(w.frames < 120); // 8 m straight is 80 frames: the detour is short

    // The same when the patch itself knows no way there.
    place.world.patchPath = [](const RoutePoint &, const RoutePoint &) { return std::vector<RoutePoint>{}; };
    CHECK(Walk(place, {-4.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}).arrived);
}

TEST_CASE("an NPC takes a gap between crates wide enough for it, and goes round one too narrow")
{
    // A wall of crates across the way with a gap at z in [1, 2] (1 m: passable for a 0.7 m cylinder).
    Place wide({{{-0.5f, 0.0f, -6.0f}, {0.5f, 1.5f, 1.0f}}, {{-0.5f, 0.0f, 2.0f}, {0.5f, 1.5f, 6.0f}}});
    const Walked through = Walk(wide, {-3.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f});
    CHECK(through.arrived);
    CHECK(through.pressed == 0);
    CHECK(through.frames < 90);

    // The same wall with a 0.5 m gap: the way leads round the wall's end at z = 6.
    Place narrow({{{-0.5f, 0.0f, -6.0f}, {0.5f, 1.5f, 1.25f}}, {{-0.5f, 0.0f, 1.75f}, {0.5f, 1.5f, 6.0f}}});
    const Walked round = Walk(narrow, {-3.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f});
    CHECK(round.arrived);
    CHECK(round.pressed == 0);
    CHECK(round.frames > 140); // round the end: at least 2 x hypot(3, 6.4) m
}

TEST_CASE("a goal shut in by crates fails after a bounded search instead of pinning the NPC")
{
    // Goal at the centre of a closed ring of crates.
    Place place({{{-2.0f, 0.0f, -2.0f}, {2.0f, 1.5f, -1.5f}},
                 {{-2.0f, 0.0f, 1.5f}, {2.0f, 1.5f, 2.0f}},
                 {{-2.0f, 0.0f, -1.5f}, {-1.5f, 1.5f, 1.5f}},
                 {{1.5f, 0.0f, -1.5f}, {2.0f, 1.5f, 1.5f}}},
                6.0f);
    const Walked w = Walk(place, {-5.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    CHECK(w.failed);
    CHECK(w.pressed == 0);
    CHECK(w.frames < 200);
}

TEST_CASE("a goal inside a tall crate fails at once and leaves no place to stand near it")
{
    Place place({{{-0.5f, 0.0f, -0.5f}, {0.5f, 2.0f, 0.5f}}});
    const Walked w = Walk(place, {-4.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    CHECK(w.failed);
    CHECK(w.frames == 0);
    // Spots outside it within a metre are free, but the crate hides the goal from them.
    CHECK(ActionSpots(place.world, {{0.0f, 0.0f, 0.0f}, 0}, {-4.0f, 0.0f, 0.0f}, 1.0f, kHeight).empty());
}

TEST_CASE("a goal too near a prop gives places within the action distance, nearest the goal, the NPC's side first")
{
    // A low bench (0.45 m: the line of sight at the waist passes over it) whose edge is 0.2 m from the goal.
    Place place({{{0.2f, 0.0f, -1.0f}, {0.7f, 0.45f, 1.0f}}});
    const RoutePoint goal{{0.0f, 0.0f, 0.0f}, 0};
    CHECK_FALSE(place.world.free(goal.pos));
    const glm::vec3 npc(-4.0f, 0.0f, 0.0f);
    const std::vector<RoutePoint> spots = ActionSpots(place.world, goal, npc, 1.0f, kHeight);
    REQUIRE_FALSE(spots.empty());
    for (const RoutePoint &spot : spots)
    {
        CHECK(place.world.free(spot.pos));
        CHECK(glm::distance(spot.pos, goal.pos) < 1.0f);
    }
    CHECK(spots.front().pos.x < goal.pos.x); // towards the NPC, away from the bench
    CHECK(glm::distance(spots.front().pos, goal.pos) <= glm::distance(spots.back().pos, goal.pos));
    const Walked w = Walk(place, npc, spots.front().pos);
    CHECK(w.arrived);

    // An action distance out of (0.1, 50] m gives nothing to look for.
    CHECK(ActionSpots(place.world, goal, npc, 0.1f, kHeight).empty());
    CHECK(ActionSpots(place.world, goal, npc, 60.0f, kHeight).empty());
}

TEST_CASE("a search longer than a frame's budget makes the NPC stand, then walk")
{
    Place place({{{-0.5f, 0.0f, -4.0f}, {0.5f, 1.5f, 4.0f}}});
    const Walked w = Walk(place, {-3.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, 20);
    CHECK(w.pending > 0);
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
}

TEST_CASE("a crate set down on the route makes the NPC search again and go round it")
{
    Place place({});
    Route route;
    glm::vec3 at(-4.0f, 0.0f, 0.0f);
    const RoutePoint goal{{4.0f, 0.0f, 0.0f}, 0};
    RouteBudget budget = Steps();
    RoutePoint next;
    REQUIRE(route.Next(place.world, {at, 0}, goal, budget, next) == RouteAnswer::Waypoint);
    CHECK(next.pos.x == goal.pos.x);
    place.Crates({{{-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f}}});
    budget = Steps();
    REQUIRE(route.Next(place.world, {at, 0}, goal, budget, next) == RouteAnswer::Waypoint);
    CHECK(place.props.Clear(at, next.pos, kRadius, kHeight));
    CHECK(next.pos.x < goal.pos.x);
}

TEST_CASE("props that change while a search is under way leave it its grid")
{
    // A search spread over frames numbers the cells of the grid it began on; a container placed meanwhile makes the
    // location drop its grids. The search goes on over its own until the NPC walks.
    Place place({{{-0.5f, 0.0f, -4.0f}, {0.5f, 1.5f, 4.0f}}});
    Route route;
    const glm::vec3 at(-3.0f, 0.0f, 0.0f);
    const RoutePoint goal{{3.0f, 0.0f, 0.0f}, 0};
    RouteBudget budget = Steps(20);
    RoutePoint next;
    REQUIRE(route.Next(place.world, {at, 0}, goal, budget, next) == RouteAnswer::Pending);
    place.Crates({{{-0.5f, 0.0f, -4.0f}, {0.5f, 1.5f, 4.0f}}, {{5.0f, 0.0f, 5.0f}, {6.0f, 1.0f, 6.0f}}});
    RouteAnswer answer = RouteAnswer::Pending;
    for (int frame = 0; frame < 200 && answer == RouteAnswer::Pending; ++frame)
    {
        budget = Steps(20);
        answer = route.Next(place.world, {at, 0}, goal, budget, next);
    }
    CHECK(answer == RouteAnswer::Waypoint);
}

TEST_CASE("a goal that moves a little keeps the route, one that moves out of its last leg changes it")
{
    Place place({{{-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f}}});
    Route route;
    const glm::vec3 at(-4.0f, 0.0f, 0.0f);
    RouteBudget budget = Steps();
    RoutePoint first, moved;
    REQUIRE(route.Next(place.world, {at, 0}, {{4.0f, 0.0f, 0.0f}, 0}, budget, first) == RouteAnswer::Waypoint);
    REQUIRE(route.Next(place.world, {at, 0}, {{4.0f, 0.0f, 0.3f}, 0}, budget, moved) == RouteAnswer::Waypoint);
    CHECK(glm::distance(first.pos, moved.pos) < 1e-4f); // the same first waypoint
    // Behind the crate seen from the route's last turn, straight ahead from the NPC.
    const glm::vec3 behind(-3.0f, 0.0f, -0.2f);
    REQUIRE(route.Next(place.world, {at, 0}, {behind, 0}, budget, moved) == RouteAnswer::Waypoint);
    CHECK(glm::distance(moved.pos, behind) < 1e-4f);
}

TEST_CASE("a gap the quarter-metre grid misses is found by a finer search")
{
    // A wall across the whole floor; its 0.73 m gap leaves the cylinder's centre only z in [0.36, 0.39]: no multiple
    // of 0.25 m, but 0.375 m.
    Place place({{{-0.5f, 0.0f, -5.0f}, {0.5f, 1.5f, 0.01f}}, {{-0.5f, 0.0f, 0.74f}, {0.5f, 1.5f, 5.0f}}}, 4.0f);
    const Walked w = Walk(place, {-3.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.375f});
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
}

TEST_CASE("a goal moving a little every frame (a companion walking) does not restart the search")
{
    Place place({{{-0.5f, 0.0f, -2.0f}, {0.5f, 1.5f, 2.0f}}});
    Route route;
    glm::vec3 at(-3.0f, 0.0f, 0.0f);
    int moved = 0;
    int stood = 0; // frames without a waypoint once the first search ended
    for (int frame = 0; frame < 400 && at.x < 0.0f; ++frame)
    {
        RouteBudget budget = Steps(40); // the search takes several frames
        const glm::vec3 goal(3.0f, 0.0f, frame % 2 ? 0.06f : 0.0f);
        RoutePoint next;
        if (route.Next(place.world, {at, 0}, {goal, 0}, budget, next) != RouteAnswer::Waypoint)
        {
            stood += moved > 0;
            continue;
        }
        glm::vec3 d = next.pos - at;
        if (glm::length(d) > kStride)
            d *= kStride / glm::length(d);
        at += d;
        ++moved;
    }
    CHECK(at.x > 0.0f); // past the crate
    CHECK(moved > 0);
    CHECK(stood == 0);
}

TEST_CASE("a search ends at a cell near the goal only when the goal is straight ahead of it")
{
    // A thin wall with the goal half a metre behind it: the cells in front are near enough but cut off.
    Place place({{{-0.05f, 0.0f, -3.0f}, {0.05f, 1.5f, 4.5f}}}, 4.0f);
    const Walked w = Walk(place, {-3.0f, 0.0f, 0.0f}, {0.45f, 0.0f, 0.0f});
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
}

TEST_CASE("a goal on a floor the walk cannot reach is not reached by standing under it")
{
    Place place({}, 3.0f);
    const Walked w = Walk(place, {-2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f});
    CHECK(w.failed);
    CHECK_FALSE(w.arrived);
}

TEST_CASE("an NPC keeps to the patch's way and goes round only the crate standing on it")
{
    // The patch leads round a corner: (0, 0) -> (0, 6) -> (6, 6); a crate stands on the second leg.
    Place place({{{2.5f, 0.0f, 5.5f}, {3.5f, 1.0f, 6.5f}}});
    place.world.patchPath = [](const RoutePoint &, const RoutePoint &goal) {
        return std::vector<RoutePoint>{{{0.0f, 0.0f, 6.0f}, 0}, goal};
    };
    // A wall in the corner's inside keeps the walk on the patch's way.
    place.Crates({{{2.5f, 0.0f, 5.5f}, {3.5f, 1.0f, 6.5f}}, {{1.0f, 0.0f, -1.0f}, {7.0f, 2.0f, 5.0f}}});
    const Walked w = Walk(place, {0.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 6.0f}, 300);
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
    CHECK(w.pending < 5); // a search round one crate, not over the whole floor

    // A crate standing on the corner itself: the search leads past it to the next point of the patch's way.
    place.Crates({{{-0.5f, 0.0f, 5.5f}, {0.5f, 1.0f, 6.5f}}, {{1.0f, 0.0f, -1.0f}, {7.0f, 2.0f, 5.0f}}});
    const Walked corner = Walk(place, {0.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 6.0f}, 300);
    CHECK(corner.arrived);
    CHECK(corner.pressed == 0);

    // A crate on the first of three legs: past it the walk takes the rest of the patch's way.
    place.world.patchPath = [](const RoutePoint &, const RoutePoint &goal) {
        return std::vector<RoutePoint>{{{0.0f, 0.0f, 3.0f}, 0}, {{0.0f, 0.0f, 6.0f}, 0}, goal};
    };
    place.Crates({{{-0.5f, 0.0f, 1.0f}, {0.5f, 1.0f, 2.0f}}, {{1.0f, 0.0f, -1.0f}, {7.0f, 2.0f, 5.0f}}});
    const Walked first = Walk(place, {0.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 6.0f}, 300);
    CHECK(first.arrived);
    CHECK(first.pressed == 0);
}

TEST_CASE("an NPC walks the clear legs of the patch's way while the cut ahead is searched")
{
    Place place({{{1.0f, 0.0f, -1.0f}, {7.0f, 2.0f, 5.0f}}, {{2.5f, 0.0f, 5.5f}, {3.5f, 1.0f, 6.5f}}});
    place.world.patchPath = [](const RoutePoint &, const RoutePoint &goal) {
        return std::vector<RoutePoint>{{{0.0f, 0.0f, 3.0f}, 0}, {{0.0f, 0.0f, 6.0f}, 0}, goal};
    };
    // One search step a frame: the detour round the crate on the last leg takes far longer than the 6 m before it.
    const Walked w = Walk(place, {0.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 6.0f}, 1);
    CHECK(w.arrived);
    CHECK(w.pressed == 0);
    CHECK(w.pending < 60); // standing through the whole search would add the 60 frames of the walk to the cut
}
