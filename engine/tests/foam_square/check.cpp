// A foam particle's corners (src/libs/sea_foam/src/foam_square.hpp) are those of a square turned by the rotation
// matrix.
#include "foam_square.hpp"

#include <random>

#include <catch2/catch.hpp>

namespace
{
struct Vertex
{
    glm::vec3 pos;
    uint32_t color;
    float tu, tv;
};
} // namespace

TEST_CASE("foam_square")
{
    std::mt19937 random(11);
    std::uniform_real_distribution<float> place(-80.0f, 80.0f), sizes(0.01f, 6.0f), angles(-20.0f, 20.0f);
    const float side[6][2] = {{-1, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    for (int n = 0; n < 5000; ++n)
    {
        const glm::vec3 centre(place(random), place(random), place(random));
        const float size = sizes(random), angle = angles(random);
        Vertex got[6];
        storm::sea_foam::SetFoamSquare(got, centre, size, angle, 0x12345678u + n);
        const glm::mat4 turn = storm::math::rotationZ(angle);
        for (int i = 0; i < 6; ++i)
        {
            const glm::vec3 corner(side[i][0] * size / 2.0f, side[i][1] * size / 2.0f, 0.0f);
            const glm::vec3 want = centre + storm::math::transformPoint(turn, corner);
            CHECK(glm::length(got[i].pos - want) < 3e-5f);
            CHECK(got[i].tu == (side[i][0] + 1.0f) / 2.0f);
            CHECK(got[i].tv == (1.0f - side[i][1]) / 2.0f);
            CHECK(got[i].color == 0x12345678u + n);
        }
    }
}
