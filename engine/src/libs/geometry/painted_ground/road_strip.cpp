#include "road_strip.hpp"

#include <algorithm>
#include <cmath>

namespace storm::geometry::painted_ground
{
namespace
{
struct Row
{
    glm::dvec3 left, right;
    double along = 0.0;
};

constexpr double kStepsPerMetre = 3.0;
constexpr int kMinSteps = 4, kMaxSteps = 1024;
constexpr double kLongestQuad = 4.0, kStraight = 0.01; // metres

glm::dvec3 Curve(const std::array<glm::dvec3, 4> &p, double t)
{
    return 0.5 * (2.0 * p[1] + (p[2] - p[0]) * t + (2.0 * p[0] - 5.0 * p[1] + 4.0 * p[2] - p[3]) * (t * t) +
                  (3.0 * p[1] - p[0] - 3.0 * p[2] + p[3]) * (t * t * t));
}

glm::dvec3 Tangent(const std::array<glm::dvec3, 4> &p, double t)
{
    return 0.5 * ((p[2] - p[0]) + (2.0 * p[0] - 5.0 * p[1] + 4.0 * p[2] - p[3]) * (2.0 * t) +
                  (3.0 * p[1] - p[0] - 3.0 * p[2] + p[3]) * (3.0 * t * t));
}

double FromSegment(const glm::dvec3 &p, const glm::dvec3 &a, const glm::dvec3 &b)
{
    const glm::dvec3 d = b - a;
    const double length2 = glm::dot(d, d);
    const double t = length2 > 0.0 ? std::clamp(glm::dot(p - a, d) / length2, 0.0, 1.0) : 0.0;
    return glm::distance(p, a + d * t);
}

// Rows `first`..`last` as one quad.
bool Straight(const std::vector<Row> &rows, size_t first, size_t last)
{
    if (rows[last].along - rows[first].along > kLongestQuad)
        return false;
    for (size_t i = first + 1; i < last; ++i)
        if (FromSegment(rows[i].left, rows[first].left, rows[last].left) > kStraight ||
            FromSegment(rows[i].right, rows[first].right, rows[last].right) > kStraight)
            return false;
    return true;
}

void Emit(const std::vector<Row> &rows, double tile, std::vector<RoadTriangle> &out)
{
    for (size_t first = 0; first + 1 < rows.size();)
    {
        size_t last = first + 1;
        while (last + 1 < rows.size() && Straight(rows, first, last + 1))
            ++last;
        const Row &a = rows[first], &b = rows[last];
        const std::array<glm::dvec3, 4> corner{a.left, a.right, b.right, b.left};
        const std::array<glm::dvec2, 4> uv{
            {{0.0, a.along / tile}, {1.0, a.along / tile}, {1.0, b.along / tile}, {0.0, b.along / tile}}};
        for (const std::array<int, 3> &t : {std::array{0, 1, 2}, std::array{0, 2, 3}})
        {
            RoadTriangle triangle;
            for (size_t i = 0; i < 3; ++i)
            {
                triangle.at[i] = {-corner[size_t(t[i])].x, corner[size_t(t[i])].z}; // from the file's mirrored x
                triangle.height[i] = corner[size_t(t[i])].y;
                triangle.uv[i] = uv[size_t(t[i])];
            }
            const double area = Cross(triangle.at[1] - triangle.at[0], triangle.at[2] - triangle.at[0]);
            if (std::abs(area) < 1e-9)
                continue; // the inner edge of a bend may stand still
            if (area < 0.0)
            {
                std::swap(triangle.at[1], triangle.at[2]);
                std::swap(triangle.height[1], triangle.height[2]);
                std::swap(triangle.uv[1], triangle.uv[2]);
            }
            out.push_back(triangle);
        }
        first = last;
    }
}
} // namespace

std::vector<RoadTriangle> RoadStrip(const scene_data::RoadPath &road)
{
    std::vector<RoadTriangle> out;
    std::vector<Row> rows;
    const auto node = [&](ptrdiff_t i) {
        const auto &n = road.nodes[size_t(std::clamp<ptrdiff_t>(i, 0, ptrdiff_t(road.nodes.size()) - 1))];
        return glm::dvec3(n[0], n[1], n[2]);
    };
    double along = 0.0;
    glm::dvec3 before = node(0);
    for (ptrdiff_t s = 0; s + 1 < ptrdiff_t(road.nodes.size()); ++s)
    {
        const std::array<glm::dvec3, 4> p{node(s - 1), node(s), node(s + 1), node(s + 2)};
        const int steps =
            std::clamp(int(std::ceil(std::min(glm::distance(p[1], p[2]) * kStepsPerMetre, double(kMaxSteps)))),
                       kMinSteps, kMaxSteps);
        for (int i = s == 0 ? 0 : 1; i <= steps; ++i)
        {
            const double t = double(i) / steps;
            const glm::dvec3 at = Curve(p, t), way = Tangent(p, t);
            along += glm::distance(at, before);
            before = at;
            const double level = std::hypot(way.x, way.z);
            if (level < 1e-8)
            {
                // A vertical stretch has no sides: the road goes on after it.
                Emit(rows, road.tile_length, out);
                rows.clear();
                continue;
            }
            const glm::dvec3 side = glm::dvec3(-way.z, 0.0, way.x) * (0.5 * road.width / level);
            rows.push_back({at - side, at + side, along});
        }
    }
    Emit(rows, road.tile_length, out);
    return out;
}
} // namespace storm::geometry::painted_ground
