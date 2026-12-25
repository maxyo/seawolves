// A model composed of many (geometry/src/composed_model.hpp), over small model files made here and read back.
#include "composed_model.hpp"

#include "rdf.h"

#include <glm/gtc/matrix_transform.hpp>

#include <catch2/catch.hpp>

#include <cstring>
#include <map>

using namespace storm::geometry;
using storm::scene_data::Fonar;
using storm::scene_data::ModelSidecar;

namespace
{

struct Drawn // an object of a file, its triangles' corners resolved to vertices
{
    std::string name, texture;
    int32_t flags = VISIBLE | CULLENABLE;
    glm::vec3 center{};
    std::vector<RDF_VERTEX0> vertices;
    std::vector<uint16_t> corners;
};

RDF_VERTEX0 Vertex(glm::vec3 pos, glm::vec3 norm = {0.0f, 1.0f, 0.0f})
{
    RDF_VERTEX0 vertex{};
    vertex.pos = pos;
    vertex.norm = norm;
    return vertex;
}

// A triangle on the ground, facing up, its corner at the object's origin.
Drawn Triangle(std::string name, std::string texture)
{
    return {std::move(name),
            std::move(texture),
            VISIBLE | CULLENABLE,
            {0.5f, 0.0f, 0.5f},
            {Vertex({0, 0, 0}), Vertex({0, 0, 1}), Vertex({1, 0, 0})},
            {0, 1, 2}};
}

template <typename T> void Put(std::vector<char> &out, const T *values, size_t count)
{
    const auto *bytes = reinterpret_cast<const char *>(values);
    out.insert(out.end(), bytes, bytes + sizeof(T) * count);
}

std::vector<char> File(const std::vector<Drawn> &objects)
{
    std::vector<char> strings, tail;
    const auto text = [&](const std::string &value) {
        const auto at = int32_t(strings.size());
        strings.insert(strings.end(), value.c_str(), value.c_str() + value.size() + 1);
        return at;
    };
    RDF_HEAD head{};
    head.version = RDF_VERSION;
    std::vector<int32_t> textures;
    std::vector<RDF_MATERIAL> materials;
    std::vector<RDF_OBJECT> table;
    std::vector<uint16_t> corners;
    std::vector<RDF_VERTEX0> vertices;
    for (const Drawn &object : objects)
    {
        RDF_MATERIAL material{};
        material.diffuse = 1.0f;
        material.texture_type[0] = TEXTURE_BASE;
        material.texture[0] = int32_t(textures.size());
        textures.push_back(text(object.texture));
        RDF_OBJECT out{};
        out.name = text(object.name);
        out.flags = object.flags;
        out.center = object.center;
        out.material = int32_t(materials.size());
        out.striangle = int32_t(corners.size() / 3);
        out.ntriangles = int32_t(object.corners.size() / 3);
        out.svertex = int32_t(vertices.size());
        out.nvertices = int32_t(object.vertices.size());
        materials.push_back(material);
        table.push_back(out);
        corners.insert(corners.end(), object.corners.begin(), object.corners.end());
        vertices.insert(vertices.end(), object.vertices.begin(), object.vertices.end());
    }
    head.name_size = int32_t(strings.size());
    head.ntextures = int32_t(textures.size());
    head.nmaterials = int32_t(materials.size());
    head.nobjects = int32_t(table.size());
    head.ntriangles = int32_t(corners.size() / 3);
    head.nvrtbuffs = 1;
    const RDF_VERTEXBUFF buffer{0, int32_t(vertices.size() * sizeof(RDF_VERTEX0))};
    std::vector<char> file;
    Put(file, &head, 1);
    Put(file, strings.data(), strings.size());
    Put(file, textures.data(), textures.size());
    Put(file, materials.data(), materials.size());
    Put(file, table.data(), table.size());
    Put(file, corners.data(), corners.size());
    Put(file, &buffer, 1);
    Put(file, vertices.data(), vertices.size());
    return file;
}

std::vector<Drawn> Objects(const std::vector<char> &file)
{
    size_t at = 0;
    const auto take = [&]<typename T>(std::vector<T> &out, int32_t count) {
        out.resize(size_t(count));
        REQUIRE(at + out.size() * sizeof(T) <= file.size());
        if (!out.empty())
            std::memcpy(out.data(), file.data() + at, out.size() * sizeof(T));
        at += out.size() * sizeof(T);
    };
    std::vector<RDF_HEAD> head;
    take(head, 1);
    CHECK(head[0].version == RDF_VERSION);
    CHECK(head[0].nvrtbuffs <= 1);
    std::vector<char> strings;
    std::vector<int32_t> textures;
    std::vector<RDF_MATERIAL> materials;
    std::vector<RDF_OBJECT> table;
    std::vector<RDF_TRIANGLE> triangles;
    std::vector<RDF_VERTEXBUFF> buffers;
    take(strings, head[0].name_size);
    take(textures, head[0].ntextures);
    take(materials, head[0].nmaterials);
    take(table, head[0].nobjects);
    take(triangles, head[0].ntriangles);
    take(buffers, head[0].nvrtbuffs);
    std::vector<RDF_VERTEX0> vertices;
    if (!buffers.empty())
        take(vertices, buffers[0].size / int32_t(sizeof(RDF_VERTEX0)));
    CHECK(at == file.size());
    std::vector<Drawn> objects;
    for (const RDF_OBJECT &object : table)
    {
        Drawn out;
        out.name = strings.data() + object.name;
        out.texture = strings.data() + textures[size_t(materials[size_t(object.material)].texture[0])];
        out.flags = object.flags;
        out.center = object.center;
        for (int32_t v = 0; v < object.nvertices; ++v)
            out.vertices.push_back(vertices[size_t(object.svertex + v)]);
        for (int32_t t = 0; t < object.ntriangles; ++t)
            for (const uint16_t corner : triangles[size_t(object.striangle + t)].vindex)
                out.corners.push_back(corner);
        objects.push_back(std::move(out));
    }
    return objects;
}

// The side a triangle shows, by the order of its corners.
glm::vec3 Facing(const Drawn &object, size_t triangle)
{
    const auto at = [&](size_t corner) {
        return glm::vec3(object.vertices[object.corners[triangle * 3 + corner]].pos);
    };
    return glm::normalize(glm::cross(at(1) - at(0), at(2) - at(0)));
}

struct Files
{
    std::map<std::string, PartFile> parts;
    std::map<std::string, int> reads;

    void Add(const std::string &name, std::vector<char> bytes, ModelSidecar materials = {})
    {
        parts[name] = {std::make_shared<const std::vector<char>>(std::move(bytes)), std::move(materials)};
    }
    ComposedModel Compose(const std::vector<ModelPart> &placed)
    {
        return storm::geometry::Compose(placed, [this](const std::string &name) {
            ++reads[name];
            return parts[name];
        });
    }
};

glm::mat4 At(float x, float y, float z)
{
    return glm::translate(glm::mat4(1.0f), {x, y, z});
}

} // namespace

TEST_CASE("objects that draw alike become one, whatever models they come from, each where it was placed")
{
    Files files;
    files.Add("hut", File({Triangle("wall", "brick.tga"), Triangle("roof", "tile.tga")}));
    files.Add("shed", File({Triangle("side", "brick.tga")}));
    const auto made = files.Compose({{"hut", At(10, 0, 0), ""}, {"shed", At(0, 5, 0), ""}, {"hut", At(0, 0, 30), ""}});
    CHECK(made.problems.empty());
    CHECK(made.placed == 3);
    CHECK(made.objects == 5);
    CHECK(files.reads["hut"] == 1);
    const auto objects = Objects(made.bytes);
    REQUIRE(objects.size() == 2);
    CHECK(made.written == 2);
    CHECK(objects[0].texture == "brick.tga");
    CHECK(objects[1].texture == "tile.tga");
    REQUIRE(objects[0].vertices.size() == 9);
    CHECK(objects[0].vertices[0].pos == glm::vec3(10, 0, 0));
    CHECK(objects[0].vertices[3].pos == glm::vec3(0, 5, 0));
    CHECK(objects[0].vertices[8].pos == glm::vec3(1, 0, 30));
    CHECK(objects[0].corners == std::vector<uint16_t>{0, 1, 2, 3, 4, 5, 6, 7, 8});
    CHECK(objects[0].center == glm::vec3(5.5f, 2.5f, 15.5f)); // of the box round all of it
    CHECK(objects[0].name != objects[1].name);
}

TEST_CASE("a turned part turns its normals, a mirrored one still shows the same side")
{
    Files files;
    files.Add("floor", File({Triangle("floor", "wood.tga")}));
    const auto before = Facing(Triangle("floor", "wood.tga"), 0);
    const auto turned =
        Objects(files.Compose({{"floor", glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {1, 0, 0}), ""}}).bytes);
    CHECK(glm::distance(Facing(turned[0], 0), glm::vec3(0, 0, before.y)) < 1e-5f);
    CHECK(glm::distance(glm::vec3(turned[0].vertices[0].norm), glm::vec3(0, 0, 1)) < 1e-5f);
    const auto mirrored = Objects(files.Compose({{"floor", glm::scale(glm::mat4(1.0f), {-2, 1, 1}), ""}}).bytes);
    CHECK(glm::distance(Facing(mirrored[0], 0), before) < 1e-5f);
    // A slope squeezed along x: its normal leans the other way of its surface.
    auto slope = Triangle("slope", "wood.tga");
    for (auto &vertex : slope.vertices)
        vertex.norm = glm::normalize(glm::vec3(1, 1, 0));
    files.Add("slope", File({slope}));
    const auto squeezed = Objects(files.Compose({{"slope", glm::scale(glm::mat4(1.0f), {0.5f, 1, 1}), ""}}).bytes);
    CHECK(glm::distance(glm::vec3(squeezed[0].vertices[0].norm), glm::normalize(glm::vec3(2, 1, 0))) < 1e-5f);
}

TEST_CASE("a material of the model's file and a placement's preset keep objects apart")
{
    Files files;
    ModelSidecar materials;
    materials.models["wall"].rma_texture = "stone_rma.tga";
    materials.texture_presets["red"]["wall"].albedo_texture = "red.tga";
    files.Add("house", File({Triangle("wall", "brick.tga")}), materials);
    files.Add("plain", File({Triangle("wall", "brick.tga")}));
    const auto made = files.Compose({{"house", At(0, 0, 0), ""},
                                     {"house", At(9, 0, 0), "red"},
                                     {"plain", At(0, 0, 9), ""},
                                     {"house", At(9, 0, 9), "red"},
                                     {"house", At(9, 9, 9), "blue"}});
    const auto objects = Objects(made.bytes);
    REQUIRE(objects.size() == 3);
    CHECK(objects[0].vertices.size() == 6); // the preset nobody has is the model's own look
    CHECK(objects[1].vertices.size() == 6);
    CHECK(made.problems.size() == 1);
    CHECK(made.materials.models.at(objects[0].name).rma_texture == "stone_rma.tga");
    CHECK(made.materials.models.at(objects[1].name).rma_texture == "stone_rma.tga");
    CHECK_FALSE(made.materials.models.contains(objects[2].name));
    const auto &placed = made.materials.texture_presets.at(kComposedPreset);
    CHECK(placed.size() == 1);
    CHECK(placed.at(objects[1].name).albedo_texture == "red.tga");
}

TEST_CASE("how loose a texture lies at its loosest is told with the model")
{
    // The triangle's sides are a metre long: `u` of the texture along one, the whole of it along the other.
    const auto wall = [](std::string name, std::string texture, float u) {
        Drawn drawn = Triangle(std::move(name), std::move(texture));
        drawn.vertices[1].tv0 = 1.0f;
        drawn.vertices[2].tu0 = u;
        return drawn;
    };
    Files files;
    ModelSidecar materials;
    materials.models["wall"].rma_texture = "Resource\\Textures\\Town\\Stone_RMA.dds";
    materials.models["ground"].layer_material = true;
    files.Add("house", File({wall("wall", "brick.tga", 1.0f), wall("ground", "sand.tga", 1.0f)}), materials);
    files.Add("shed", File({wall("side", "brick.tga", 0.25f), wall("roof", "tile.tga", 1.0f)}));
    const auto made =
        files.Compose({{"house", At(0, 0, 0), ""}, {"shed", glm::scale(At(9, 0, 0), glm::vec3(2.0f)), ""}});
    CHECK(made.uv_density.at("brick") == Approx(0.25f)); // the shed's, twice as large
    CHECK(made.uv_density.at("tile") == Approx(0.5f));
    CHECK(made.uv_density.at("stone_rma") == Approx(1.0f));
    CHECK(made.uv_density.at("sand") == 0.0f); // a layered ground's tiling is its own
}

TEST_CASE("lamps stay apart and their glow stays where it was")
{
    Files files;
    ModelSidecar materials;
    materials.models["lamp"].fonar = Fonar{};
    materials.models["lamp"].fonar->offset = {0.0f, 2.0f, 0.0f};
    materials.models["lamp"].light_group = "street";
    files.Add("post", File({Triangle("lamp", "glass.tga")}), materials);
    const glm::mat4 turned = At(100, 0, 0) * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {0, 0, 1});
    const auto made = files.Compose({{"post", At(0, 0, 0), ""}, {"post", turned, ""}});
    const auto objects = Objects(made.bytes);
    REQUIRE(objects.size() == 2);
    const glm::vec3 glow(0.5f, 2.0f, 0.5f); // the object's centre and the offset
    const glm::mat4 places[] = {At(0, 0, 0), turned};
    for (size_t o = 0; o < 2; ++o)
    {
        const auto &own = made.materials.models.at(objects[o].name);
        CHECK(own.light_group == "street");
        const glm::vec3 at =
            objects[o].center + glm::vec3(own.fonar->offset[0], own.fonar->offset[1], own.fonar->offset[2]);
        CHECK(glm::distance(at, glm::vec3(places[o] * glm::vec4(glow, 1.0f))) < 1e-4f);
    }
}

TEST_CASE("the coarser objects of a mesh LOD chain and hidden ones are left out")
{
    Files files;
    auto hidden = Triangle("shell", "brick.tga");
    hidden.flags = COLLISION_ENABLE;
    files.Add("house", File({Triangle("wall", "brick.tga"), Triangle("wall_lod1", "brick.tga"),
                             Triangle("roof_lod1", "brick.tga"), hidden}));
    const auto objects = Objects(files.Compose({{"house", At(0, 0, 0), ""}}).bytes);
    REQUIRE(objects.size() == 1);
    CHECK(objects[0].vertices.size() == 6); // the wall and the roof_lod1 that stands in for no roof
}

TEST_CASE("an object takes no more vertices than its triangles can count")
{
    Files files;
    auto large = Triangle("wall", "brick.tga");
    large.vertices.resize(30000, Vertex({0, 0, 0}));
    large.corners = {0, 1, 29999};
    files.Add("house", File({large}));
    const auto objects = Objects(
        files.Compose({{"house", At(0, 0, 0), ""}, {"house", At(1, 0, 0), ""}, {"house", At(2, 0, 0), ""}}).bytes);
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].vertices.size() == 60000);
    CHECK(objects[0].corners.back() == 59999);
    CHECK(objects[1].vertices.size() == 30000);
    CHECK(objects[0].name != objects[1].name);
}

TEST_CASE("a damaged or missing model is left out and said once, the others stay")
{
    Files files;
    files.Add("house", File({Triangle("wall", "brick.tga")}));
    const auto whole = File({Triangle("wall", "brick.tga")});
    // Every length short of the whole file.
    for (size_t size = 0; size < whole.size(); ++size)
    {
        files.Add("cut", {whole.begin(), whole.begin() + std::ptrdiff_t(size)});
        const auto made =
            files.Compose({{"cut", At(0, 0, 0), ""}, {"house", At(0, 0, 0), ""}, {"cut", At(1, 0, 0), ""}});
        REQUIRE(made.problems.size() == 1);
        REQUIRE(made.placed == 1);
        REQUIRE(Objects(made.bytes).size() == 1);
    }
    auto astray = Triangle("wall", "brick.tga");
    astray.corners = {0, 1, 3};
    files.Add("astray", File({astray}));
    CHECK(files.Compose({{"astray", At(0, 0, 0), ""}}).problems.size() == 1);
    const auto missing = files.Compose({{"nowhere", At(0, 0, 0), ""}});
    CHECK(missing.problems.size() == 1);
    CHECK(Objects(missing.bytes).empty());
    // Counts that no file can hold.
    for (size_t field = 2; field < 11; ++field)
        for (const int32_t count : {-1, 0x7fffffff})
        {
            auto wrong = whole;
            std::memcpy(wrong.data() + field * 4, &count, 4);
            files.Add("wrong", wrong);
            CHECK(files.Compose({{"wrong", At(0, 0, 0), ""}}).problems.size() == 1);
        }
}
