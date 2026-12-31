// The painted ground's mesh (src/libs/geometry/painted_ground): the digests, the slots of a triangle whose corners lie
// in different palettes, and the roads cut into it without a crack.
#include <painted_ground.hpp>
#include <rdf.h>
#include <sha256.hpp>

#include <catch2/catch.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

using namespace storm::geometry::painted_ground;
using namespace storm::scene_data;
using storm::render::PaintedVertex;

namespace
{
struct Mesh
{
    std::vector<Vertex> vertices;
    std::vector<uint16_t> triangles;
    PaintSurface surface;
};

std::string WeightHash(const Mesh &mesh)
{
    storm::Sha256 digest;
    size_t v = 0;
    for (const PaintPalette &palette : mesh.surface.palettes)
        for (; v < palette.end; ++v)
        {
            std::array<uint8_t, kPaintSlots> weights{};
            for (size_t i = 0; i < palette.count; ++i)
                weights[palette.slots[i]] = mesh.vertices[v].weights[i];
            digest.Add(weights);
        }
    return digest.Finish();
}

// A hilly square of side x side metres, one slot on its left half, two others on its right: the triangles between the
// halves mix three.
Mesh Hill(int side)
{
    Mesh mesh;
    for (int x = 0; x <= side; ++x)
        for (int z = 0; z <= side; ++z)
        {
            const bool left = 2 * x <= side;
            mesh.vertices.push_back(
                {{float(x), 0.3f * std::sin(float(x)) + 0.2f * std::cos(1.3f * float(z)), float(z)},
                 {0.0f, 1.0f, 0.0f},
                 left ? std::array<uint8_t, 4>{255, 9, 9, 9} : std::array<uint8_t, 4>{100, 155, 9, 9},
                 {float(x) / 4.0f, float(z) / 4.0f},
                 {0.5f, 0.5f}});
        }
    const auto at = [&](int x, int z) { return uint16_t(x * (side + 1) + z); };
    for (int x = 0; x < side; ++x)
        for (int z = 0; z < side; ++z)
            for (const uint16_t i :
                 {at(x, z), at(x, z + 1), at(x + 1, z), at(x + 1, z), at(x, z + 1), at(x + 1, z + 1)})
                mesh.triangles.push_back(i);
    mesh.surface.palettes = {{uint32_t((side / 2 + 1) * (side + 1)), 1, {5}},
                             {uint32_t(mesh.vertices.size()), 2, {7, 2}}};
    mesh.surface.signature = Signature(mesh.vertices, mesh.triangles);
    mesh.surface.weight_hash = WeightHash(mesh);
    return mesh;
}

// In the mesh's space: the files have x mirrored.
RoadPath Road(std::vector<std::array<float, 3>> nodes)
{
    for (std::array<float, 3> &node : nodes)
        node[0] = -node[0];
    return {"r", std::move(nodes), 1.5f, 4.0f, 0.6f, "a", "n", "m"};
}

Ground PaintMesh(const Mesh &mesh, const std::vector<RoadPath> &roads = {}, const TerrainPaint *paint = nullptr)
{
    Input input;
    input.vertices = mesh.vertices;
    input.triangles = mesh.triangles;
    input.surface = &mesh.surface;
    for (size_t i = 0; i < input.layers.size(); ++i)
        input.layers[i] = paint && paint->slots[i].albedo.empty() ? kNoLayer : uint8_t(i);
    input.roads = roads;
    const std::vector<uint8_t> materials(roads.size(), 1);
    input.road_materials = materials;
    return Paint(input);
}

double LevelArea(const std::array<float, 3> &a, const std::array<float, 3> &b, const std::array<float, 3> &c)
{
    return 0.5 *
           std::abs((double(b[0]) - a[0]) * (double(c[2]) - a[2]) - (double(c[0]) - a[0]) * (double(b[2]) - a[2]));
}

struct Measure
{
    double area = 0.0, road = 0.0;
    double open = 0.0; // metres of the edges only one triangle has
};
// The triangles' area seen from above and their open edges, by the corners' places.
Measure MeasureGround(const Ground &ground)
{
    Measure out;
    std::map<std::pair<std::array<float, 3>, std::array<float, 3>>, int> edges;
    for (const Part &part : ground.parts)
        for (size_t t = 0; t < part.triangles.size(); t += 3)
        {
            const PaintedVertex *v[3];
            for (size_t c = 0; c < 3; ++c)
                v[c] = &part.vertices[part.triangles[t + c]];
            const double area = LevelArea(v[0]->position, v[1]->position, v[2]->position);
            out.area += area;
            out.road += v[0]->roads ? area : 0.0;
            for (size_t c = 0; c < 3; ++c)
                ++edges[std::minmax(v[c]->position, v[(c + 1) % 3]->position)];
        }
    for (const auto &[edge, triangles] : edges)
        if (triangles == 1)
            out.open += std::hypot(edge.first[0] - edge.second[0], edge.first[1] - edge.second[1],
                                   edge.first[2] - edge.second[2]);
    return out;
}

// What the shader relies on: the slots and the roads are the same at a triangle's corners.
void CheckCorners(const Ground &ground)
{
    for (const Part &part : ground.parts)
    {
        REQUIRE(part.vertices.size() <= 65535);
        for (size_t t = 0; t < part.triangles.size(); t += 3)
        {
            const PaintedVertex &a = part.vertices[part.triangles[t]];
            for (size_t c = 1; c < 3; ++c)
            {
                const PaintedVertex &b = part.vertices[part.triangles[t + c]];
                if (a.slots != b.slots || a.roads != b.roads || a.fade != b.fade || a.under_fade != b.under_fade)
                    FAIL("triangle " << t / 3 << " has corners of different slots or roads");
            }
        }
    }
}
} // namespace

TEST_CASE("the digest is SHA-256")
{
    storm::Sha256 digest;
    const std::string text = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"; // FIPS 180-4's two-block one
    digest.Add({reinterpret_cast<const uint8_t *>(text.data()), text.size()});
    CHECK(digest.Finish() == "248D6A61D20638B8E5C026930C3E6039A33CE45964FF2167F6ECEDD419DB06C1");
}

TEST_CASE("a triangle between two palettes mixes the slots of both")
{
    const Ground ground = PaintMesh(Hill(4));
    REQUIRE(ground.problem.empty());
    CheckCorners(ground);
    size_t mixed = 0;
    for (const Part &part : ground.parts)
        for (const PaintedVertex &v : part.vertices)
        {
            const std::set<int> slots{v.slots[0] & 15, v.slots[0] >> 4, v.slots[1] & 15, v.slots[1] >> 4};
            const int rest = 255 - v.weights[0] - v.weights[1] - v.weights[2];
            CHECK(rest == 0); // three slots at most here
            if (slots == std::set<int>{2, 5, 7})
            {
                ++mixed; // in the slots' order: 2, 5, 7
                CHECK((v.weights == std::array<uint8_t, 3>{0, 255, 0} ||
                       v.weights == std::array<uint8_t, 3>{155, 0, 100}));
            }
        }
    CHECK(mixed > 0);
}

TEST_CASE("another mesh or other weights are refused")
{
    Mesh mesh = Hill(4);
    mesh.vertices[3].position.y += 0.001f;
    CHECK(PaintMesh(mesh).problem.find("Signature") != std::string::npos);
    CHECK(PaintMesh(mesh).parts.empty());
    mesh = Hill(4);
    std::swap(mesh.vertices.back().weights[0], mesh.vertices.back().weights[1]);
    CHECK(PaintMesh(mesh).problem.find("WeightHash") != std::string::npos);
    mesh = Hill(4);
    mesh.vertices[0].weights[0] = 254;
    CHECK(PaintMesh(mesh).problem.find("254") != std::string::npos);
    mesh = Hill(4);
    mesh.surface.palettes.back().end -= 1;
    CHECK_FALSE(PaintMesh(mesh).problem.empty());
}

TEST_CASE("an object without triangles is painted as nothing")
{
    const Ground ground = PaintMesh({}); // Caribbean Legend's Islamona has a stone emptied in its model
    CHECK(ground.problem == "");
    CHECK(ground.parts.empty());
    Mesh broken = Hill(4);
    broken.triangles[0] = uint16_t(broken.vertices.size());
    CHECK_FALSE(PaintMesh(broken).problem.empty());
}

TEST_CASE("a road is cut into the ground without a crack")
{
    const Mesh mesh = Hill(20);
    const Measure plain = MeasureGround(PaintMesh(mesh));
    const std::vector<RoadPath> roads{Road({{2, 0, 3}, {7, 0, 6}, {12, 0, 5}, {18, 0, 12}}),
                                      Road({{12, 0, 5}, {11, 0, 16}})};
    const Ground ground = PaintMesh(mesh, roads);
    REQUIRE(ground.problem.empty());
    CheckCorners(ground);
    const Measure cut = MeasureGround(ground);
    CHECK(std::abs(cut.area - plain.area) < 1e-3);
    CHECK(std::abs(cut.open - plain.open) < 0.01); // the square's own edge
    // As wide as the road is long, less where the second one lies under the first.
    CHECK(cut.road > 1.5 * (19.5 + 10.0));
    CHECK(cut.road < 1.5 * (21.0 + 11.5));
    bool crossing = false;
    float longest = 0.0f;
    for (const Part &part : ground.parts)
        for (const PaintedVertex &v : part.vertices)
        {
            crossing |= v.roads == (1 | 1 << 4);
            if (v.roads)
            {
                longest = std::max(longest, v.road[1]);
                CHECK(v.fade == 204); // 0.6 of 1.5 m, of 510
            }
        }
    CHECK(crossing);
    CHECK(longest > 19.5f / 4.0f);
}

TEST_CASE("a road over or under the ground leaves it alone")
{
    const Mesh mesh = Hill(8);
    const std::vector<RoadPath> bridge{Road({{1, 5, 4}, {7, 5, 4}})};
    CHECK(PaintMesh(mesh, bridge).road_triangles == 0);
}

namespace
{
template <typename T> std::vector<T> ReadAll(std::istream &in, size_t count)
{
    std::vector<T> out(count);
    in.read(reinterpret_cast<char *>(out.data()), std::streamsize(count * sizeof(T)));
    return out;
}
std::string ReadText(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::string Lower(std::string s)
{
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// The objects of a model by "<index>/<name>", lower case.
std::map<std::string, Mesh> ReadModel(const std::filesystem::path &path)
{
    std::map<std::string, Mesh> out;
    std::ifstream in(path, std::ios::binary);
    const RDF_HEAD head = ReadAll<RDF_HEAD>(in, 1)[0];
    const std::vector<char> names = ReadAll<char>(in, size_t(head.name_size));
    in.seekg(4 * (head.names + head.ntextures) + std::streamoff(sizeof(RDF_MATERIAL)) * head.nmaterials +
                 std::streamoff(sizeof(RDF_LIGHT)) * head.nlights + std::streamoff(sizeof(RDF_LABEL)) * head.nlabels,
             std::ios::cur);
    const auto objects = ReadAll<RDF_OBJECT>(in, size_t(head.nobjects));
    const auto triangles = ReadAll<uint16_t>(in, 3 * size_t(head.ntriangles));
    const auto buffers = ReadAll<RDF_VERTEXBUFF>(in, size_t(head.nvrtbuffs));
    std::vector<std::vector<uint8_t>> data;
    for (const RDF_VERTEXBUFF &buffer : buffers)
        data.push_back(ReadAll<uint8_t>(in, size_t(buffer.size)));
    REQUIRE(in.good());
    for (size_t o = 0; o < objects.size(); ++o)
    {
        const RDF_OBJECT &object = objects[o];
        const int type = buffers[size_t(object.vertex_buff)].type;
        if (type & 4)
            continue;
        const size_t stride = 36 + 8 * size_t(type & 3);
        Mesh &mesh = out[std::to_string(o) + "/" + Lower(&names[size_t(object.name)])];
        for (int v = 0; v < object.nvertices; ++v)
        {
            const uint8_t *at = data[size_t(object.vertex_buff)].data() + stride * size_t(object.svertex + v);
            Vertex vertex{};
            std::memcpy(static_cast<void *>(&vertex), at, 36); // position, normal, colour, first coordinates
            if (type & 3)
                std::memcpy(&vertex.uv1, at + 36, 8);
            mesh.vertices.push_back(vertex);
        }
        mesh.triangles.assign(triangles.begin() + 3 * object.striangle,
                              triangles.begin() + 3 * (object.striangle + object.ntriangles));
    }
    return out;
}
} // namespace

TEST_CASE("every painted ground of an installed game", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    for (const auto &entry : fs::recursive_directory_iterator(root))
    {
        if (Lower(entry.path().filename().string()) != "terrain-paint.json")
            continue;
        Report report;
        const std::optional<TerrainPaint> paint = ParseTerrainPaint(ReadText(entry.path()), report);
        const fs::path folder = entry.path().parent_path();
        const std::vector<RoadPath> roads = fs::exists(folder / "spline-roads.json")
                                                ? ParseSplineRoads(ReadText(folder / "spline-roads.json"), report)
                                                : std::vector<RoadPath>{};
        REQUIRE(report.ok());
        REQUIRE(paint);
        for (const auto &[key, surface] : paint->surfaces)
        {
            const std::string model = key.substr(0, key.find('/'));
            const auto file = std::find_if(fs::directory_iterator(folder), fs::directory_iterator(),
                                           [&](const auto &f) { return Lower(f.path().filename().string()) == model; });
            REQUIRE(file != fs::directory_iterator());
            std::map<std::string, Mesh> objects = ReadModel(file->path());
            Mesh &mesh = objects.at(key.substr(key.find('/') + 1));
            mesh.surface = surface;
            const Ground plain = PaintMesh(mesh, {}, &*paint);
            const auto start = std::chrono::steady_clock::now();
            const Ground ground = PaintMesh(mesh, roads, &*paint);
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            CHECK(ground.problem == "");
            CheckCorners(ground);
            const Measure before = MeasureGround(plain), after = MeasureGround(ground);
            size_t vertices = 0, triangles = 0;
            for (const Part &part : ground.parts)
                vertices += part.vertices.size(), triangles += part.triangles.size() / 3;
            std::printf("%-34s %zu -> %zu vertices, %zu -> %zu triangles (%u road), %zu parts, %.0f -> %.0f m2, road "
                        "%.0f m2, open edges %.2f -> %.2f m, %.0f ms\n",
                        key.c_str(), mesh.vertices.size(), vertices, mesh.triangles.size() / 3, triangles,
                        ground.road_triangles, ground.parts.size(), before.area, after.area, after.road, before.open,
                        after.open, ms);
            CHECK(std::abs(before.area - after.area) < 0.01);
            CHECK((ground.road_triangles > 0) == !roads.empty());
            CHECK(std::abs(after.open - before.open) < 0.05);
        }
    }
}
