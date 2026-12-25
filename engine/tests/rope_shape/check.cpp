// A rope's vertices (src/libs/rigging/src/rope_shape.hpp) are those of the formula written out ring by ring.
#include "rope_shape.hpp"

#include <random>
#include <vector>

#include <catch2/catch.hpp>

namespace
{
struct Vertex
{
    glm::vec3 pos;
    float tu, tv;
};
} // namespace

TEST_CASE("rope_shape")
{
    std::mt19937 random(7);
    std::uniform_real_distribution<float> far(-40.0f, 40.0f), near(-0.2f, 0.2f), turn(0.0f, 6.2831f), part(0.0f, 1.0f);
    const auto point = [&](auto &spread) { return glm::vec3(spread(random), spread(random), spread(random)); };
    for (int rope = 0; rope < 2000; ++rope)
    {
        const int segments = 1 + rope % 12;
        const bool sways = rope % 3 != 0;
        const glm::vec3 begin = point(far), end = point(far), joint = point(near);
        const glm::vec3 ring[5] = {point(near), point(near), point(near), point(near), point(near)};
        const float wave = part(random), min_deep = part(random), var_deep = part(random), var_turn = part(random);
        const float deep = turn(random), swing = turn(random);
        std::vector<Vertex> got(2 + (segments + 1) * 5, {glm::vec3(-1e6f), 3.0f, 4.0f});
        const glm::vec3 sag = storm::rigging::RopeSag(wave, min_deep, var_deep, var_turn, deep, swing);
        storm::rigging::SetRopeVertices(got.data(), begin, end, joint, ring, segments, sways ? &sag : nullptr);

        const float depth = wave * (min_deep + var_deep * std::sin(deep));
        const glm::vec3 hang(depth * std::sin(var_turn * std::sin(swing)), depth, 0.0f);
        float worst = glm::length(got.front().pos - begin) + glm::length(got.back().pos - end);
        for (int s = 0; s <= segments; ++s)
            for (int i = 0; i < 5; ++i)
            {
                const float along = static_cast<float>(s) / static_cast<float>(segments);
                glm::vec3 want = glm::mix(begin + joint, end - joint, along) + ring[i];
                if (sways)
                    want += hang * (4.0f * along * (1.0f - along));
                worst = std::max(worst, glm::length(got[1 + s * 5 + i].pos - want));
            }
        CHECK(worst < 1e-4f);
        CHECK((got.front().tu == 3.0f && got.back().tv == 4.0f)); // the texture's grid stays
    }
}
