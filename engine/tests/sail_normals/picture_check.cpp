// An emblem on a sail (src/libs/rigging/src/sail_picture.hpp) and the place of a sail a line meets, on the grid the
// sails are built with (sail_grid.cpp): the picture is square, unmirrored from its own side, and a line that meets the
// canvas at a place names that place's texture coordinates and the side it comes from.
#include "sail_normals.hpp"
#include "sail_picture.hpp"

#include <catch2/catch.hpp>

#include <array>

using namespace storm::rigging;

namespace
{
// A square sail 8 wide and 4 high in the plane z = 0, its head on top, its front to -z.
constexpr glm::vec3 kNormal{0.0f, 0.0f, -1.0f};

std::array<glm::vec3, 20> SquarePoints()
{
    std::array<glm::vec3, 20> points;
    for (int column = 0; column < 4; ++column)
        for (int i = 0; i < 5; ++i)
            points[column * 5 + i] = {8.0f * column / 3, -4.0f * i / 4, 0.0f};
    return points;
}

glm::vec2 Read(const PictureCoordinates &picture, const glm::vec2 &at)
{
    return at * picture.scale + picture.offset;
}
} // namespace

TEST_CASE("an emblem is square, stands at its place and reads the right way round from its side")
{
    const SailEmblem emblem{{0.25f, 0.5f}, 0.5f}; // 2 m on the 8 by 4 sail, its middle 2 m from the edge
    const auto front = EmblemCoordinates(emblem, 8.0f, 4.0f, SailFace::Front);
    CHECK(Read(front, {0.25f, 0.5f}) == glm::vec2(0.5f, 0.5f));
    CHECK(Read(front, {0.125f, 0.25f}) == glm::vec2(0.0f, 0.0f)); // 1 m left, 1 m up
    CHECK(Read(front, {0.375f, 0.75f}) == glm::vec2(1.0f, 1.0f));
    const auto back = EmblemCoordinates(emblem, 8.0f, 4.0f, SailFace::Back);
    CHECK(Read(back, {0.375f, 0.25f}) == glm::vec2(0.0f, 0.0f)); // seen from behind, left is the other way
    CHECK(Read(back, {0.125f, 0.75f}) == glm::vec2(1.0f, 1.0f));
}

TEST_CASE("an emblem of a broken save stays on the sail")
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto usual = EmblemCoordinates({}, 8.0f, 4.0f, SailFace::Front);
    CHECK(EmblemCoordinates({{nan, nan}, nan}, 8.0f, 4.0f, SailFace::Front).scale == usual.scale);
    CHECK(EmblemCoordinates({{nan, nan}, nan}, 8.0f, 4.0f, SailFace::Front).offset == usual.offset);
    CHECK(Read(EmblemCoordinates({{7.0f, -3.0f}, 99.0f}, 8.0f, 4.0f, SailFace::Front), {1.0f, 0.0f}) ==
          glm::vec2(0.5f, 0.5f));
}

TEST_CASE("a line names the place and the side of a square sail")
{
    const auto points = SquarePoints();
    const auto from_front = HitSail(SAIL_SQUARE, points, kNormal, {6.0f, -1.0f, -5.0f}, {6.0f, -1.0f, 5.0f});
    REQUIRE(from_front);
    CHECK(from_front->distance == Approx(0.5f));
    CHECK(from_front->at.x == Approx(0.75f));
    CHECK(from_front->at.y == Approx(0.25f));
    CHECK(from_front->face == SailFace::Front);
    const auto from_back = HitSail(SAIL_SQUARE, points, kNormal, {1.0f, -3.5f, 5.0f}, {1.0f, -3.5f, -5.0f});
    REQUIRE(from_back);
    CHECK(from_back->at.x == Approx(0.125f));
    CHECK(from_back->at.y == Approx(0.875f));
    CHECK(from_back->face == SailFace::Back);
    CHECK_FALSE(HitSail(SAIL_SQUARE, points, kNormal, {9.0f, -1.0f, -5.0f}, {9.0f, -1.0f, 5.0f}));
    CHECK_FALSE(HitSail(SAIL_SQUARE, points, kNormal, {6.0f, -1.0f, -5.0f}, {6.0f, -1.0f, -1.0f})); // stops short
}

TEST_CASE("the places of a triangular sail are its texture's")
{
    // SAILONE::SetTexGrid's coordinates as the points themselves: a hit names the point it was aimed at.
    std::array<glm::vec3, 20> points{};
    for (int row = 0, n = 0; row < 5; ++row)
        for (int i = 0; i <= row; ++i, ++n)
            points[n] = {row / 4.0f, (4 - row + i) / 4.0f, 0.0f};
    for (const glm::vec2 aim :
         {glm::vec2{0.75f, 0.75f}, glm::vec2{0.9f, 0.3f}, glm::vec2{0.3f, 0.9f}, glm::vec2{0.6f, 0.6f}})
    {
        INFO(aim.x << ", " << aim.y);
        const auto hit = HitSail(SAIL_TREANGLE, points, kNormal, {aim, -1.0f}, {aim, 1.0f});
        REQUIRE(hit);
        CHECK(hit->at.x == Approx(aim.x));
        CHECK(hit->at.y == Approx(aim.y));
    }
    CHECK_FALSE(HitSail(SAIL_TREANGLE, points, kNormal, {0.2f, 0.2f, -1.0f}, {0.2f, 0.2f, 1.0f}));
}

TEST_CASE("the side a sail is seen from is the side its triangles are drawn for")
{
    // A grid of the sail's own layout, its front given either way, and its first triangle as SAILONE::FillIndex
    // makes it: (column, row), (column + 1, row), (column, row + 1).
    std::array<SAILVERTEX, SAIL_COL_MAX * SAIL_ROW_MAX> grid{};
    std::array<uint16_t, SAIL_COL_MAX> columns{};
    for (uint16_t c = 0; c < SAIL_COL_MAX; ++c)
    {
        columns[c] = c;
        for (int r = 0; r < SAIL_ROW_MAX; ++r)
            grid[c * SAIL_ROW_MAX + r].pos = {static_cast<float>(c), static_cast<float>(-r), 0.0f};
    }
    const glm::vec3 winding = glm::cross(grid[SAIL_ROW_MAX].pos - grid[0].pos, grid[1].pos - grid[0].pos);
    for (const float z : {-1.0f, 1.0f})
    {
        const glm::vec3 front{0.0f, 0.0f, z};
        const float side =
            SquareSailNormals(grid.data(), std::span<const uint16_t>(columns), SAIL_ROW_MAX, front, 1.0f);
        // Direct3D's left-handed space: a triangle is clockwise from where the cross product of its edges points.
        CHECK(ClockwiseShows(SailFace::Front, side) == (glm::dot(winding, front) > 0.0f));
        CHECK(ClockwiseShows(SailFace::Back, side) == (glm::dot(winding, front) < 0.0f));
    }
}
