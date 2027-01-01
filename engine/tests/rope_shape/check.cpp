// A rope's vertices (src/libs/rigging/src/rope_shape.hpp) are those of the formula written out ring by ring.
#include "rope_shape.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <vector>

#include <catch2/catch.hpp>
#include <glm/gtc/type_ptr.hpp>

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
        const storm::rigging::VertexFormat format(rope % 2 != 0);
        const uint32_t first = rope % 3, count = 2 + (segments + 1) * 5, last = first + count - 1;
        const size_t floats = format.stride() / sizeof(float);
        std::vector<float> data((last + 2) * floats, -1e6f);
        const auto got = [&](uint32_t vertex) { return glm::make_vec3(&data[vertex * floats]); };
        const glm::vec3 sag = storm::rigging::RopeSag(wave, min_deep, var_deep, var_turn, deep, swing);
        storm::rigging::SetRopeVertices({data.data(), format}, first, begin, end, joint, ring, segments,
                                        sways ? &sag : nullptr);

        const float depth = wave * (min_deep + var_deep * std::sin(deep));
        const glm::vec3 hang(depth * std::sin(var_turn * std::sin(swing)), depth, 0.0f);
        float worst = glm::length(got(first) - begin) + glm::length(got(last) - end);
        for (int s = 0; s <= segments; ++s)
            for (int i = 0; i < 5; ++i)
            {
                const float along = static_cast<float>(s) / static_cast<float>(segments);
                glm::vec3 want = glm::mix(begin + joint, end - joint, along) + ring[i];
                if (sways)
                    want += hang * (4.0f * along * (1.0f - along));
                worst = std::max(worst, glm::length(got(first + 1 + s * 5 + i) - want));
            }
        CHECK(worst < 1e-4f);
        // the texture's grid, the normals and the neighbouring ropes stay
        CHECK(static_cast<size_t>(std::ranges::count(data, -1e6f)) == data.size() - count * 3);
    }
}

// A fleet's ropes lie one after another in a buffer of more vertices than 16 bits count; a ship's draw adds its first.
TEST_CASE("the ropes of every ship of a fleet are drawn from their own vertices")
{
    constexpr uint32_t edges = 5;
    constexpr int segments = 12, ropes = 120, ships = 16;
    constexpr uint32_t vertices = 2 + (segments + 1) * edges, triangles = (segments + 1) * edges * 2;
    STATIC_REQUIRE(vertices * ropes * ships > 65536);
    std::vector<uint16_t> indices(triangles * 3);
    uint32_t sv = 0, strayed = 0;
    for (int ship = 0; ship < ships; ++ship)
        for (const uint32_t base = sv; sv < base + vertices * ropes; sv += vertices)
        {
            storm::rigging::SetRopeIndices<edges>(indices.data(), sv - base, segments);
            strayed += static_cast<uint32_t>(
                std::ranges::count_if(indices, [&](uint16_t index) { return base + index - sv >= vertices; }));
        }
    CHECK(strayed == 0);
    // every triangle of the tube's side is a face of its own
    std::vector<std::array<uint16_t, 3>> sides;
    for (size_t i = edges * 3; i < indices.size() - edges * 3; i += 3)
        sides.push_back({indices[i], indices[i + 1], indices[i + 2]});
    std::ranges::sort(sides);
    CHECK(std::ranges::adjacent_find(sides) == sides.end());
    CHECK(sides.size() == segments * edges * 2);
}
