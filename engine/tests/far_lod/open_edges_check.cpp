// The island edge repair (src/libs/geometry/far_lod/open_edges.hpp) on small made-up meshes: a skirt under the foot
// of a slope at the sea, a join across a narrow slit and none across a wide one or between small pieces, nothing for a
// lone flat triangle or a sheet drawn from both sides, and an edge refused when its object has no 16-bit index left.
#include "open_edges.hpp"

#include <cstring>

#include <catch2/catch.hpp>

namespace
{
namespace oe = storm::geometry::open_edges;

constexpr uint32_t kStride = 36; // position, normal, colour, one uv set

struct Builder
{
    oe::Model model;

    Builder()
    {
        model.buffers.push_back({{}, kStride, 1});
    }
    uint32_t count() const
    {
        return uint32_t(model.buffers[0].vertices.size() / kStride);
    }
    void vertex(float x, float y, float z, float u, float v)
    {
        uint8_t raw[kStride] = {};
        const float p[3] = {x, y, z}, n[3] = {0, 1, 0}, t[2] = {u, v};
        std::memcpy(raw, p, 12);
        std::memcpy(raw + 12, n, 12);
        std::memcpy(raw + 28, t, 8);
        model.buffers[0].vertices.insert(model.buffers[0].vertices.end(), raw, raw + kStride);
    }
    // A quad from (x0, z0) to (x1, z1) whose height goes from y0 at z0 to y1 at z1, uv = position / 10, as one object.
    void quad(float x0, float z0, float x1, float z1, float y0, float y1)
    {
        storm::geometry::far_lod::MeshObject object;
        object.first_vertex = count();
        object.first_triangle = uint32_t(model.triangles.size() / 3);
        vertex(x0, y0, z0, x0 / 10, z0 / 10);
        vertex(x1, y0, z0, x1 / 10, z0 / 10);
        vertex(x1, y1, z1, x1 / 10, z1 / 10);
        vertex(x0, y1, z1, x0 / 10, z1 / 10);
        for (const uint16_t i : {0, 2, 1, 0, 3, 2})
            model.triangles.push_back(i);
        object.vertex_count = 4;
        object.triangle_count = 2;
        model.objects.push_back(object);
    }
    glm::vec3 position(uint32_t v) const
    {
        glm::vec3 p;
        std::memcpy(&p, &model.buffers[0].vertices[size_t(v) * kStride], 12);
        return p;
    }
    glm::vec2 uv(uint32_t v) const
    {
        glm::vec2 t;
        std::memcpy(&t, &model.buffers[0].vertices[size_t(v) * kStride + 28], 8);
        return t;
    }
};

} // namespace

TEST_CASE("open_edges")
{
    SECTION("the foot of a slope at the sea gets a skirt to below the waves")
    {
        Builder b;
        b.quad(0, 0, 20, 20, 0.f, 30.f); // rises from the waterline at z = 0
        const auto r = oe::Close(b.model);
        CHECK(r.skirted == 1);
        CHECK(r.joined == 0);
        REQUIRE(r.vertices == 2);
        CHECK(r.triangles == 2);
        CHECK(b.model.objects[0].vertex_count == 6);
        CHECK(b.model.objects[0].triangle_count == 4);
        for (const uint32_t v : {4u, 5u})
        {
            const glm::vec3 p = b.position(v);
            CHECK(p.y == oe::kSkirtBottom);
            CHECK(p.z == 0.f);
            // Straight down on a slope rising 30 m over 20 m: v continues backwards along the slope.
            CHECK(b.uv(v).y < 0.f);
            CHECK(b.uv(v).x == Approx(p.x / 10));
        }
    }
    SECTION("a slope whose foot is high above the sea gets none")
    {
        Builder b;
        b.quad(0, 0, 20, 20, oe::kSkirtTop + 1.f, 40.f);
        const auto r = oe::Close(b.model);
        CHECK(r.skirted == 0);
        CHECK(r.vertices == 0);
    }
    SECTION("two pieces facing each other across a slit narrower than the gap are joined once")
    {
        Builder b;
        b.quad(0, 0, 20, 20, 50.f, 50.f);
        b.quad(0, 20.6f, 20, 40, 50.f, 50.f);
        const auto r = oe::Close(b.model);
        CHECK(r.joined == 1);
        CHECK(r.skirted == 0);
        CHECK(r.vertices == 2);
    }
    SECTION("small pieces next to each other (palm leaves, boards) are not joined, nor to the land")
    {
        Builder b;
        b.quad(0, 0, 3, 3, 50.f, 50.f);
        b.quad(0, 3.2f, 3, 6, 50.f, 50.f);
        b.quad(0, 6.2f, 40, 40, 50.f, 50.f);
        const auto r = oe::Close(b.model);
        CHECK(r.joined == 0);
        CHECK(r.vertices == 0);
    }
    SECTION("pieces apart by more than the gap stay apart")
    {
        Builder b;
        b.quad(0, 0, 20, 20, 50.f, 50.f);
        b.quad(0, 20.f + oe::kSeamGap + 0.5f, 20, 40, 50.f, 50.f);
        CHECK(oe::Close(b.model).joined == 0);
    }
    SECTION("a lone flat triangle at the sea (a model's marker) is left as it is")
    {
        Builder b;
        storm::geometry::far_lod::MeshObject object;
        b.vertex(-688.7f, 0, -38.5f, 0, 0);
        b.vertex(-575.1f, 0, 38.7f, 1, 0);
        b.vertex(-503.3f, 0, -58.8f, 0, 1);
        for (const uint16_t i : {0, 1, 2})
            b.model.triangles.push_back(i);
        object.vertex_count = 3;
        object.triangle_count = 1;
        b.model.objects.push_back(object);
        const auto r = oe::Close(b.model);
        CHECK(r.skirted == 0);
        CHECK(r.joined == 0);
        CHECK(b.model.triangles.size() == 3);
    }
    SECTION("a small sheet drawn from both sides (a marker: a triangle over its flipped copy 1 cm lower) is left as "
            "it is")
    {
        Builder b;
        storm::geometry::far_lod::MeshObject object;
        b.vertex(10.f, 0, 20.f, 0, 0);
        b.vertex(10.f, 0, 19.99f, 1, 0);
        b.vertex(9.99f, 0, 20.01f, 0, 1);
        b.vertex(10.f, -.01f, 19.99f, 1, 0);
        b.vertex(10.f, -.01f, 20.f, 0, 0);
        b.vertex(9.99f, -.01f, 20.01f, 0, 1);
        for (const uint16_t i : {0, 1, 2, 3, 4, 5})
            b.model.triangles.push_back(i);
        object.vertex_count = 6;
        object.triangle_count = 2;
        b.model.objects.push_back(object);
        const auto r = oe::Close(b.model);
        CHECK(r.skirted == 0);
        CHECK(r.joined == 0);
        CHECK(b.model.triangles.size() == 6);
    }
    SECTION("an object with no 16-bit index left keeps its edge open and says so")
    {
        Builder b;
        b.quad(0, 0, 20, 20, 0.f, 30.f);
        while (b.count() < 0xFFFF)
            b.vertex(0, 0, 0, 0, 0);
        b.model.objects[0].vertex_count = b.count();
        const auto r = oe::Close(b.model);
        CHECK(r.skirted == 1);
        CHECK(r.refused == 1);
        CHECK(r.vertices == 0);
    }
}
