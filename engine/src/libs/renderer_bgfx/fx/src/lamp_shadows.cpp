#include "storm/fx/lamp_shadows.hpp"
#include "fnv_hash.hpp"
#include "storm/fx/color_lut.hpp"
#include "storm/fx/sun_fit.hpp"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <unordered_map>
#include <utility>

namespace storm::fx
{
LightShape ShapeOf(const Lamp &lamp)
{
    if (const auto *g = lamp.aggregate.get())
        return g->shape;
    return {lamp.range, lamp.intensity, lamp.core, lamp.width};
}

float LampReach(const Lamp &lamp, float level)
{
    const float strongest = std::max({lamp.color[0], lamp.color[1], lamp.color[2]});
    const LightShape shape = ShapeOf(lamp);
    if (!(strongest > 0.0f) || !(shape.range > 0.0f))
        return 0.0f;
    const auto shown = [&](float d) { return strongest * LightFalloffGammaAt(shape, d); };
    if (shown(0.0f) < level)
        return 0.0f;
    // The falloff only falls with the distance.
    float lo = 0.0f, hi = shape.range;
    for (int i = 0; i < 24; ++i)
    {
        const float mid = 0.5f * (lo + hi);
        (shown(mid) >= level ? lo : hi) = mid;
    }
    return hi;
}

LampView LampViewOf(const std::array<float, 16> &view, const std::array<float, 16> &projection, glm::vec3 eye)
{
    LampView v;
    v.eye = eye;
    // The camera's axes are the view matrix's first three columns.
    v.right = glm::normalize(glm::vec3(view[0], view[4], view[8]));
    v.up = glm::normalize(glm::vec3(view[1], view[5], view[9]));
    v.forward = glm::normalize(glm::vec3(view[2], view[6], view[10]));
    v.tan_x = 1.0f / projection[0];
    v.tan_y = 1.0f / projection[5];
    return v;
}

namespace
{
// The share of a sphere on the inner side of a plane at signed distance `inside` from its centre (the volume between
// the parallel slabs, linear: the score only has to grow as more of the light enters).
float SlabShare(float inside, float radius)
{
    return std::clamp((inside + radius) / (2.0f * radius), 0.0f, 1.0f);
}
} // namespace

float LampScore(const Lamp &lamp, float reach, const LampView &view)
{
    const float distance = glm::distance(lamp.position, view.eye);
    if (!(reach > 0.0f) || distance - reach >= view.sight)
        return 0.0f;
    float room = 1.0f;
    if (view.room)
        for (int k = 0; k < 3; ++k)
            room *= std::clamp(
                (std::min(lamp.position[k] + reach, view.hi[k]) - std::max(lamp.position[k] - reach, view.lo[k])) /
                    (2.0f * reach),
                0.0f, 1.0f);
    if (room <= 0.0f)
        return 0.0f;
    // The share of its lit sphere inside the pyramid of the view, as the product of its four sides and the sight.
    const glm::vec3 to = lamp.position - view.eye;
    const float z = glm::dot(to, view.forward), x = glm::dot(to, view.right), y = glm::dot(to, view.up);
    const float side_x = std::sqrt(1.0f + view.tan_x * view.tan_x), side_y = std::sqrt(1.0f + view.tan_y * view.tan_y);
    const float seen = SlabShare((view.tan_x * z - x) / side_x, reach) *
                       SlabShare((view.tan_x * z + x) / side_x, reach) *
                       SlabShare((view.tan_y * z - y) / side_y, reach) *
                       SlabShare((view.tan_y * z + y) / side_y, reach) * SlabShare(view.sight - z, reach);
    // Its light on a plane through it: the strongest channel of its colour (of each member's steady colour for a
    // merged fixture) times the integral of the gamma-space falloff over the disc of its reach.
    float strongest = 0.0f;
    if (const auto *g = lamp.aggregate.get())
        for (uint32_t j = 0; j < g->count; ++j)
        {
            const glm::vec3 &c = lamp.aggregate.snapshot->members[g->first + j].steady;
            strongest += std::max({c[0], c[1], c[2]});
        }
    else
        strongest = std::max({lamp.color[0], lamp.color[1], lamp.color[2]});
    const LightShape shape = ShapeOf(lamp);
    constexpr int kRings = 16;
    float disc = 0.0f;
    for (int i = 0; i < kRings; ++i)
    {
        const float r = (static_cast<float>(i) + 0.5f) * reach / kRings;
        disc += LightFalloffGammaAt(shape, r) * r;
    }
    disc *= glm::two_pi<float>() * reach / kRings;
    const float near = std::max(distance, 0.5f * reach);
    return strongest * disc / (near * near) * room * (kLampOffView + (1.0f - kLampOffView) * seen);
}

LampChoice ChooseLamps(std::span<const float> score, std::span<const int> held, int slots)
{
    LampChoice choice;
    std::vector<int> kept;
    for (const int l : held)
        (score[static_cast<size_t>(l)] > 0.0f ? kept : choice.drop).push_back(l);
    std::vector<int> order;
    for (int l = 0; l < static_cast<int>(score.size()); ++l)
        if (score[static_cast<size_t>(l)] > 0.0f && std::find(held.begin(), held.end(), l) == held.end())
            order.push_back(l);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return score[static_cast<size_t>(a)] > score[static_cast<size_t>(b)]; });
    for (const int l : order)
    {
        if (static_cast<int>(kept.size() + choice.take.size()) < slots)
        {
            choice.take.push_back(l);
            continue;
        }
        if (kept.empty())
            break;
        const auto weakest = std::min_element(kept.begin(), kept.end(), [&](int a, int b) {
            return score[static_cast<size_t>(a)] < score[static_cast<size_t>(b)];
        });
        // The order is by score: no later lamp takes a slot either.
        if (score[static_cast<size_t>(l)] <= kLampTakeOver * score[static_cast<size_t>(*weakest)])
            break;
        choice.drop.push_back(*weakest);
        kept.erase(weakest);
        choice.take.push_back(l);
    }
    return choice;
}

namespace
{
struct Piece
{
    glm::vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    std::vector<uint32_t> triangles;
    // Slim: at most kFixtureSlim across in x or z, at most kFixtureWide in the other, at most kFixtureTall high (a
    // post, an arm, a gallows of both, a candlestick, a chain).
    bool slim() const
    {
        const float x = hi[0] - lo[0], z = hi[2] - lo[2];
        return std::min(x, z) <= kFixtureSlim && std::max(x, z) <= kFixtureWide && hi[1] - lo[1] <= kFixtureTall;
    }
    float across() const
    {
        return std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
    }
    // A dish round the flame: its middle is under it to a tenth of its width.
    bool dish(const glm::vec3 &flame) const
    {
        const glm::vec3 size = hi - lo, off = glm::abs(flame - 0.5f * (lo + hi));
        return std::max(size[0], size[2]) <= kFixtureDish && off[0] <= 0.1f * size[0] && off[2] <= 0.1f * size[2];
    }
    bool touches(const Piece &other, float margin) const
    {
        for (int k = 0; k < 3; ++k)
            if (lo[k] > other.hi[k] + margin || hi[k] < other.lo[k] - margin)
                return false;
        return true;
    }
    bool holds(const glm::vec3 &p, float margin) const
    {
        for (int k = 0; k < 3; ++k)
            if (p[k] < lo[k] - margin || p[k] > hi[k] + margin)
                return false;
        return true;
    }
};

// Metres from `p` to the triangle a, b, c (one without an area: to its edges).
float TriangleDistance(const glm::vec3 &p, const glm::vec3 &a, const glm::vec3 &b, const glm::vec3 &c)
{
    const glm::vec3 normal = glm::cross(b - a, c - a);
    const float area = glm::length(normal);
    const auto inside = [&](const glm::vec3 &from, const glm::vec3 &to) {
        return glm::dot(glm::cross(to - from, p - from), normal) >= 0.0f;
    };
    if (area > 0.0f && inside(a, b) && inside(b, c) && inside(c, a))
        return std::fabs(glm::dot(p - a, normal)) / area;
    const auto edge = [&](const glm::vec3 &from, const glm::vec3 &to) {
        const glm::vec3 d = to - from;
        const float square = glm::dot(d, d);
        const float t = square > 0.0f ? glm::clamp(glm::dot(p - from, d) / square, 0.0f, 1.0f) : 0.0f;
        return glm::distance(p, from + d * t);
    };
    return std::min({edge(a, b), edge(b, c), edge(c, a)});
}

uint32_t Root(std::vector<uint32_t> &parent, uint32_t v)
{
    while (parent[v] != v)
    {
        parent[v] = parent[parent[v]];
        v = parent[v];
    }
    return v;
}
} // namespace

std::vector<Fixture> FindFixtures(std::span<const glm::vec3> positions, std::span<const uint32_t> indices,
                                  std::span<const std::vector<glm::vec3>> flames)
{
    std::vector<Fixture> fixtures(flames.size());
    if (flames.empty() || positions.empty())
        return fixtures;
    // The pieces: triangles joined by shared vertices.
    const size_t triangles = indices.size() / 3;
    std::vector<uint32_t> parent(positions.size());
    for (uint32_t v = 0; v < parent.size(); ++v)
        parent[v] = v;
    const auto valid = [&](size_t t) {
        return indices[3 * t] < positions.size() && indices[3 * t + 1] < positions.size() &&
               indices[3 * t + 2] < positions.size();
    };
    for (size_t t = 0; t < triangles; ++t)
        if (valid(t))
            for (int j = 1; j < 3; ++j)
            {
                const uint32_t a = Root(parent, indices[3 * t]), b = Root(parent, indices[3 * t + j]);
                if (a != b)
                    parent[b] = a;
            }
    // The game's meshes repeat a vertex for each of its normals and texture coordinates: vertices at the same place
    // (to half a millimetre) join too.
    {
        std::unordered_map<uint64_t, uint32_t> at;
        at.reserve(positions.size());
        for (uint32_t v = 0; v < positions.size(); ++v)
        {
            uint64_t key = storm::hash::kFnvOffset;
            for (int k = 0; k < 3; ++k)
                key = storm::hash::fnvRound(
                    key, static_cast<uint64_t>(static_cast<int64_t>(std::lround(positions[v][k] * 2000.0f))));
            const auto [it, inserted] = at.try_emplace(key, v);
            if (inserted)
                continue;
            const uint32_t a = Root(parent, it->second), b = Root(parent, v);
            if (a != b)
                parent[b] = a;
        }
    }
    std::vector<uint32_t> piece_of(positions.size(), UINT32_MAX);
    std::vector<Piece> pieces;
    for (size_t t = 0; t < triangles; ++t)
    {
        if (!valid(t))
            continue;
        uint32_t &id = piece_of[Root(parent, indices[3 * t])];
        if (id == UINT32_MAX)
        {
            id = static_cast<uint32_t>(pieces.size());
            pieces.emplace_back();
        }
        Piece &piece = pieces[id];
        piece.triangles.push_back(static_cast<uint32_t>(t));
        for (int j = 0; j < 3; ++j)
        {
            piece.lo = glm::min(piece.lo, positions[indices[3 * t + j]]);
            piece.hi = glm::max(piece.hi, positions[indices[3 * t + j]]);
        }
    }
    std::vector<uint32_t> slims;
    for (uint32_t p = 0; p < pieces.size(); ++p)
        if (pieces[p].slim())
            slims.push_back(p);
    for (size_t l = 0; l < flames.size(); ++l)
    {
        std::vector<uint32_t> taken;
        glm::vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        const auto take = [&](uint32_t p) {
            taken.push_back(p);
            lo = glm::min(lo, pieces[p].lo);
            hi = glm::max(hi, pieces[p].hi);
        };
        Fixture &fixture = fixtures[l];
        for (uint32_t p = 0; p < pieces.size(); ++p)
        {
            const Piece &piece = pieces[p];
            const bool slim = piece.slim();
            if (std::any_of(flames[l].begin(), flames[l].end(), [&](const glm::vec3 &flame) {
                    return (piece.across() <= kFixtureEnclosing && piece.holds(flame, kFixtureEnclose)) ||
                           (slim && piece.holds(flame, kFixtureTouch));
                }))
                take(p);
            else if (!slim)
                for (const glm::vec3 &flame : flames[l])
                    if (!piece.dish(flame) && piece.holds(flame, std::min(fixture.clear, kFixtureTouch)))
                        for (const uint32_t t : piece.triangles)
                            fixture.clear = std::min(fixture.clear, TriangleDistance(flame, positions[indices[3 * t]],
                                                                                     positions[indices[3 * t + 1]],
                                                                                     positions[indices[3 * t + 2]]));
        }
        // What carries it: slim pieces touching it (a post, an arm, a chain), while the fixture stays within its size.
        for (bool grew = !taken.empty(); grew;)
        {
            grew = false;
            for (const uint32_t p : slims)
            {
                const Piece &piece = pieces[p];
                if (std::find(taken.begin(), taken.end(), p) != taken.end())
                    continue;
                const bool stays = std::max(hi[0], piece.hi[0]) - std::min(lo[0], piece.lo[0]) <= kFixtureWide &&
                                   std::max(hi[2], piece.hi[2]) - std::min(lo[2], piece.lo[2]) <= kFixtureWide &&
                                   std::max(hi[1], piece.hi[1]) - std::min(lo[1], piece.lo[1]) <= kFixtureTall;
                if (stays && std::any_of(taken.begin(), taken.end(),
                                         [&](uint32_t t) { return pieces[t].touches(piece, kFixtureGap); }))
                {
                    take(p);
                    grew = true;
                }
            }
        }
        fixture.pieces = static_cast<int>(taken.size());
        for (const uint32_t p : taken)
            fixture.triangles.insert(fixture.triangles.end(), pieces[p].triangles.begin(), pieces[p].triangles.end());
        std::sort(fixture.triangles.begin(), fixture.triangles.end());
        if (!taken.empty())
        {
            fixture.lo = lo;
            fixture.hi = hi;
        }
    }
    return fixtures;
}

namespace
{
// Metres a surface's own cell may lie behind it, and a lit point before it.
constexpr float kSightMargin = 0.05f;
} // namespace

LampSight SeeFromLamp(const Occluders &still, glm::vec3 position, float radius, std::span<const uint32_t> ignore)
{
    constexpr int n = kLampSightFace;
    LampSight sight;
    sight.position = position;
    std::array<float, 6 * n * n> far{};
    int point = 0;
    for (int face = 0; face < 6; ++face)
    {
        const CubeFace &axes = CubeFaces()[static_cast<size_t>(face)];
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const glm::vec3 dir =
                    glm::normalize(axes.forward + axes.right * ((2.0f * static_cast<float>(x) + 1.0f) / n - 1.0f) +
                                   axes.up * ((2.0f * static_cast<float>(y) + 1.0f) / n - 1.0f));
                // From the faces' near plane on, as they see it: a flame just under a surface shines through it.
                const auto hit = still.Closest(position + dir * kLampShadowNear, dir, radius, ignore);
                const float end = hit ? kLampShadowNear + hit->t : radius;
                far[static_cast<size_t>((face * n + y) * n + x)] = end;
                if (x % (n / 2) == n / 4 && y % (n / 2) == n / 4)
                    sight.lit[static_cast<size_t>(point++)] =
                        position + dir * (hit ? std::max(end - kSightMargin, 0.0f) : 0.5f * radius);
            }
    }
    sight.lit[static_cast<size_t>(point)] = position;
    for (int face = 0; face < 6; ++face)
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                float most = 0.0f;
                for (int v = std::max(y - 1, 0); v <= std::min(y + 1, n - 1); ++v)
                    for (int u = std::max(x - 1, 0); u <= std::min(x + 1, n - 1); ++u)
                        most = std::max(most, far[static_cast<size_t>((face * n + v) * n + u)]);
                sight.far[static_cast<size_t>((face * n + y) * n + x)] = most;
            }
    return sight;
}

bool LightGetsTo(const LampSight &sight, glm::vec3 lo, glm::vec3 hi)
{
    constexpr int n = kLampSightFace;
    const float nearest = glm::distance(sight.position, glm::clamp(sight.position, lo, hi)) - kSightMargin;
    // Around the lamp the box is wider than what its points below tell.
    if (nearest < 0.5f)
        return true;
    for (int k = 0; k < 27; ++k)
    {
        const glm::vec3 part{static_cast<float>(k % 3), static_cast<float>(k / 3 % 3), static_cast<float>(k / 9)};
        const glm::vec3 to = lo + (hi - lo) * (0.5f * part) - sight.position;
        const glm::vec3 size = glm::abs(to);
        const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
        const int face = 2 * axis + (to[axis] < 0.0f ? 1 : 0);
        const CubeFace &axes = CubeFaces()[static_cast<size_t>(face)];
        const auto texel = [&](const glm::vec3 &along) {
            return std::clamp(static_cast<int>((glm::dot(to, along) / size[axis] + 1.0f) * 0.5f * n), 0, n - 1);
        };
        if (sight.far[static_cast<size_t>((face * n + texel(axes.up)) * n + texel(axes.right))] >= nearest)
            return true;
    }
    return false;
}

LampGrid BuildLampGrid(std::span<const Lamp> lamps, std::span<const float> reach_of, glm::vec3 lo, glm::vec3 hi,
                       float cell, int max_cells_xz, int max_cells_y, std::span<const LampSight *const> sight)
{
    LampGrid grid;
    grid.lo = lo;
    int n[3];
    for (int k = 0; k < 3; ++k)
    {
        const float extent = std::max(hi[k] - lo[k], cell);
        const int limit = k == 1 ? max_cells_y : max_cells_xz;
        n[k] = std::clamp(static_cast<int>(std::ceil(extent / cell)), 1, limit);
        grid.cell[k] = extent / static_cast<float>(n[k]);
    }
    grid.nx = n[0];
    grid.ny = n[1];
    grid.nz = n[2];
    grid.rgba.assign(static_cast<size_t>(2 * grid.nx) * grid.ny * grid.nz * 4, 0);
    // The strongest lamps of each cell, by score, then by number; how many reach it.
    struct Cell
    {
        std::array<float, kLampGridCapacity> score;
        std::array<uint8_t, kLampGridCapacity> lamp;
        int count = 0;
    };
    std::vector<Cell> cells(static_cast<size_t>(grid.nx) * grid.ny * grid.nz);
    const auto corner = [&](int x, int y, int z) { return lo + grid.cell * glm::vec3(x, y, z); };
    std::array<std::vector<float>, 3> square; // per axis and cell: the squared distance from the lamp to the cell
    for (int i = 0; i < static_cast<int>(lamps.size()) && i < 255; ++i)
    {
        const Lamp &lamp = lamps[i];
        // The point of the cell nearest to the lamp: inside its radius = the lamp reaches the cell.
        const float radius = std::min(lamp.range, reach_of[i]);
        if (!(radius > 0.0f))
            continue;
        const LampSight *const shines = i < static_cast<int>(sight.size()) ? sight[i] : nullptr;
        int first[3], last[3];
        for (int k = 0; k < 3; ++k)
        {
            square[k].resize(n[k]);
            first[k] = n[k];
            last[k] = -1;
            for (int c = 0; c < n[k]; ++c)
            {
                const float a = corner(c, c, c)[k], at = lamp.position[k];
                const float d = at - glm::clamp(at, a, a + grid.cell[k]);
                square[k][c] = d * d;
                if (std::sqrt(square[k][c]) < radius)
                {
                    first[k] = std::min(first[k], c);
                    last[k] = c;
                }
            }
        }
        for (int z = first[2]; z <= last[2]; ++z)
            for (int y = first[1]; y <= last[1]; ++y)
                for (int x = first[0]; x <= last[0]; ++x)
                {
                    const float distance = std::sqrt(square[0][x] + square[1][y] + square[2][z]);
                    if (distance >= radius)
                        continue;
                    const glm::vec3 a = corner(x, y, z);
                    float score = 0.0f;
                    if (const auto *g = lamp.aggregate.get())
                    {
                        for (uint32_t j = 0; j < g->count; ++j)
                        {
                            const auto &m = lamp.aggregate.snapshot->members[g->first + j];
                            const glm::vec3 at = glm::clamp(m.position, a, a + grid.cell);
                            score += glm::dot(m.steady, kLumaRec601) *
                                     LightFalloffGammaAt(g->shape, glm::distance(at, m.position));
                        }
                    }
                    else
                        score = glm::dot(lamp.color, kLumaRec601) * LightFalloffGammaAt(ShapeOf(lamp), distance);
                    if (!(score > 0.0f))
                        continue;
                    // It stays in the cell: a baked surface in its shadow gives back what its colours hold of the lamp.
                    if (shines && (shines->seen == 0 || !LightGetsTo(*shines, a, a + grid.cell)))
                        score *= kLampUnseen;
                    Cell &cell = cells[(static_cast<size_t>(z) * grid.ny + y) * grid.nx + x];
                    int at = std::min(cell.count++, kLampGridCapacity);
                    for (; at > 0 && cell.score[at - 1] < score; --at)
                        if (at < kLampGridCapacity)
                        {
                            cell.score[at] = cell.score[at - 1];
                            cell.lamp[at] = cell.lamp[at - 1];
                        }
                    if (at < kLampGridCapacity)
                    {
                        cell.score[at] = score;
                        cell.lamp[at] = static_cast<uint8_t>(i + 1);
                    }
                }
    }
    for (size_t c = 0; c < cells.size(); ++c)
    {
        const Cell &cell = cells[c];
        grid.max_lamps = std::max(grid.max_lamps, cell.count);
        if (cell.count > kLampGridCapacity)
            ++grid.overflow_cells;
        const size_t texel = c / grid.nx * (2 * grid.nx) + c % grid.nx;
        for (int j = 0; j < kLampGridCapacity && j < cell.count; ++j)
            grid.rgba[(texel + (j / 4) * grid.nx) * 4 + j % 4] = cell.lamp[j];
    }
    return grid;
}

RoomLight BuildRoomLight(std::span<const glm::vec3> positions, std::span<const uint32_t> colors,
                         std::span<const uint32_t> indices, glm::vec3 lo, glm::vec3 hi, float cell, float cell_y,
                         int max_cells_xz, int max_cells_y)
{
    RoomLight room;
    room.lo = lo;
    int n[3];
    for (int k = 0; k < 3; ++k)
    {
        const float size = k == 1 ? cell_y : cell;
        const float extent = std::max(hi[k] - lo[k], size);
        n[k] = std::clamp(static_cast<int>(std::ceil(extent / size)), 1, k == 1 ? max_cells_y : max_cells_xz);
        room.cell[k] = extent / static_cast<float>(n[k]);
    }
    room.nx = n[0];
    room.ny = n[1];
    room.nz = n[2];
    const size_t cells = static_cast<size_t>(n[0]) * n[1] * n[2];
    std::vector<glm::vec4> sum(cells, glm::vec4{0.0f}); // rgb * area, area
    const auto channel = [](uint32_t c, int shift) { return static_cast<float>((c >> shift) & 255u); };
    for (size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        const uint32_t i0 = indices[t], i1 = indices[t + 1], i2 = indices[t + 2];
        if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size() ||
            std::max({i0, i1, i2}) >= colors.size())
            continue;
        const glm::vec3 &a = positions[i0], &b = positions[i1], &c = positions[i2];
        const glm::vec3 cr = glm::cross(b - a, c - a);
        const float area = 0.5f * glm::length(cr);
        if (area <= 0.0f)
            continue;
        // Level surfaces at full weight, the others at a fifth (whichever way the triangle is wound).
        const float level = std::fabs(cr[1]) > 0.7f * 2.0f * area ? 1.0f : 0.2f;
        // A point every quarter of a square metre (the floors are a few huge triangles), spread evenly over the
        // triangle.
        const int points = std::clamp(static_cast<int>(std::ceil(area * 4.0f)), 1, 1024);
        for (int s = 0; s < points; ++s)
        {
            // The R2 low-discrepancy sequence, folded into the triangle.
            float u = std::fmod(0.5f + 0.7548776662f * static_cast<float>(s), 1.0f);
            float v = std::fmod(0.5f + 0.5698402910f * static_cast<float>(s), 1.0f);
            if (u + v > 1.0f)
            {
                u = 1.0f - u;
                v = 1.0f - v;
            }
            const float w = 1.0f - u - v;
            int index[3];
            bool inside = true;
            for (int k = 0; k < 3; ++k)
            {
                const float p = a[k] * w + b[k] * u + c[k] * v;
                index[k] = static_cast<int>(std::floor((p - lo[k]) / room.cell[k]));
                inside &= index[k] >= 0 && index[k] < n[k];
            }
            if (!inside)
                continue;
            glm::vec4 &into = sum[(static_cast<size_t>(index[2]) * n[1] + index[1]) * n[0] + index[0]];
            const float share = level * area / static_cast<float>(points);
            for (int ch = 0; ch < 3; ++ch) // r, g, b
            {
                const int shift = 16 - 8 * ch;
                into[ch] += share * (channel(colors[i0], shift) * w + channel(colors[i1], shift) * u +
                                     channel(colors[i2], shift) * v);
            }
            into[3] += share;
        }
    }
    // Cells without a surface take the mean of the neighbours that have one, layer by layer outwards; then every cell
    // is averaged with its neighbours on its own storey, so the light changes over metres, not at a cell's edge.
    std::vector<glm::vec3> light(cells, {0.0f, 0.0f, 0.0f});
    std::vector<uint8_t> known(cells, 0);
    size_t unknown = 0;
    for (size_t i = 0; i < cells; ++i)
        if (sum[i][3] > 0.0f)
        {
            light[i] = glm::vec3(sum[i]) / sum[i][3];
            known[i] = 1;
        }
        else
            ++unknown;
    if (unknown == cells)
        return {}; // no surface in the box: no room light
    const auto at = [&](int x, int y, int z) { return (static_cast<size_t>(z) * n[1] + y) * n[0] + x; };
    const auto neighbours = [&](int x, int y, int z, const std::vector<uint8_t> &mask, bool self, glm::vec3 &mean) {
        int count = 0;
        mean = {0.0f, 0.0f, 0.0f};
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int qx = x + dx, qy = y + dy, qz = z + dz;
                    if ((!self && dx == 0 && dy == 0 && dz == 0) || (self && dy != 0) || qx < 0 || qy < 0 || qz < 0 ||
                        qx >= n[0] || qy >= n[1] || qz >= n[2] || !mask[at(qx, qy, qz)])
                        continue;
                    mean += light[at(qx, qy, qz)];
                    ++count;
                }
        if (count)
            mean /= static_cast<float>(count);
        return count;
    };
    while (unknown > 0)
    {
        std::vector<uint8_t> next = known;
        std::vector<glm::vec3> filled = light;
        for (int z = 0; z < n[2]; ++z)
            for (int y = 0; y < n[1]; ++y)
                for (int x = 0; x < n[0]; ++x)
                    if (glm::vec3 mean; !known[at(x, y, z)] && neighbours(x, y, z, known, false, mean) > 0)
                    {
                        filled[at(x, y, z)] = mean;
                        next[at(x, y, z)] = 1;
                        --unknown;
                    }
        known = std::move(next);
        light = std::move(filled);
    }
    room.rgba.assign(cells * 4, 255);
    for (int z = 0; z < n[2]; ++z)
        for (int y = 0; y < n[1]; ++y)
            for (int x = 0; x < n[0]; ++x)
            {
                glm::vec3 mean;
                neighbours(x, y, z, known, true, mean);
                for (int ch = 0; ch < 3; ++ch)
                    room.rgba[at(x, y, z) * 4 + ch] = static_cast<uint8_t>(std::clamp(mean[ch] + 0.5f, 0.0f, 255.0f));
            }
    return room;
}

TriangleGrid BuildTriangleGrid(std::span<const glm::vec3> positions, std::span<const uint32_t> indices, float cell)
{
    TriangleGrid grid;
    grid.count = indices.size() / 3;
    grid.box.resize(grid.count);
    glm::vec3 lo{0.0f, 0.0f, 0.0f}, hi{0.0f, 0.0f, 0.0f};
    bool any = false;
    std::vector<std::array<glm::vec3, 2>> &box = grid.box;
    for (size_t t = 0; t < grid.count; ++t)
    {
        const uint32_t i0 = indices[3 * t], i1 = indices[3 * t + 1], i2 = indices[3 * t + 2];
        if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size())
        {
            box[t] = {glm::vec3{1.0f, 1.0f, 1.0f}, glm::vec3{-1.0f, -1.0f, -1.0f}}; // never found
            continue;
        }
        const glm::vec3 &a = positions[i0], &b = positions[i1], &c = positions[i2];
        box[t] = {glm::min(a, glm::min(b, c)), glm::max(a, glm::max(b, c))};
        lo = any ? glm::min(lo, box[t][0]) : box[t][0];
        hi = any ? glm::max(hi, box[t][1]) : box[t][1];
        any = true;
    }
    grid.lo = lo;
    for (int k = 0; k < 3; ++k)
    {
        const float extent = std::max(hi[k] - lo[k], cell);
        grid.size[k] = std::clamp(static_cast<int>(std::ceil(extent / cell)), 1, kTriangleGridCells);
        grid.cell[k] = extent / static_cast<float>(grid.size[k]);
    }
    const size_t cells = static_cast<size_t>(grid.size[0]) * grid.size[1] * grid.size[2];
    const auto range = [&](size_t t, int k, int &from, int &to) {
        from = std::clamp(static_cast<int>(std::floor((box[t][0][k] - lo[k]) / grid.cell[k])), 0, grid.size[k] - 1);
        to = std::clamp(static_cast<int>(std::floor((box[t][1][k] - lo[k]) / grid.cell[k])), 0, grid.size[k] - 1);
    };
    // Two passes: count the triangles of every cell, then fill the lists.
    grid.first.assign(cells + 1, 0);
    for (int pass = 0; pass < 2; ++pass)
    {
        for (size_t t = 0; t < grid.count; ++t)
        {
            if (box[t][0][0] > box[t][1][0])
                continue;
            int x0, x1, y0, y1, z0, z1;
            range(t, 0, x0, x1);
            range(t, 1, y0, y1);
            range(t, 2, z0, z1);
            for (int z = z0; z <= z1; ++z)
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        const size_t c = (static_cast<size_t>(z) * grid.size[1] + y) * grid.size[0] + x;
                        if (pass == 0)
                            ++grid.first[c + 1];
                        else
                            grid.triangles[grid.first[c]++] = static_cast<uint32_t>(t);
                    }
        }
        if (pass == 0)
        {
            for (size_t c = 0; c < cells; ++c)
                grid.first[c + 1] += grid.first[c];
            grid.triangles.resize(grid.first[cells]);
        }
        else
        {
            // The fill moved every start to its cell's end: shift them back.
            for (size_t c = cells; c > 0; --c)
                grid.first[c] = grid.first[c - 1];
            grid.first[0] = 0;
        }
    }
    return grid;
}

void TrianglesInSphere(const TriangleGrid &grid, std::span<const uint32_t> indices, glm::vec3 center, float radius,
                       std::vector<uint32_t> &out, std::vector<uint32_t> &seen, std::span<const uint32_t> skip)
{
    if (grid.count == 0)
        return;
    int from[3], to[3];
    for (int k = 0; k < 3; ++k)
    {
        if (center[k] + radius < grid.lo[k] ||
            center[k] - radius > grid.lo[k] + grid.cell[k] * static_cast<float>(grid.size[k]))
            return;
        from[k] = std::clamp(static_cast<int>(std::floor((center[k] - radius - grid.lo[k]) / grid.cell[k])), 0,
                             grid.size[k] - 1);
        to[k] = std::clamp(static_cast<int>(std::floor((center[k] + radius - grid.lo[k]) / grid.cell[k])), 0,
                           grid.size[k] - 1);
    }
    // A triangle is listed in every cell its box touches: `seen` marks the ones already taken (one bit each).
    seen.assign((grid.count + 31) / 32, 0);
    std::vector<uint32_t> found;
    for (int z = from[2]; z <= to[2]; ++z)
        for (int y = from[1]; y <= to[1]; ++y)
            for (int x = from[0]; x <= to[0]; ++x)
            {
                const size_t c = (static_cast<size_t>(z) * grid.size[1] + y) * grid.size[0] + x;
                for (uint32_t i = grid.first[c]; i < grid.first[c + 1]; ++i)
                {
                    const uint32_t t = grid.triangles[i];
                    if (seen[t / 32] & (1u << (t % 32)))
                        continue;
                    seen[t / 32] |= 1u << (t % 32);
                    // The point of the triangle's box nearest to the lamp: inside the lamp's radius?
                    float d2 = 0.0f;
                    for (int k = 0; k < 3; ++k)
                    {
                        const float nearest = std::clamp(center[k], grid.box[t][0][k], grid.box[t][1][k]);
                        d2 += (nearest - center[k]) * (nearest - center[k]);
                    }
                    if (d2 <= radius * radius && !std::binary_search(skip.begin(), skip.end(), t))
                        found.push_back(t);
                }
            }
    std::sort(found.begin(), found.end()); // the order of `indices`: the same list whatever the cells' order
    for (const uint32_t t : found)
        out.insert(out.end(), {indices[3 * t], indices[3 * t + 1], indices[3 * t + 2]});
}

const std::array<CubeFace, 6> &CubeFaces()
{
    static const std::array<CubeFace, 6> faces = {{
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
        {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
        {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
        {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    }};
    return faces;
}

std::array<float, 16> LampFaceViewProj(glm::vec3 position, int face, float far_plane)
{
    const CubeFace &f = CubeFaces()[face];
    const float n = kLampShadowNear, far = std::max(far_plane, n * 2.0f);
    const float s = 1.0f / kLampFaceGuard;
    const float a = far / (far - n), b = -far * n / (far - n);
    // view (row-vector): v = (dot(p - pos, right), dot(p - pos, up), dot(p - pos, forward)); projection:
    // x = v.x * s, y = v.y * s, z = v.z * a + b, w = v.z
    std::array<float, 16> m{};
    const glm::vec3 rows[3] = {f.right, f.up, f.forward};
    for (int i = 0; i < 3; ++i) // world axis i
    {
        m[i * 4 + 0] = rows[0][i] * s;
        m[i * 4 + 1] = rows[1][i] * s;
        m[i * 4 + 2] = rows[2][i] * a;
        m[i * 4 + 3] = rows[2][i];
    }
    const float tx = -glm::dot(position, f.right), ty = -glm::dot(position, f.up), tz = -glm::dot(position, f.forward);
    m[12] = tx * s;
    m[13] = ty * s;
    m[14] = tz * a + b;
    m[15] = tz;
    return m;
}

bool SphereInLampFace(glm::vec3 lamp, int face, glm::vec3 center, float radius)
{
    const CubeFace &f = CubeFaces()[face];
    const glm::vec3 c = center - lamp;
    const float z = glm::dot(c, f.forward);
    if (z < -radius)
        return false;
    // Side planes of the pyramid |x| <= g z, |y| <= g z (g: the guard band), normals (±1, 0, -g) / sqrt(1 + g²).
    const float g = kLampFaceGuard, norm = std::sqrt(1.0f + g * g);
    const float x = glm::dot(c, f.right), y = glm::dot(c, f.up);
    return (x - g * z) / norm <= radius && (-x - g * z) / norm <= radius && (y - g * z) / norm <= radius &&
           (-y - g * z) / norm <= radius;
}

void SplitByLampFace(std::span<const glm::vec3> positions, std::span<const uint32_t> triangles, glm::vec3 lamp,
                     float holder, LampFaceLists &out)
{
    std::array<std::vector<uint32_t>, 12> lists;
    for (size_t t = 0; t + 2 < triangles.size(); t += 3)
    {
        const glm::vec3 &a = positions[triangles[t]], &b = positions[triangles[t + 1]],
                        &c = positions[triangles[t + 2]];
        const glm::vec3 lo = glm::min(a, glm::min(b, c)), hi = glm::max(a, glm::max(b, c));
        const glm::vec3 center = 0.5f * (lo + hi);
        const float radius = glm::length(0.5f * (hi - lo));
        // The box's nearest point to the lamp within the holder sphere: some fragment may lie inside it.
        const glm::vec3 gap = glm::clamp(lamp, lo, hi) - lamp;
        const int near = glm::dot(gap, gap) < holder * holder ? 1 : 0;
        for (int face = 0; face < 6; ++face)
            if (SphereInLampFace(lamp, face, center, radius))
                lists[face * 2 + near].insert(lists[face * 2 + near].end(),
                                              {triangles[t], triangles[t + 1], triangles[t + 2]});
    }
    out.indices.clear();
    for (size_t k = 0; k < lists.size(); ++k)
    {
        out.first[k] = static_cast<uint32_t>(out.indices.size());
        out.indices.insert(out.indices.end(), lists[k].begin(), lists[k].end());
    }
    out.first[12] = static_cast<uint32_t>(out.indices.size());
}

AtlasTile LampAtlasTile(int slot, int face, int columns, int rows)
{
    const int tile = slot * 6 + face;
    const float sx = 1.0f / static_cast<float>(columns), sy = 1.0f / static_cast<float>(rows);
    return {static_cast<float>(tile % columns) * sx, static_cast<float>(tile / columns) * sy, sx, sy};
}

std::array<float, 16> TileClip(const AtlasTile &t)
{
    std::array<float, 16> m{};
    m[0] = t.sx;
    m[5] = t.sy;
    m[10] = 1.0f;
    m[12] = 2.0f * t.x0 + t.sx - 1.0f;
    m[13] = 1.0f - 2.0f * t.y0 - t.sy;
    m[15] = 1.0f;
    return m;
}

LampFaceSample LampFaceCoord(glm::vec3 lamp, glm::vec3 point, int slot, int columns, int rows)
{
    const glm::vec3 l = point - lamp;
    const float ax = std::fabs(l[0]), ay = std::fabs(l[1]), az = std::fabs(l[2]);
    int face;
    if (ax >= ay && ax >= az)
        face = l[0] >= 0.0f ? 0 : 1;
    else if (ay >= az)
        face = l[1] >= 0.0f ? 2 : 3;
    else
        face = l[2] >= 0.0f ? 4 : 5;
    const CubeFace &f = CubeFaces()[face];
    const float major = glm::dot(l, f.forward);
    const float s = 1.0f / kLampFaceGuard;
    const float u = glm::dot(l, f.right) / major * s, v = glm::dot(l, f.up) / major * s;
    const AtlasTile tile = LampAtlasTile(slot, face, columns, rows);
    return {face, tile.x0 + (u * 0.5f + 0.5f) * tile.sx, tile.y0 + (0.5f - v * 0.5f) * tile.sy};
}

float LampFaceDepth(float major, float far_plane)
{
    const float n = kLampShadowNear, far = std::max(far_plane, n * 2.0f);
    return far / (far - n) * (1.0f - n / major);
}

float LampCasterDistance(float clip_x, float clip_y, float clip_w)
{
    // clip x / w = (distance along right) / (distance along the face axis) / guard, the same for y; w = that axis.
    const float x = clip_x / clip_w * kLampFaceGuard, y = clip_y / clip_w * kLampFaceGuard;
    return clip_w * std::sqrt(1.0f + x * x + y * y);
}

} // namespace storm::fx
