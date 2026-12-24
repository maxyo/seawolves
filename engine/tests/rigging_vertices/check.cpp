// The vertices of ropes and shrouds (src/libs/rigging/src/rigging_vertices.hpp): where the game lights its rigging as
// a material, every vertex carries a unit normal the lighting can read; elsewhere there is none, and the layout is the
// one those games' techniques draw.
#include "rigging_vertices.hpp"

#include <catch2/catch.hpp>

#include <vector>

using storm::rigging::VertexFormat;
using storm::rigging::Vertices;

namespace
{
std::vector<float> Filled(const VertexFormat &format)
{
    REQUIRE(format.stride() % sizeof(float) == 0);
    std::vector<float> data(2 * format.stride() / sizeof(float), -7.0f);
    const Vertices vertices(data.data(), format);
    vertices.SetPosition(1, {1.0f, 2.0f, 3.0f});
    vertices.SetNormal(1, {0.0f, 0.0f, -4.0f});
    vertices.SetUv(1, 0.5f, 6.0f);
    return data;
}
} // namespace

TEST_CASE("lit rigging has a unit normal in every vertex")
{
    const VertexFormat lit(true);
    CHECK((lit.fvf() & D3DFVF_NORMAL) != 0);
    const std::vector<float> data = Filled(lit);
    REQUIRE(data.size() == 16);
    CHECK(std::vector(data.begin(), data.begin() + 8) == std::vector(8, -7.0f));
    CHECK(std::vector(data.begin() + 8, data.end()) == std::vector{1.0f, 2.0f, 3.0f, 0.0f, 0.0f, -1.0f, 0.5f, 6.0f});
}

TEST_CASE("rigging in the ambient light alone has none")
{
    const VertexFormat unlit;
    CHECK((unlit.fvf() & D3DFVF_NORMAL) == 0);
    const std::vector<float> data = Filled(unlit);
    REQUIRE(data.size() == 10);
    CHECK(std::vector(data.begin() + 5, data.end()) == std::vector{1.0f, 2.0f, 3.0f, 0.5f, 6.0f});
}
