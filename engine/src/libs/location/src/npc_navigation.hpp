// Where an NPC's move ends: the stop radius a script may give "Goto point", and the arrival in an area of
// "Goto area" / "Runto area" (Caribbean Legend's scripts send both; To Each His Own's send neither). The route of an
// NPC around the props a location placed.
#pragma once

#include <glm/vec3.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <array>
#include <memory>
#include <queue>
#include <unordered_map>
#include <vector>

namespace storm::location
{

inline bool PositiveFinite(float value)
{
    return std::isfinite(value) && value > 0.0f;
}

// The scripts pass a non-positive radius to mean "the engine's".
inline float GotoStopRadius(float requested, float standard)
{
    return PositiveFinite(requested) ? requested : standard;
}

// Inside the area on the horizontal plane and on its level; whether the patch connects the two places is the
// caller's question, asked only when this holds.
inline bool InsideArea(const glm::vec3 &position, const glm::vec3 &centre, float radius, float heightTolerance)
{
    const float dx = position.x - centre.x;
    const float dz = position.z - centre.z;
    return PositiveFinite(radius) && std::sqrt(dx * dx + dz * dz) <= radius &&
           std::fabs(position.y - centre.y) < heightTolerance;
}

// Caribbean Legend plans with the character's cylinder rounded up to 2.5 cm, the radius a step wider than
// the one its frame move collides with, so a route keeps clear of what would hold the walk.
inline float RouteRadius(float radius)
{
    return std::ceil(radius * 40.0f + 1.0f) / 40.0f;
}

inline float RouteHeight(float height)
{
    return std::ceil(height * 40.0f) / 40.0f;
}

// A place on the walking patch.
struct RoutePoint
{
    glm::vec3 pos{};
    int32_t node = -1;
};

struct RouteWorld;

// The grid cell of a search: a quarter metre, halved for each retry.
inline float RouteCell(int level)
{
    return 0.25f / static_cast<float>(1 << level);
}

// The grid of one cell size for one cylinder and the links found so far between neighbouring cells, shared by every
// route of a location (its props stand still), as Caribbean Legend keeps it: a cell is one per patch node
// under it, so floors above each other stay apart.
class RouteGraph
{
  public:
    // Caribbean Legend refuses cells beyond this many.
    static constexpr size_t kMaxCells = 0x80000;

    explicit RouteGraph(float cell) : cell_(cell)
    {
    }
    float Cell() const
    {
        return cell_;
    }
    bool Full() const
    {
        return nodes_.size() >= kMaxCells;
    }
    // The cell (ix, iz) on the patch node of `at`; -1 when the graph is full.
    int32_t Add(int32_t ix, int32_t iz, const RoutePoint &at);
    const RoutePoint &At(int32_t id) const
    {
        return nodes_[id].at;
    }
    // The cell the character walks to straight from `id` towards one of its eight neighbours; -1 when it cannot.
    int32_t Neighbour(const RouteWorld &world, int32_t id, int direction);

  private:
    struct Node
    {
        RoutePoint at;
        int32_t ix, iz;
        std::array<int32_t, 8> links; // -2: not tried yet
    };
    float cell_;
    std::vector<Node> nodes_;
    std::unordered_map<uint64_t, int32_t> index_;
};

// What a route is planned against, for one character's cylinder.
struct RouteWorld
{
    // The node at `to` when the patch lets the character go straight there from `from` (on `node`), `to.y` put on
    // the floor; -1 when the patch's edge stops it.
    std::function<int32_t(int32_t node, const glm::vec3 &from, glm::vec3 &to)> trace;
    // No prop stops the cylinder on the way.
    std::function<bool(const glm::vec3 &from, const glm::vec3 &to)> clear;
    // The cylinder standing there touches no prop.
    std::function<bool(const glm::vec3 &at)> free;
    // A thin line at waist height between the two places meets no prop.
    std::function<bool(const glm::vec3 &from, const glm::vec3 &to)> sight;
    // The patch's own path (props not seen), the goal last; empty when the patch has none.
    std::function<std::vector<RoutePoint>(const RoutePoint &from, const RoutePoint &goal)> patchPath;
    // The shared grid of the search at this retry (0: the coarsest). The location makes new grids when its props
    // change; a search holds the grid it began on, whose cells its open and visited lists number.
    std::function<std::shared_ptr<RouteGraph>(int level)> graph;
};

// The search work all characters of a location may do in one frame (Caribbean Legend's numbers).
struct RouteBudget
{
    int32_t steps = 4096;
    std::chrono::nanoseconds time = std::chrono::milliseconds(3);
    // One character's search in one call: the frame's time in the share 512 of 4096 steps is of the frame's steps,
    // so one long search (a goal nothing leads to) does not starve the others.
    std::chrono::nanoseconds call = time * 512 / 4096;
};

enum class RouteAnswer
{
    Pending, // still searching: the character stands
    Waypoint,
    Failed
};

// The way to a goal around the props, as Caribbean Legend finds it: straight, else the patch's path when no
// prop stands on it, else a search over a grid of quarter-metre cells spread over the frames; while following, the
// character aims at the furthest of the next waypoints it can walk to straight, and searches again when the one it
// aims at is cut off.
class Route
{
  public:
    void Reset();
    bool Failed() const
    {
        return state_ == State::Failed || state_ == State::GaveUp;
    }
    // Where to go next from `at`. `budget` is what is left of the frame's search work.
    RouteAnswer Next(const RouteWorld &world, const RoutePoint &at, const RoutePoint &goal, RouteBudget &budget,
                     RoutePoint &waypoint);

  private:
    enum class State
    {
        None,
        Searching,
        Found,
        Failed, // nothing found at this cell size: a finer one is tried unless the goal itself is blocked
        GaveUp  // too many search steps
    };
    struct Visited
    {
        float g;
        int32_t parent;
        bool closed;
    };

    void Plan(const RouteWorld &world, const RoutePoint &at, const RoutePoint &goal, int level);
    void FollowPatch(const RouteWorld &world);
    void StartSearch(const RouteWorld &world, const RoutePoint &from);
    void Search(const RouteWorld &world, RouteBudget &budget);
    void Expand(const RouteWorld &world, RouteBudget &budget, std::chrono::steady_clock::time_point begin);
    void Visit(const RouteGraph &graph, int32_t id, float g, int32_t parent);
    bool MoveGoal(const RouteWorld &world, const RoutePoint &goal);
    bool Follow(const RouteWorld &world, const RoutePoint &at, RoutePoint &waypoint);

    State state_ = State::None;
    RoutePoint start_, goal_;
    int level_ = 0;
    bool goalBlocked_ = false;
    std::vector<RoutePoint> path_;  // found so far (all of it once found)
    std::vector<RoutePoint> patch_; // the patch's path still to take after the searched leg
    RoutePoint target_;             // where the running search leads
    size_t next_ = 0;
    int32_t expansions_ = 0;
    std::shared_ptr<RouteGraph> graph_;            // the grid of the running search
    std::unordered_map<int32_t, Visited> visited_; // by cell of graph_
    std::priority_queue<std::pair<float, int32_t>, std::vector<std::pair<float, int32_t>>, std::greater<>> open_;
};

// The node at `to` when the character walks there straight (patch and props), else -1.
int32_t Walk(const RouteWorld &world, int32_t node, const glm::vec3 &from, glm::vec3 &to);

// Where a character can stand within `actionRadius` of a goal it cannot reach itself (a goal too close to a prop):
// free spots on eight rings and sixteen bearings, starting from the bearing towards the character, on the goal's
// level within `heightTolerance`, joined to the goal by the patch and a clear line; nearest to the goal first, then
// to the character. None when the radius is not in (0.1, 50].
std::vector<RoutePoint> ActionSpots(const RouteWorld &world, const RoutePoint &goal, const glm::vec3 &character,
                                    float actionRadius, float heightTolerance);

// A way to `goal` that a leg at a time passes `legSafe` (Caribbean Legend's way back round the enemies when the direct
// one passes by one): a search over a grid of `cell` on the walking patch and between the props, at most `maxNodes`
// places looked at; the goal last. Empty when there is none within the budget.
std::vector<RoutePoint> GuardedRoute(const RouteWorld &world, const RoutePoint &from, const RoutePoint &goal,
                                     float cell, int32_t maxNodes,
                                     const std::function<bool(const glm::vec3 &, const glm::vec3 &)> &legSafe);

} // namespace storm::location
