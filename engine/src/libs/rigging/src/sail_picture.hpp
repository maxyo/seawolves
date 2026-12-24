// An emblem on one side of a sail: where its picture lies on the canvas, and which side and place of the canvas a
// line meets. A place on a sail is its canvas texture's coordinates, 0..1 from the head's first corner.
#pragma once

#include "sail_grid.hpp"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/intersect.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

namespace storm::rigging
{

// The canvas's side: Front the one its normal (SAILGEOMETRY::cv.normL) leaves, Back the other.
enum class SailFace
{
    Front,
    Back
};

struct SailEmblem
{
    glm::vec2 centre{0.5f, 0.5f};
    float size = 0.45f; // the picture's side as a share of the sail's shorter one
};

// The emblem's picture at a place `at` of the sail is read at `at` * scale + offset.
struct PictureCoordinates
{
    glm::vec2 scale{1.0f}, offset{0.0f};
};

// Square on a sail of any shape, and unmirrored from the side it is painted on.
inline PictureCoordinates EmblemCoordinates(const SailEmblem &emblem, float sail_width, float sail_height,
                                            SailFace face)
{
    const auto within = [](float value, float low, float high, float otherwise) {
        return std::isfinite(value) ? std::clamp(value, low, high) : otherwise;
    };
    const SailEmblem fallback;
    const glm::vec2 centre{within(emblem.centre.x, 0.0f, 1.0f, fallback.centre.x),
                           within(emblem.centre.y, 0.0f, 1.0f, fallback.centre.y)};
    const float side = within(emblem.size, 0.1f, 1.0f, fallback.size) * std::min(sail_width, sail_height);
    if (!(side > 0.0f))
        return {glm::vec2{0.0f}, glm::vec2{-1.0f}}; // a sail without an area shows none of it
    glm::vec2 scale{sail_width / side, sail_height / side};
    if (face == SailFace::Back)
        scale.x = -scale.x;
    return {scale, glm::vec2{0.5f} - centre * scale};
}

// Whether the clockwise triangles of the grid (SAILONE::FillIndex) show `face`: they wind against the grid's own
// normal, which `normal_side` (sail_normals.hpp) turns to the front.
inline bool ClockwiseShows(SailFace face, float normal_side)
{
    return (face == SailFace::Front) == (normal_side < 0.0f);
}

struct SailHit
{
    float distance = 0.0f; // the share of the line
    glm::vec2 at{0.0f};
    SailFace face = SailFace::Front;
};

// Where the line meets the canvas first. `points`: SAILONE::SailPnt, 4 columns of 5 on a square or trapezoid sail, 5
// rows of 1 to 5 on a triangular one.
inline std::optional<SailHit> HitSail(SAIL_TYPE type, std::span<const glm::vec3, 20> points, const glm::vec3 &normal,
                                      const glm::vec3 &from, const glm::vec3 &to)
{
    std::optional<SailHit> hit;
    const glm::vec3 line = to - from;
    const auto meet = [&](size_t a, const glm::vec2 &at_a, size_t b, const glm::vec2 &at_b, size_t c,
                          const glm::vec2 &at_c) {
        glm::vec2 share;
        float distance = 0.0f;
        if (!glm::intersectRayTriangle(from, line, points[a], points[b], points[c], share, distance) ||
            distance < 0.0f || distance > 1.0f || (hit && hit->distance <= distance))
            return;
        hit = SailHit{distance, at_a + (at_b - at_a) * share.x + (at_c - at_a) * share.y,
                      glm::dot(normal, line) < 0.0f ? SailFace::Front : SailFace::Back};
    };
    if (type == SAIL_TREANGLE)
    {
        const auto index = [](size_t row, size_t i) { return row * (row + 1) / 2 + i; };
        const auto at = [](size_t row, size_t i) {
            return glm::vec2{static_cast<float>(row), static_cast<float>(4 - row + i)} / 4.0f;
        };
        for (size_t row = 0; row < 4; ++row)
            for (size_t i = 0; i <= row; ++i)
            {
                meet(index(row, i), at(row, i), index(row + 1, i), at(row + 1, i), index(row + 1, i + 1),
                     at(row + 1, i + 1));
                if (i > 0)
                    meet(index(row, i), at(row, i), index(row, i - 1), at(row, i - 1), index(row + 1, i),
                         at(row + 1, i));
            }
        return hit;
    }
    const auto at = [](size_t column, size_t i) {
        return glm::vec2{static_cast<float>(column) / 3.0f, static_cast<float>(i) / 4.0f};
    };
    for (size_t column = 0; column < 3; ++column)
        for (size_t i = 0; i < 4; ++i)
        {
            const size_t a = column * 5 + i, b = a + 5;
            meet(a, at(column, i), b, at(column + 1, i), a + 1, at(column, i + 1));
            meet(a + 1, at(column, i + 1), b, at(column + 1, i), b + 1, at(column + 1, i + 1));
        }
    return hit;
}

} // namespace storm::rigging
