#include "painted_ground.hpp"

#include "road_strip.hpp"

#include <sha256.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>

namespace storm::geometry::painted_ground
{
namespace
{
using render::PaintedVertex;
using Weights = std::array<uint8_t, scene_data::kPaintSlots>; // of 255, by slot

constexpr double kOnLine = 1e-5;        // metres: a point this near a cutting line lies on it
constexpr double kSamePoint = 1e-4;     // metres: cut points this near are one
constexpr double kLeastArea = 1e-6;     // square metres a road covers of a triangle to cut it
constexpr double kRoadReach = 2.0;      // metres of height between a road and the ground that carries it (the game's)
constexpr double kCell = 4.0;           // metres of the grids' cells
constexpr size_t kPartVertices = 65535; // 16-bit indices

template <typename T> void AddLittleEndian(std::vector<uint8_t> &out, T value)
{
    for (size_t i = 0; i < sizeof(T); ++i)
        out.push_back(uint8_t(value >> (8 * i)));
}

int64_t CellKey(int x, int z)
{
    return int64_t(uint64_t(uint32_t(x)) << 32 | uint32_t(z));
}
int CellOf(double v)
{
    return int(std::floor(v / kCell));
}
template <typename F> void EachCell(glm::dvec2 low, glm::dvec2 high, F &&visit)
{
    for (int x = CellOf(low.x); x <= CellOf(high.x); ++x)
        for (int z = CellOf(low.y); z <= CellOf(high.y); ++z)
            visit(CellKey(x, z));
}

// The weights of every vertex by slot; the problem where they are no painting.
std::string SlotWeights(const Input &input, std::vector<Weights> &out)
{
    const auto &palettes = input.surface->palettes;
    if (palettes.empty() || palettes.back().end != input.vertices.size())
        return "its palettes cover " + std::to_string(palettes.empty() ? 0 : palettes.back().end) + " of its " +
               std::to_string(input.vertices.size()) + " vertices";
    out.assign(input.vertices.size(), {});
    size_t v = 0;
    for (const scene_data::PaintPalette &palette : palettes)
        for (; v < palette.end; ++v)
        {
            int sum = 0;
            for (size_t i = 0; i < palette.count; ++i)
            {
                out[v][palette.slots[i]] = input.vertices[v].weights[i];
                sum += input.vertices[v].weights[i];
            }
            if (sum != 255)
                return "the weights of vertex " + std::to_string(v) + " sum to " + std::to_string(sum) + ", not 255";
        }
    Sha256 digest;
    digest.Add({reinterpret_cast<const uint8_t *>(out.data()), out.size() * sizeof(Weights)});
    if (digest.Finish() != input.surface->weight_hash)
        return "its weights are not the painting's (WeightHash)";
    // An unused slot's share is the first slot's, as the game gives it.
    for (Weights &weights : out)
        for (size_t slot = 1; slot < weights.size(); ++slot)
            if (weights[slot] && input.layers[slot] == kNoLayer)
            {
                weights[0] = uint8_t(weights[0] + weights[slot]);
                weights[slot] = 0;
            }
    return {};
}

// A convex piece of a ground triangle seen from above, with the roads that cover it.
struct Piece
{
    std::vector<glm::dvec2> points;
    int top = -1, under = -1; // road triangles
};

double Area(const std::vector<glm::dvec2> &points)
{
    double area = 0.0;
    for (size_t i = 2; i < points.size(); ++i)
        area += Cross(points[i - 1] - points[0], points[i] - points[0]);
    return 0.5 * std::abs(area);
}

glm::dvec2 Middle(const std::vector<glm::dvec2> &points)
{
    glm::dvec2 sum(0.0);
    for (const glm::dvec2 &p : points)
        sum += p;
    return sum / double(points.size());
}

// Splits a convex polygon along the line through a and b into its left and right part.
void Split(const std::vector<glm::dvec2> &points, glm::dvec2 a, glm::dvec2 b, std::vector<glm::dvec2> &left,
           std::vector<glm::dvec2> &right)
{
    left.clear();
    right.clear();
    const glm::dvec2 way = (b - a) / glm::distance(a, b);
    const auto distance = [&](glm::dvec2 p) {
        const double d = Cross(way, p - a);
        return std::abs(d) < kOnLine ? 0.0 : d;
    };
    for (size_t i = 0; i < points.size(); ++i)
    {
        const glm::dvec2 p = points[i], q = points[(i + 1) % points.size()];
        const double dp = distance(p), dq = distance(q);
        if (dp >= 0.0)
            left.push_back(p);
        if (dp <= 0.0)
            right.push_back(p);
        if (dp * dq < 0.0)
        {
            const glm::dvec2 cut = p + (q - p) * (dp / (dp - dq));
            left.push_back(cut);
            right.push_back(cut);
        }
    }
}

glm::dvec3 Barycentric(glm::dvec2 p, glm::dvec2 a, glm::dvec2 b, glm::dvec2 c)
{
    const double area = Cross(b - a, c - a);
    const double v = Cross(p - a, c - a) / area, w = Cross(b - a, p - a) / area;
    return {1.0 - v - w, v, w};
}

// The roads as triangles seen from above, found by the grid.
class RoadMap
{
  public:
    explicit RoadMap(std::span<const scene_data::RoadPath> roads)
    {
        for (size_t r = 0; r < roads.size(); ++r)
            for (const RoadTriangle &triangle : RoadStrip(roads[r]))
            {
                EachCell(glm::min(glm::min(triangle.at[0], triangle.at[1]), triangle.at[2]),
                         glm::max(glm::max(triangle.at[0], triangle.at[1]), triangle.at[2]),
                         [&](int64_t cell) { grid_[cell].push_back(int(triangles_.size())); });
                triangles_.push_back(triangle);
                road_.push_back(int(r));
            }
    }

    const RoadTriangle &triangle(int i) const
    {
        return triangles_[size_t(i)];
    }
    int road(int i) const
    {
        return road_[size_t(i)];
    }

    // The ground triangle in pieces, each wholly under its roads or under none; empty: no road touches it.
    std::vector<Piece> Cut(const std::array<glm::dvec3, 3> &ground)
    {
        const std::array<glm::dvec2, 3> at{glm::dvec2(ground[0].x, ground[0].z), glm::dvec2(ground[1].x, ground[1].z),
                                           glm::dvec2(ground[2].x, ground[2].z)};
        if (0.5 * std::abs(Cross(at[1] - at[0], at[2] - at[0])) < kLeastArea)
            return {}; // upright: a road cannot lie on it
        near_.clear();
        EachCell(glm::min(glm::min(at[0], at[1]), at[2]), glm::max(glm::max(at[0], at[1]), at[2]), [&](int64_t cell) {
            if (const auto found = grid_.find(cell); found != grid_.end())
                near_.insert(near_.end(), found->second.begin(), found->second.end());
        });
        std::ranges::sort(near_); // the roads' order: an earlier one lies on top
        near_.erase(std::unique(near_.begin(), near_.end()), near_.end());
        std::vector<Piece> pieces{{{at[0], at[1], at[2]}}};
        for (const int candidate : near_)
        {
            const RoadTriangle &road = triangles_[size_t(candidate)];
            for (size_t i = 0, count = pieces.size(); i < count; ++i)
            {
                if (pieces[i].under >= 0 ||
                    (pieces[i].top >= 0 && road_[size_t(pieces[i].top)] == road_[size_t(candidate)]))
                    continue;
                std::vector<glm::dvec2> inside = pieces[i].points, left, right;
                std::vector<std::vector<glm::dvec2>> outside;
                for (size_t e = 0; e < 3 && inside.size() >= 3; ++e)
                {
                    Split(inside, road.at[e], road.at[(e + 1) % 3], left, right);
                    if (right.size() >= 3 && Area(right) > 0.0)
                        outside.push_back(right);
                    inside = left;
                }
                if (inside.size() < 3 || Area(inside) < kLeastArea)
                    continue;
                const glm::dvec2 middle = Middle(inside);
                const glm::dvec3 g = Barycentric(middle, at[0], at[1], at[2]);
                const glm::dvec3 r = Barycentric(middle, road.at[0], road.at[1], road.at[2]);
                if (std::abs(g.x * ground[0].y + g.y * ground[1].y + g.z * ground[2].y - r.x * road.height[0] -
                             r.y * road.height[1] - r.z * road.height[2]) > kRoadReach)
                    continue;
                const Piece whole = pieces[i];
                for (std::vector<glm::dvec2> &points : outside)
                    pieces.push_back({std::move(points), whole.top, whole.under});
                pieces[i].points = std::move(inside);
                (whole.top < 0 ? pieces[i].top : pieces[i].under) = candidate;
            }
        }
        if (pieces.size() == 1 && pieces[0].top < 0)
            return {};
        return pieces;
    }

  private:
    std::vector<RoadTriangle> triangles_;
    std::vector<int> road_;
    std::unordered_map<int64_t, std::vector<int>> grid_;
    std::vector<int> near_;
};

// The points the cuts made, one for all that meet in it.
class CutPoints
{
  public:
    glm::dvec3 Weld(const glm::dvec3 &p)
    {
        const glm::dvec2 at(p.x, p.z);
        for (const int i : Near(at - kSamePoint, at + kSamePoint))
            if (glm::distance(points_[size_t(i)], p) < kSamePoint)
                return points_[size_t(i)];
        grid_[CellKey(CellOf(p.x), CellOf(p.z))].push_back(int(points_.size()));
        points_.push_back(p);
        return p;
    }

    // Those inside the edge a..b, from a to b.
    std::vector<glm::dvec3> Along(const glm::dvec3 &a, const glm::dvec3 &b)
    {
        std::vector<std::pair<double, glm::dvec3>> found;
        const glm::dvec3 way = b - a;
        const double length = glm::length(way);
        if (length <= 2.0 * kSamePoint)
            return {};
        const glm::dvec2 pa(a.x, a.z), pb(b.x, b.z);
        for (const int i : Near(glm::min(pa, pb) - kSamePoint, glm::max(pa, pb) + kSamePoint))
        {
            const glm::dvec3 &p = points_[size_t(i)];
            const double along = glm::dot(p - a, way) / length;
            if (along > kSamePoint && along < length - kSamePoint &&
                glm::distance(p, a + way * (along / length)) < 2.0 * kSamePoint)
                found.emplace_back(along, p);
        }
        std::ranges::sort(found, {}, &std::pair<double, glm::dvec3>::first);
        std::vector<glm::dvec3> out;
        for (const auto &[along, p] : found)
            out.push_back(p);
        return out;
    }

  private:
    const std::vector<int> &Near(glm::dvec2 low, glm::dvec2 high)
    {
        near_.clear();
        EachCell(low, high, [&](int64_t cell) {
            if (const auto found = grid_.find(cell); found != grid_.end())
                near_.insert(near_.end(), found->second.begin(), found->second.end());
        });
        return near_;
    }

    std::vector<glm::dvec3> points_;
    std::unordered_map<int64_t, std::vector<int>> grid_;
    std::vector<int> near_;
};

// Triangles of a convex polygon that may have points along its sides: each time the corner whose triangle is the
// least thin, and that leaves a polygon behind.
void Triangulate(const std::vector<glm::dvec3> &points, std::vector<std::array<int, 3>> &out)
{
    std::vector<int> ring(points.size());
    for (size_t i = 0; i < ring.size(); ++i)
        ring[i] = int(i);
    const auto quality = [&](int a, int b, int c) {
        const glm::dvec3 &p = points[size_t(a)], &q = points[size_t(b)], &r = points[size_t(c)];
        const double longest = std::max({glm::distance(p, q), glm::distance(q, r), glm::distance(r, p)});
        return longest > 0.0 ? glm::length(glm::cross(q - p, r - p)) / (longest * longest) : 0.0;
    };
    while (ring.size() > 3)
    {
        size_t best = 0;
        double best_quality = -1.0;
        const size_t n = ring.size();
        for (size_t i = 0; i < n; ++i)
        {
            const int a = ring[(i + n - 1) % n], b = ring[i], c = ring[(i + 1) % n];
            double q = quality(a, b, c);
            double left = 0.0; // the best triangle on the new side: none when what remains is a line
            for (size_t k = 2; k + 1 < n; ++k)
                left = std::max(left, quality(a, c, ring[(i + k) % n]));
            q = std::min(q, left);
            if (q > best_quality)
                best_quality = q, best = i;
        }
        out.push_back({ring[(best + n - 1) % n], ring[best], ring[(best + 1) % n]});
        ring.erase(ring.begin() + ptrdiff_t(best));
    }
    if (ring.size() == 3)
        out.push_back({ring[0], ring[1], ring[2]});
}

struct VertexHash
{
    size_t operator()(const PaintedVertex &v) const
    {
        std::array<uint64_t, sizeof(PaintedVertex) / 8> words;
        std::memcpy(words.data(), &v, sizeof(v));
        uint64_t h = 0xcbf29ce484222325ull;
        for (const uint64_t word : words)
            h = std::rotl((h ^ word) * 0x9E3779B97F4A7C15ull, 29);
        return size_t(h);
    }
};

class Writer
{
  public:
    explicit Writer(Ground &out) : out_(out)
    {
    }

    void Add(const std::array<PaintedVertex, 3> &corners)
    {
        if (out_.parts.empty() || out_.parts.back().vertices.size() + 3 > kPartVertices)
        {
            out_.parts.emplace_back();
            index_.clear();
        }
        Part &part = out_.parts.back();
        for (const PaintedVertex &corner : corners)
        {
            const auto [entry, fresh] = index_.try_emplace(corner, uint16_t(part.vertices.size()));
            if (fresh)
                part.vertices.push_back(corner);
            part.triangles.push_back(entry->second);
        }
    }

  private:
    Ground &out_;
    std::unordered_map<PaintedVertex, uint16_t, VertexHash> index_;
};

// A road's fade from its edges as the vertex holds it (PaintedVertex::fade); at most to the middle.
uint8_t Fade(const scene_data::RoadPath &road)
{
    return uint8_t(std::lround(std::min(road.edge_width / road.width, 0.5f) * 510.0f));
}
} // namespace

std::string Signature(std::span<const Vertex> vertices, std::span<const uint16_t> triangles)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(triangles.size() * 4 + vertices.size() * 12);
    for (size_t t = 0; t + 2 < triangles.size(); t += 3)
        for (const size_t corner : {1, 0, 2})
            AddLittleEndian(bytes, uint32_t(triangles[t + corner]));
    for (const Vertex &v : vertices)
    {
        AddLittleEndian(bytes, std::bit_cast<uint32_t>(v.position.x) ^ 0x80000000u); // the painting mirrors x
        AddLittleEndian(bytes, std::bit_cast<uint32_t>(v.position.y));
        AddLittleEndian(bytes, std::bit_cast<uint32_t>(v.position.z));
    }
    Sha256 digest;
    digest.Add(bytes);
    return digest.Finish();
}

Ground Paint(const Input &input)
{
    Ground out;
    if (input.triangles.empty())
        return out; // nothing to draw, painted or not
    if (std::ranges::any_of(input.triangles, [&](uint16_t i) { return i >= input.vertices.size(); }))
    {
        out.problem = "one of its triangles names a vertex it does not have";
        return out;
    }
    if (Signature(input.vertices, input.triangles) != input.surface->signature)
    {
        out.problem = "the ground was painted on another version of the mesh (Signature)";
        return out;
    }
    std::vector<Weights> weights;
    if (out.problem = SlotWeights(input, weights); !out.problem.empty())
        return out;

    const size_t count = input.triangles.size() / 3;
    const auto corner = [&](size_t t, size_t c) { return size_t(input.triangles[3 * t + c]); };
    const auto position = [&](size_t t, size_t c) { return glm::dvec3(input.vertices[corner(t, c)].position); };

    // The triangles the roads cut, their corners welded; then every triangle takes the points on its edges.
    RoadMap roads(input.roads);
    CutPoints cuts;
    struct Cut
    {
        std::vector<glm::dvec3> points;
        int top, under;
    };
    std::vector<std::vector<Cut>> cut(count);
    for (size_t t = 0; t < count && !input.roads.empty(); ++t)
    {
        const std::array<glm::dvec3, 3> ground{position(t, 0), position(t, 1), position(t, 2)};
        for (const Piece &piece : roads.Cut(ground))
        {
            Cut &to = cut[t].emplace_back(Cut{{}, piece.top, piece.under});
            for (const glm::dvec2 &p : piece.points)
            {
                const glm::dvec3 b =
                    Barycentric(p, {ground[0].x, ground[0].z}, {ground[1].x, ground[1].z}, {ground[2].x, ground[2].z});
                const glm::dvec3 at(p.x, b.x * ground[0].y + b.y * ground[1].y + b.z * ground[2].y, p.y);
                const auto own = std::ranges::find_if(
                    ground, [&](const glm::dvec3 &g) { return glm::distance(g, at) < kSamePoint; });
                const glm::dvec3 welded = own != ground.end() ? *own : cuts.Weld(at);
                if (to.points.empty() || (to.points.back() != welded && to.points.front() != welded))
                    to.points.push_back(welded);
            }
            if (to.points.size() < 3)
                cut[t].pop_back();
        }
    }

    Writer writer(out);
    std::vector<std::array<int, 3>> triangles;
    for (size_t t = 0; t < count; ++t)
    {
        // The slots of the whole triangle, in their order, and each corner's weights of them.
        std::array<uint8_t, 4> slots{};
        size_t used = 0;
        for (size_t slot = 0; slot < scene_data::kPaintSlots; ++slot)
            if (weights[corner(t, 0)][slot] || weights[corner(t, 1)][slot] || weights[corner(t, 2)][slot])
            {
                if (used == slots.size())
                {
                    out = {};
                    out.problem = "triangle " + std::to_string(t) + " mixes more than four slots";
                    return out;
                }
                slots[used++] = uint8_t(slot);
            }
        PaintedVertex shared{};
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const uint8_t layer = input.layers[slots[i < used ? i : 0]];
            if (layer == kNoLayer)
            {
                out = {};
                out.problem = "slot 0, which takes the unused slots' share, has no maps";
                return out;
            }
            shared.slots[i / 2] = uint8_t(shared.slots[i / 2] | layer << (4 * (i % 2)));
        }
        const std::array<glm::dvec3, 3> ground{position(t, 0), position(t, 1), position(t, 2)};
        const auto at_corner = [&](size_t c) {
            PaintedVertex v = shared;
            const Vertex &from = input.vertices[corner(t, c)];
            v.position = {from.position.x, from.position.y, from.position.z};
            v.normal = {from.normal.x, from.normal.y, from.normal.z};
            v.uv0 = {from.uv0.x, from.uv0.y};
            v.uv1 = {from.uv1.x, from.uv1.y};
            for (size_t i = 0; i < 3 && i < used; ++i)
                v.weights[i] = weights[corner(t, c)][slots[i]];
            return v;
        };
        const std::array<PaintedVertex, 3> corners{at_corner(0), at_corner(1), at_corner(2)};
        const std::array<const Vertex *, 3> from{&input.vertices[corner(t, 0)], &input.vertices[corner(t, 1)],
                                                 &input.vertices[corner(t, 2)]};
        const glm::dvec3 across = glm::cross(ground[1] - ground[0], ground[2] - ground[0]);
        const auto write = [&](const std::vector<glm::dvec3> &polygon, int top, int under) {
            std::vector<glm::dvec3> points;
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                points.push_back(polygon[i]);
                for (const glm::dvec3 &p : cuts.Along(polygon[i], polygon[(i + 1) % polygon.size()]))
                    points.push_back(p);
            }
            if (top < 0 && points.size() == 3 && cut[t].empty())
                return writer.Add(corners);
            std::vector<PaintedVertex> made(points.size());
            for (size_t i = 0; i < points.size(); ++i)
            {
                PaintedVertex &v = made[i];
                const glm::dvec3 &p = points[i];
                const auto own = std::ranges::find(ground, p);
                if (own != ground.end())
                    v = corners[size_t(own - ground.begin())];
                else
                {
                    const double area = glm::dot(across, across);
                    const double b1 = glm::dot(glm::cross(p - ground[0], ground[2] - ground[0]), across) / area;
                    const double b2 = glm::dot(glm::cross(ground[1] - ground[0], p - ground[0]), across) / area;
                    const glm::vec3 b(glm::clamp(glm::dvec3(1.0 - b1 - b2, b1, b2), 0.0, 1.0));
                    v = shared;
                    v.position = {float(p.x), float(p.y), float(p.z)};
                    const glm::vec3 normal =
                        glm::normalize(from[0]->normal * b.x + from[1]->normal * b.y + from[2]->normal * b.z);
                    v.normal = {normal.x, normal.y, normal.z};
                    const glm::vec2 uv0 = from[0]->uv0 * b.x + from[1]->uv0 * b.y + from[2]->uv0 * b.z;
                    const glm::vec2 uv1 = from[0]->uv1 * b.x + from[1]->uv1 * b.y + from[2]->uv1 * b.z;
                    v.uv0 = {uv0.x, uv0.y};
                    v.uv1 = {uv1.x, uv1.y};
                    int rest = 255;
                    for (size_t s = 0; s < 3 && s < used; ++s)
                    {
                        const float w =
                            corners[0].weights[s] * b.x + corners[1].weights[s] * b.y + corners[2].weights[s] * b.z;
                        v.weights[s] = uint8_t(std::min(int(std::lround(w)), rest));
                        rest -= v.weights[s];
                    }
                    if (used < 4 && used > 0) // the last slot takes the rounding
                        v.weights[used - 1] = uint8_t(v.weights[used - 1] + rest);
                }
                const auto lay = [&](int road_triangle, std::array<float, 2> &uv, uint8_t &fade, int shift) {
                    if (road_triangle < 0)
                        return;
                    const RoadTriangle &road = roads.triangle(road_triangle);
                    const auto index = size_t(roads.road(road_triangle));
                    const glm::dvec3 b = Barycentric({p.x, p.z}, road.at[0], road.at[1], road.at[2]);
                    const glm::dvec2 at = road.uv[0] * b.x + road.uv[1] * b.y + road.uv[2] * b.z;
                    uv = {float(std::clamp(at.x, 0.0, 1.0)), float(at.y)};
                    fade = Fade(input.roads[index]);
                    v.roads = uint8_t(v.roads | input.road_materials[index] << shift);
                };
                lay(top, v.road, v.fade, 0);
                lay(under, v.under, v.under_fade, 4);
            }
            triangles.clear();
            Triangulate(points, triangles);
            for (const std::array<int, 3> &triangle : triangles)
            {
                writer.Add({made[size_t(triangle[0])], made[size_t(triangle[1])], made[size_t(triangle[2])]});
                out.road_triangles += top >= 0;
            }
        };
        if (cut[t].empty())
            write({ground[0], ground[1], ground[2]}, -1, -1);
        else
            for (const Cut &piece : cut[t])
                write(piece.points, piece.top, piece.under);
    }
    return out;
}

} // namespace storm::geometry::painted_ground
