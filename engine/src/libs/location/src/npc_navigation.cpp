#include "npc_navigation.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <array>

namespace storm::location
{
namespace
{
// The numbers below are Caribbean Legend's.
constexpr int kRetries = 2;               // finer searches after a failed one
constexpr float kGoalReach = 0.75f;       // a cell this near the goal ends the search if the goal is straight ahead
constexpr float kLevelTolerance = 0.1f;   // a leg ends on the goal's floor, not one above or below
constexpr int32_t kStepsPerCall = 512;    // search steps one character takes in one call
constexpr int32_t kGiveUp = 0xFFFF;       // search steps before a search gives up
constexpr size_t kLookAhead = 32;         // waypoints looked ahead for the furthest one straight ahead
constexpr float kReplanStart = 0.5f;      // a start that moved this far without a route searches again
constexpr float kGoalMoved = 0.05f;       // a goal that moved this far changes the route
constexpr float kSearchKeepsGoal = 10.0f; // a running search keeps going for a goal moved less than this
constexpr std::array<std::array<int32_t, 2>, 8> kNeighbours{
    {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}}};

float Ground(const glm::vec3 &a, const glm::vec3 &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

float Distance2(const glm::vec3 &a, const glm::vec3 &b)
{
    const glm::vec3 d = a - b;
    return d.x * d.x + d.y * d.y + d.z * d.z;
}

// A leg that ends on the goal: walkable, and on its floor.
int32_t WalkToGoal(const RouteWorld &world, const RoutePoint &from, const RoutePoint &goal)
{
    glm::vec3 to = goal.pos;
    const int32_t node = Walk(world, from.node, from.pos, to);
    return node >= 0 && std::fabs(to.y - goal.pos.y) < kLevelTolerance ? node : -1;
}
} // namespace

int32_t Walk(const RouteWorld &world, int32_t node, const glm::vec3 &from, glm::vec3 &to)
{
    const int32_t end = world.trace(node, from, to);
    return end >= 0 && world.clear(from, to) ? end : -1;
}

void Route::Reset()
{
    state_ = State::None;
    path_.clear();
    patch_.clear();
    visited_.clear();
    open_ = {};
    graph_.reset();
}

void Route::Plan(const RouteWorld &world, const RoutePoint &at, const RoutePoint &goal, int level)
{
    Reset();
    start_ = at;
    goal_ = goal;
    level_ = level;
    goalBlocked_ = false;
    next_ = 1;
    if (WalkToGoal(world, at, goal) >= 0)
    {
        path_ = {at, goal};
        state_ = State::Found;
        return;
    }
    if (!world.free(goal.pos))
    {
        goalBlocked_ = true;
        state_ = State::Failed;
        return;
    }
    std::vector<RoutePoint> patch = world.patchPath(at, goal);
    path_ = {at};
    if (patch.empty())
        patch = {goal}; // the patch knows no way: search all the way
    patch.back() = goal;
    patch_ = std::move(patch);
    FollowPatch(world);
}

// Takes the patch's path leg by leg while the legs are clear; at a leg a prop cuts, searches the grid from there to
// the next point of the patch's path the character fits on, and goes on from that point when the search reaches it.
// Caribbean Legend searches from the start to the goal as soon as one leg is cut; searching round each cut
// alone finds the same detours for a fraction of the work.
void Route::FollowPatch(const RouteWorld &world)
{
    size_t i = 0;
    for (; i < patch_.size(); ++i)
    {
        const bool last = i + 1 == patch_.size();
        glm::vec3 to = patch_[i].pos;
        const int32_t node =
            last ? WalkToGoal(world, path_.back(), goal_) : Walk(world, path_.back().node, path_.back().pos, to);
        if (node < 0)
            break;
        path_.push_back(last ? goal_ : RoutePoint{to, node});
    }
    if (i == patch_.size())
    {
        patch_.clear();
        state_ = State::Found;
        return;
    }
    size_t k = i;
    while (k + 1 < patch_.size() && !world.free(patch_[k].pos))
        ++k;
    target_ = patch_[k];
    patch_.erase(patch_.begin(), patch_.begin() + static_cast<std::ptrdiff_t>(k + 1));
    StartSearch(world, path_.back());
}

void Route::StartSearch(const RouteWorld &world, const RoutePoint &from)
{
    graph_ = world.graph(level_);
    RouteGraph &graph = *graph_;
    visited_.clear();
    open_ = {};
    expansions_ = 0;
    const auto ix = static_cast<int32_t>(std::floor(from.pos.x / graph.Cell()));
    const auto iz = static_cast<int32_t>(std::floor(from.pos.z / graph.Cell()));
    for (int32_t dx = -1; dx <= 1; ++dx)
        for (int32_t dz = -1; dz <= 1; ++dz)
        {
            glm::vec3 seed((ix + dx) * graph.Cell(), from.pos.y, (iz + dz) * graph.Cell());
            if (const int32_t node = Walk(world, from.node, from.pos, seed); node >= 0)
                if (const int32_t id = graph.Add(ix + dx, iz + dz, {seed, node}); id >= 0)
                    Visit(graph, id, Ground(from.pos, seed), -1);
        }
    state_ = State::Searching; // with no seed the first search step fails it
}

void Route::Visit(const RouteGraph &graph, int32_t id, float g, int32_t parent)
{
    const auto [found, added] = visited_.try_emplace(id, Visited{g, parent, false});
    if (!added)
    {
        if (found->second.closed || found->second.g <= g)
            return;
        found->second.g = g;
        found->second.parent = parent;
    }
    open_.emplace(g + Ground(graph.At(id).pos, target_.pos), id);
}

void Route::Search(const RouteWorld &world, RouteBudget &budget)
{
    const auto begin = std::chrono::steady_clock::now();
    Expand(world, budget, begin);
    budget.time -= std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin);
}

void Route::Expand(const RouteWorld &world, RouteBudget &budget, std::chrono::steady_clock::time_point begin)
{
    RouteGraph &graph = *graph_;
    const auto slice = std::min(budget.time, budget.call);
    for (int32_t steps = 0;
         steps < kStepsPerCall && budget.steps > 0 && std::chrono::steady_clock::now() - begin < slice; ++steps)
    {
        if (open_.empty())
        {
            state_ = State::Failed;
            return;
        }
        const int32_t id = open_.top().second;
        open_.pop();
        Visited &cell = visited_[id];
        if (cell.closed)
            continue;
        cell.closed = true;
        --budget.steps;
        if (++expansions_ > kGiveUp)
        {
            state_ = State::GaveUp;
            return;
        }
        const RoutePoint at = graph.At(id); // a copy: neighbours found below add cells
        if (Ground(at.pos, target_.pos) <= kGoalReach && WalkToGoal(world, at, target_) >= 0)
        {
            std::vector<RoutePoint> cells;
            for (int32_t c = id; c >= 0; c = visited_[c].parent)
                cells.push_back(graph.At(c));
            path_.insert(path_.end(), cells.rbegin(), cells.rend());
            path_.push_back(target_);
            if (patch_.empty())
            {
                state_ = State::Found;
                return;
            }
            FollowPatch(world);
            if (state_ != State::Searching)
                return;
            continue;
        }
        const float g = cell.g;
        for (int direction = 0; direction < 8; ++direction)
            if (const int32_t next = graph.Neighbour(world, id, direction); next >= 0)
                Visit(graph, next, g + Ground(at.pos, graph.At(next).pos), id);
    }
}

int32_t RouteGraph::Add(int32_t ix, int32_t iz, const RoutePoint &at)
{
    // 21 bits for each cell coordinate (±65 km at the finest cell), 22 for the patch node.
    const uint64_t key = (static_cast<uint64_t>(ix & 0x1FFFFF) << 43) | (static_cast<uint64_t>(iz & 0x1FFFFF) << 22) |
                         static_cast<uint64_t>(at.node & 0x3FFFFF);
    if (const auto found = index_.find(key); found != index_.end())
        return found->second;
    if (Full())
        return -1;
    const auto id = static_cast<int32_t>(nodes_.size());
    Node node{at, ix, iz, {}};
    node.links.fill(-2);
    nodes_.push_back(node);
    index_.emplace(key, id);
    return id;
}

int32_t RouteGraph::Neighbour(const RouteWorld &world, int32_t id, int direction)
{
    if (nodes_[id].links[direction] != -2)
        return nodes_[id].links[direction];
    const Node from = nodes_[id];
    const int32_t ix = from.ix + kNeighbours[direction][0], iz = from.iz + kNeighbours[direction][1];
    glm::vec3 to(ix * cell_, from.at.pos.y, iz * cell_);
    const int32_t node = Walk(world, from.at.node, from.at.pos, to);
    const int32_t next = node >= 0 ? Add(ix, iz, {to, node}) : -1;
    nodes_[id].links[direction] = next;
    return next;
}

// A goal that moved a little keeps the route when the waypoint before it still leads there straight.
bool Route::MoveGoal(const RouteWorld &world, const RoutePoint &goal)
{
    if (path_.size() < 2 || WalkToGoal(world, path_[path_.size() - 2], goal) < 0)
        return false;
    path_.back() = goal;
    goal_ = goal;
    next_ = std::min(next_, path_.size() - 1);
    return true;
}

bool Route::Follow(const RouteWorld &world, const RoutePoint &at, RoutePoint &waypoint)
{
    glm::vec3 to = path_[next_].pos;
    int32_t node = Walk(world, at.node, at.pos, to);
    if (node < 0)
        return false;
    waypoint = {to, node};
    for (size_t i = next_ + 1; i < path_.size() && i <= next_ + kLookAhead; ++i)
    {
        to = path_[i].pos;
        node = Walk(world, at.node, at.pos, to);
        if (node < 0)
            break;
        waypoint = {to, node};
        next_ = i;
    }
    return true;
}

RouteAnswer Route::Next(const RouteWorld &world, const RoutePoint &at, const RoutePoint &goal, RouteBudget &budget,
                        RoutePoint &waypoint)
{
    // A character walking the part found while the rest is searched has not moved off its route.
    const bool walking = state_ == State::Found || (state_ == State::Searching && path_.size() > 1);
    bool replan =
        state_ == State::None || (!walking && (at.node != start_.node || Ground(at.pos, start_.pos) > kReplanStart));
    const float goalMoved2 = Distance2(goal.pos, goal_.pos);
    if (!replan && (goal.node != goal_.node || goalMoved2 > kGoalMoved * kGoalMoved))
    {
        if (state_ == State::Searching)
            replan = goalMoved2 > kSearchKeepsGoal * kSearchKeepsGoal;
        else if (state_ == State::Found)
            replan = !MoveGoal(world, goal);
        else
            replan = true;
    }
    if (replan)
        Plan(world, at, goal, 0);
    if (state_ == State::Searching)
        Search(world, budget);
    while (state_ == State::Failed && !goalBlocked_ && level_ < kRetries)
    {
        Plan(world, at, goal_, level_ + 1);
        if (state_ == State::Searching)
            Search(world, budget);
    }
    for (bool again = true; state_ == State::Found; again = false)
    {
        if (Follow(world, at, waypoint))
            return RouteAnswer::Waypoint;
        if (!again)
        {
            state_ = State::Failed;
            break;
        }
        // The waypoint aimed at is cut off (pushed aside by a character, a prop came): search again from here.
        Plan(world, at, goal_, 0);
        if (state_ == State::Searching)
            Search(world, budget);
    }
    if (state_ != State::Searching)
        return RouteAnswer::Failed;
    // Caribbean Legend has the character stand while it searches; walking the legs already clear (towards
    // the cut being searched round) keeps it from standing for the many frames a long search takes on a phone.
    // At the cut itself it waits for the search.
    constexpr float kAtCut = 0.05f;
    return path_.size() > 1 && Follow(world, at, waypoint) && Ground(waypoint.pos, at.pos) > kAtCut
               ? RouteAnswer::Waypoint
               : RouteAnswer::Pending;
}

std::vector<RoutePoint> ActionSpots(const RouteWorld &world, const RoutePoint &goal, const glm::vec3 &character,
                                    float actionRadius, float heightTolerance)
{
    constexpr int kRings = 8;
    constexpr int kBearings = 16;
    constexpr float kBearingStep = 0.3926991f; // 22.5 degrees
    constexpr float kInside = 0.05f;           // the outer ring stays this much inside the radius
    std::vector<std::pair<float, RoutePoint>> spots;
    if (!(actionRadius > 0.1f && actionRadius <= 50.0f))
        return {};
    const float towards = std::atan2(character.x - goal.pos.x, character.z - goal.pos.z);
    for (int ring = 1; ring <= kRings; ++ring)
    {
        const float r = static_cast<float>(ring) * (actionRadius - kInside) / kRings;
        for (int k = 0; k < kBearings; ++k)
        {
            const float a = towards + static_cast<float>(k) * kBearingStep;
            glm::vec3 spot(goal.pos.x + r * std::sin(a), goal.pos.y, goal.pos.z + r * std::cos(a));
            const int32_t node = world.trace(goal.node, goal.pos, spot);
            if (node < 0 || std::fabs(spot.y - goal.pos.y) >= heightTolerance || !world.free(spot) ||
                !world.sight(spot, goal.pos))
                continue;
            spots.push_back({r, {spot, node}});
        }
    }
    std::stable_sort(spots.begin(), spots.end(), [&](const auto &a, const auto &b) {
        return a.first < b.first ||
               (a.first == b.first && Ground(a.second.pos, character) < Ground(b.second.pos, character));
    });
    std::vector<RoutePoint> result;
    for (const auto &spot : spots)
        result.push_back(spot.second);
    return result;
}

} // namespace storm::location

namespace storm::location
{
std::vector<RoutePoint> GuardedRoute(const RouteWorld &world, const RoutePoint &from, const RoutePoint &goal,
                                     float cell, int32_t maxNodes,
                                     const std::function<bool(const glm::vec3 &, const glm::vec3 &)> &legSafe)
{
    struct Place
    {
        RoutePoint at;
        float g;
        int32_t parent;
        int32_t ix, iz;
    };
    constexpr std::array<std::array<int32_t, 2>, 8> kSteps = {
        {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};
    const auto key = [](int32_t ix, int32_t iz) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(ix)) << 32) | static_cast<uint32_t>(iz);
    };
    const auto estimate = [&](const glm::vec3 &p) { return glm::length(goal.pos - p); };
    std::vector<Place> places{{from, 0.0f, -1, 0, 0}};
    std::unordered_map<uint64_t, int32_t> index{{key(0, 0), 0}};
    std::priority_queue<std::pair<float, int32_t>, std::vector<std::pair<float, int32_t>>, std::greater<>> open;
    open.push({estimate(from.pos), 0});
    for (int32_t expanded = 0; !open.empty() && expanded < maxNodes; ++expanded)
    {
        const int32_t id = open.top().second;
        open.pop();
        const Place place = places[id];
        if (WalkToGoal(world, place.at, goal) >= 0 && legSafe(place.at.pos, goal.pos))
        {
            std::vector<RoutePoint> path{goal};
            for (int32_t p = id; p > 0; p = places[p].parent)
                path.push_back(places[p].at);
            std::reverse(path.begin(), path.end());
            return path;
        }
        for (const auto &step : kSteps)
        {
            const int32_t ix = place.ix + step[0];
            const int32_t iz = place.iz + step[1];
            if (index.contains(key(ix, iz)))
                continue;
            glm::vec3 to = from.pos + glm::vec3(static_cast<float>(ix) * cell, 0.0f, static_cast<float>(iz) * cell);
            to.y = place.at.pos.y;
            const int32_t node = Walk(world, place.at.node, place.at.pos, to);
            if (node < 0 || !legSafe(place.at.pos, to))
                continue;
            const float g = place.g + glm::length(to - place.at.pos);
            index[key(ix, iz)] = static_cast<int32_t>(places.size());
            places.push_back({{to, node}, g, id, ix, iz});
            open.push({g + estimate(to), static_cast<int32_t>(places.size()) - 1});
        }
    }
    return {};
}
} // namespace storm::location
