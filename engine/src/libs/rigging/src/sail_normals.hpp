// The normals of a sail's vertices from where its vertices are this frame.
//
// The sails move every frame (wind, sway, rolling), the vertex positions with them. A normal that stays where the
// sail was first built no longer lies across the canvas: on a billowing sail parts of it turn into the canvas's plane
// or through it, and the per-pixel two-sided lighting (ff_fragment.sh: the viewer's side of a triangle, the light
// through the canvas from the other) then lit whole triangles from the wrong side, triangle by triangle and changing
// with every gust: dark (by day) or bright (lanterns) jagged patches that crawled over the sail.
// So the normal of every vertex is the cross product of the canvas's two grid directions at it (central differences,
// one-sided at the edges), turned to the side the sail's own normal (its plane's, SAILGEOMETRY::cv.normL) faces,
// one side for the whole sail. A vertex whose neighbours give no direction (a sail rolled flat onto its yard) keeps
// the normal it had.
//
// Grids (the vertex buffer of one sail, SAILONE::ss.sVert onwards):
//   * square and trapezoid sails: column-major, vertex (column c, row r) at c * rows + r; only the columns the
//     current level of detail computes (`columns`, ascending) are drawn and taken;
//   * triangle sails: row ix holds ix + 1 vertices, vertex (ix, iy) at ix * (ix + 1) / 2 + iy; only the rows the
//     current level of detail computes (`rows`, ascending) are taken.
#pragma once

#include "storm_glm.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace storm::rigging
{

// The sign that turns the grid's cross products to the side of `side` (summed over the sail); `previous` when the
// sail gives no side (its plane normal is zero while it is rolled up).
inline float SailNormalSide(const glm::vec3 &sum, const glm::vec3 &side, float previous)
{
    const float d = glm::dot(sum, side);
    if (d > 0.0f)
        return 1.0f;
    if (d < 0.0f)
        return -1.0f;
    return previous;
}

inline constexpr size_t kSailLinesMax = 17;        // the grid lines of the largest sail (a triangle's rows)
inline constexpr size_t kSailLineVerticesMax = 17; // the vertices of its longest line

// One line of the grid (a column of a square sail, a row of a triangle): its vertices in the sail's buffer.
struct SailGridLine
{
    uint32_t first, count;
};

namespace detail
{
// The vertices of a line as the loops below take them: whole vectors of four.
inline constexpr size_t kLanes = (kSailLineVerticesMax + 3) / 4 * 4;

// A line's positions with one more before the first and those up to the end after the last: the edges repeated, which
// makes the central difference one-sided there (none past the end) and lets a line follow a shorter one.
struct PaddedLine
{
    float x[kLanes + 2], y[kLanes + 2], z[kLanes + 2];
};

struct LineVectors
{
    float x[kLanes], y[kLanes], z[kLanes];
};
} // namespace detail

// The normals of the grid's vertices: the cross product of the differences along a line and across the lines. Returns
// the side used (pass it back as `side_sign` next frame). A line of one vertex (a triangle's tip) has no direction of
// its own: it takes the normal of the next line's first vertex.
//
// Structures of arrays and loops of a fixed length, which the compilers turn into vector code.
template <class Vertex>
float SailGridNormals(Vertex *pv, std::span<const SailGridLine> lines, const glm::vec3 &side, float side_sign)
{
    using namespace detail;
    PaddedLine at[kSailLinesMax];
    LineVectors cross[kSailLinesMax];
    for (size_t k = 0; k < lines.size(); ++k)
    {
        PaddedLine &line = at[k];
        const auto put = [&line](size_t i, const glm::vec3 &p) {
            line.x[i] = p.x;
            line.y[i] = p.y;
            line.z[i] = p.z;
        };
        const Vertex *const v = pv + lines[k].first;
        put(0, v[0].pos);
        for (size_t i = 0; i < lines[k].count; ++i)
            put(i + 1, v[i].pos);
        for (size_t i = lines[k].count; i < kLanes + 1; ++i)
            put(i + 1, v[lines[k].count - 1].pos);
    }
    float sum_x[4]{}, sum_y[4]{}, sum_z[4]{};
    for (size_t k = 0; k < lines.size(); ++k)
    {
        const PaddedLine &line = at[k];
        const PaddedLine &before = at[k > 0 ? k - 1 : k], &after = at[k + 1 < lines.size() ? k + 1 : k];
        LineVectors &n = cross[k];
        for (size_t i = 0; i < kLanes; ++i)
        {
            const float ax = line.x[i + 2] - line.x[i], ay = line.y[i + 2] - line.y[i], az = line.z[i + 2] - line.z[i];
            const float bx = after.x[i + 1] - before.x[i + 1], by = after.y[i + 1] - before.y[i + 1],
                        bz = after.z[i + 1] - before.z[i + 1];
            n.x[i] = ay * bz - by * az;
            n.y[i] = az * bx - bz * ax;
            n.z[i] = ax * by - bx * ay;
        }
        for (size_t i = 0; i < kLanes; i += 4)
            for (size_t j = 0; j < 4; ++j)
            {
                sum_x[j] += n.x[i + j];
                sum_y[j] += n.y[i + j];
                sum_z[j] += n.z[i + j];
            }
    }
    const auto total = [](const float (&lanes)[4]) { return lanes[0] + lanes[1] + lanes[2] + lanes[3]; };
    const float sign = SailNormalSide({total(sum_x), total(sum_y), total(sum_z)}, side, side_sign);
    double scale[kSailLinesMax][kLanes]; // as storm::math::normalizeOrZero: the reciprocal length in double
    for (size_t k = 0; k < lines.size(); ++k)
    {
        LineVectors &n = cross[k];
        double (&by)[kLanes] = scale[k];
        for (size_t i = 0; i < kLanes; ++i)
            by[i] = sign * (1.0 / std::sqrt(double(n.x[i] * n.x[i] + n.y[i] * n.y[i] + n.z[i] * n.z[i])));
        for (size_t i = 0; i < kLanes; ++i)
        {
            n.x[i] = float(double(n.x[i]) * by[i]);
            n.y[i] = float(double(n.y[i]) * by[i]);
            n.z[i] = float(double(n.z[i]) * by[i]);
        }
    }
    for (size_t k = 0; k < lines.size(); ++k)
    {
        const size_t from = lines[k].count == 1 && k + 1 < lines.size() ? k + 1 : k;
        const LineVectors &n = cross[from];
        Vertex *const v = pv + lines[k].first;
        for (size_t i = 0; i < lines[k].count; ++i)
            if (std::isfinite(scale[from][i])) // infinite where the vertex's neighbours give no direction
                v[i].norm = {n.x[i], n.y[i], n.z[i]};
    }
    return sign;
}

// Square and trapezoid sails.
template <class Vertex>
float SquareSailNormals(Vertex *pv, std::span<const uint16_t> columns, uint32_t rows, const glm::vec3 &side,
                        float side_sign)
{
    if (columns.size() < 2 || rows < 2)
        return side_sign;
    SailGridLine lines[kSailLinesMax];
    for (size_t k = 0; k < columns.size(); ++k)
        lines[k] = {columns[k] * rows, rows};
    return SailGridNormals(pv, std::span<const SailGridLine>(lines, columns.size()), side, side_sign);
}

// Triangle sails.
template <class Vertex>
float TriangleSailNormals(Vertex *pv, std::span<const uint16_t> rows, const glm::vec3 &side, float side_sign)
{
    if (rows.size() < 2)
        return side_sign;
    SailGridLine lines[kSailLinesMax];
    for (size_t k = 0; k < rows.size(); ++k)
        lines[k] = {uint32_t(rows[k]) * (rows[k] + 1u) / 2, rows[k] + 1u};
    return SailGridNormals(pv, std::span<const SailGridLine>(lines, rows.size()), side, side_sign);
}

} // namespace storm::rigging
