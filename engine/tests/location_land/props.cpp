// A character's cylinder against placed props (location/src/prop_collision.cpp), over invented boxes.
#include "prop_collision.hpp"

#include <catch2/catch.hpp>

using namespace storm::location;

namespace
{
constexpr float kRadius = 0.35f;
constexpr float kHeight = 1.8f;

// The 12 triangles of an axis-aligned box.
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

PropCollision World(std::initializer_list<std::pair<glm::vec3, glm::vec3>> boxes)
{
    std::vector<std::vector<PropTriangle>> props;
    for (const auto &[lo, hi] : boxes)
        AddBox(props.emplace_back(), lo, hi);
    PropCollision world;
    world.Build(props);
    return world;
}

glm::vec3 Slide(const PropCollision &world, const glm::vec3 &from, const glm::vec3 &to, bool &hit)
{
    return world.MoveAndSlide(from, to, kRadius, kHeight, hit);
}
} // namespace

TEST_CASE("a character walking into a crate stops a radius before its face")
{
    const PropCollision world = World({{{1.0f, 0.0f, -0.5f}, {2.0f, 1.0f, 0.5f}}});
    bool hit = false;
    const glm::vec3 end = Slide(world, {0.0f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}, hit);
    CHECK(hit);
    CHECK(end.x == Approx(1.0f - kRadius).margin(0.005f));
    CHECK(end.x < 1.0f - kRadius);
    CHECK(end.z == Approx(0.0f).margin(1e-5f));
}

TEST_CASE("a character walking at an angle into a crate slides along its face")
{
    const PropCollision world = World({{{1.0f, 0.0f, -5.0f}, {2.0f, 1.0f, 5.0f}}});
    bool hit = false;
    const glm::vec3 end = Slide(world, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 1.0f}, hit);
    CHECK(hit);
    CHECK(end.x < 1.0f - kRadius);
    CHECK(end.z == Approx(1.0f).margin(0.01f)); // the motion along the face is kept
}

TEST_CASE("an inner corner of two crates holds a character pushing into it")
{
    const PropCollision world =
        World({{{1.0f, 0.0f, -2.0f}, {2.0f, 1.0f, 2.0f}}, {{-2.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 2.0f}}});
    glm::vec3 pos(0.0f, 0.0f, 0.0f);
    for (int frame = 0; frame < 30; ++frame)
    {
        bool hit = false;
        pos = Slide(world, pos, pos + glm::vec3(0.1f, 0.0f, 0.1f), hit);
    }
    CHECK(pos.x < 1.0f - kRadius);
    CHECK(pos.z < 1.0f - kRadius);
    CHECK(pos.x > 0.6f);
    CHECK(pos.z > 0.6f);
}

TEST_CASE("a gap narrower than the character stops it, a wider one lets it through")
{
    const auto through = [](float gap) {
        const PropCollision world =
            World({{{-2.0f, 0.0f, 1.0f}, {-gap / 2, 1.0f, 2.0f}}, {{gap / 2, 0.0f, 1.0f}, {2.0f, 1.0f, 2.0f}}});
        bool hit = false;
        return Slide(world, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 3.0f}, hit).z;
    };
    CHECK(through(0.6f) < 1.0f); // held by both corners before the gap
    CHECK(through(0.8f) == Approx(3.0f));
}

TEST_CASE("what lies below the step or above the head does not block")
{
    bool hit = true;
    const PropCollision plank = World({{{1.0f, 0.0f, -1.0f}, {2.0f, 0.02f, 1.0f}}});
    CHECK(Slide(plank, {0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, hit).x == Approx(3.0f));
    CHECK_FALSE(hit);
    const PropCollision beam = World({{{1.0f, 1.9f, -1.0f}, {2.0f, 2.2f, 1.0f}}});
    CHECK(Slide(beam, {0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, hit).x == Approx(3.0f));
    CHECK_FALSE(hit);
    const PropCollision step = World({{{1.0f, 0.0f, -1.0f}, {2.0f, 0.1f, 1.0f}}});
    CHECK(Slide(step, {0.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, hit).x < 1.0f - kRadius);
    CHECK(hit);
    // Standing on a crate: its top under the feet does not hold the character.
    const PropCollision crate = World({{{-1.0f, 0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}}});
    CHECK(Slide(crate, {0.0f, 1.0f, 0.0f}, {0.5f, 1.0f, 0.0f}, hit).x == Approx(0.5f));
}

TEST_CASE("a character started inside a crate walks out of it, and the next crate still holds it")
{
    const PropCollision world =
        World({{{-1.0f, 0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}}, {{3.0f, 0.0f, -1.0f}, {4.0f, 1.0f, 1.0f}}});
    bool hit = false;
    for (const glm::vec3 to : {glm::vec3(-2.5f, 0.0f, 0.0f), glm::vec3(0.4f, 0.0f, 2.5f), glm::vec3(0.0f, 0.0f, 0.0f)})
    {
        CHECK(Slide(world, {0.4f, 0.0f, 0.0f}, to, hit) == to);
        CHECK_FALSE(hit);
    }
    CHECK(Slide(world, {0.4f, 0.0f, 0.0f}, {3.5f, 0.0f, 0.0f}, hit).x < 3.0f - kRadius);
    CHECK(hit);
}

TEST_CASE("a character already touching a crate walks away from it and along it, not into it")
{
    const PropCollision world = World({{{1.0f, 0.0f, -2.0f}, {2.0f, 1.0f, 2.0f}}});
    const glm::vec3 touching(0.7f, 0.0f, 0.0f); // 0.3 from the face, within the radius
    bool hit = true;
    CHECK(Slide(world, touching, {0.0f, 0.0f, 0.0f}, hit) == glm::vec3(0.0f, 0.0f, 0.0f));
    CHECK_FALSE(hit);
    CHECK(Slide(world, touching, {0.7f, 0.0f, 1.0f}, hit) == glm::vec3(0.7f, 0.0f, 1.0f));
    CHECK_FALSE(hit);
    CHECK(Slide(world, touching, {0.9f, 0.0f, 0.0f}, hit).x == Approx(0.7f));
    CHECK(hit);
}

TEST_CASE("no props: the move is kept")
{
    PropCollision world;
    world.Build({});
    bool hit = true;
    CHECK(Slide(world, {0.0f, 0.0f, 0.0f}, {3.0f, 0.5f, 1.0f}, hit) == glm::vec3(3.0f, 0.5f, 1.0f));
    CHECK_FALSE(hit);
}
