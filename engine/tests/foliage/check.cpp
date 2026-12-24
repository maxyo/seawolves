// The foliage readers over small invented files (good ones, and each kind of broken one refused with its reason) and
// the selection: the same trees every time, a larger share only adds, each tree in one cell; the impostor's views; the
// mesh levels' bands and cross-fades.
#include <foliage_files.hpp>
#include <impostor.hpp>
#include <lods.hpp>
#include <selection.hpp>
#include <zip_archive.hpp>

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <catch2/catch.hpp>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>

namespace
{
using nlohmann::json;
using namespace storm::foliage;
using Bytes = std::vector<uint8_t>;

std::filesystem::path TempPath(const std::string &name)
{
    const char *tmp = std::getenv("TMPDIR");
    return std::filesystem::path(tmp ? tmp : "/tmp") / name;
}

void Put16(Bytes &out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}
void Put32(Bytes &out, uint32_t v)
{
    Put16(out, v & 0xffff);
    Put16(out, v >> 16);
}

Bytes Deflate(const Bytes &in)
{
    z_stream s{};
    deflateInit2(&s, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    Bytes out(deflateBound(&s, static_cast<uLong>(in.size())));
    s.next_in = const_cast<uint8_t *>(in.data());
    s.avail_in = static_cast<uInt>(in.size());
    s.next_out = out.data();
    s.avail_out = static_cast<uInt>(out.size());
    deflate(&s, Z_FINISH);
    out.resize(s.total_out);
    deflateEnd(&s);
    return out;
}

// A zip of `entries`: deflated, except names ending in .dds (stored, as the game's archives keep textures).
std::filesystem::path WriteZip(const std::string &file, const std::map<std::string, Bytes> &entries)
{
    Bytes zip, directory;
    for (const auto &[name, data] : entries)
    {
        const bool stored = name.ends_with(".dds");
        const Bytes packed = stored ? data : Deflate(data);
        const uint32_t crc = crc32(0, data.data(), static_cast<uInt>(data.size()));
        const uint32_t offset = static_cast<uint32_t>(zip.size());
        for (Bytes *out : {&zip, &directory})
        {
            const bool central = out == &directory;
            Put32(*out, central ? 0x02014b50 : 0x04034b50);
            if (central)
                Put16(*out, 20);
            Put16(*out, 20);
            Put16(*out, 0);
            Put16(*out, stored ? 0 : 8);
            Put32(*out, 0);
            Put32(*out, crc);
            Put32(*out, static_cast<uint32_t>(packed.size()));
            Put32(*out, static_cast<uint32_t>(data.size()));
            Put16(*out, static_cast<uint32_t>(name.size()));
            Put16(*out, 0);
            if (central)
            {
                Put16(*out, 0);
                Put16(*out, 0);
                Put16(*out, 0);
                Put32(*out, 0);
                Put32(*out, offset);
            }
            out->insert(out->end(), name.begin(), name.end());
        }
        zip.insert(zip.end(), packed.begin(), packed.end());
    }
    const uint32_t directory_offset = static_cast<uint32_t>(zip.size());
    zip.insert(zip.end(), directory.begin(), directory.end());
    Put32(zip, 0x06054b50);
    Put32(zip, 0);
    Put16(zip, static_cast<uint32_t>(entries.size()));
    Put16(zip, static_cast<uint32_t>(entries.size()));
    Put32(zip, static_cast<uint32_t>(directory.size()));
    Put32(zip, directory_offset);
    Put16(zip, 0);
    const auto path = TempPath(file);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(zip.data()), zip.size());
    return path;
}

Bytes MeshFile(const std::vector<MeshVertex> &vertices, const std::vector<uint32_t> &indices, uint32_t stride = 40)
{
    Bytes out{'B', 'F', 'L', 'M', '0', '0', '0', '1'};
    Put32(out, static_cast<uint32_t>(vertices.size()));
    Put32(out, static_cast<uint32_t>(indices.size()));
    Put32(out, stride);
    const auto *v = reinterpret_cast<const uint8_t *>(vertices.data());
    out.insert(out.end(), v, v + vertices.size() * sizeof(MeshVertex));
    for (const uint32_t i : indices)
        Put32(out, i);
    return out;
}

Bytes Attributes(size_t vertices, uint32_t floats = kAttributeChannels * 2)
{
    Bytes out{'B', 'F', 'L', 'A', '0', '0', '0', '1'};
    Put32(out, static_cast<uint32_t>(vertices));
    Put32(out, floats);
    for (size_t i = 0; i < vertices * floats; ++i)
    {
        const float value = 0.25f * static_cast<float>(i);
        uint32_t raw;
        std::memcpy(&raw, &value, 4);
        Put32(out, raw);
    }
    return out;
}

MeshVertex Vertex(float x, float y, float z)
{
    return MeshVertex{{x, y, z}, {0, 1, 0}, {x, y}, 1.f, 0xffffffffu};
}

// An invented two-level tree: a bark triangle, then a billboard quad.
struct Tree
{
    json manifest;
    std::map<std::string, Bytes> entries;

    Tree()
    {
        json channels = json::array();
        for (const std::string_view name : kChannelNames)
            channels.push_back(name);
        const auto material = [](const char *name, bool billboard, const char *texture) {
            return json{{"Name", name},           {"TwoSided", false},      {"FlipBackfaceNormals", true},
                        {"VertexOpacity", false}, {"Billboard", billboard}, {"UserData", ""},
                        {"Color", texture},       {"NormalGloss", texture}, {"SubsurfaceAo", texture},
                        {"AlphaCutoff", 0.4}};
        };
        manifest = {
            {"Version", 1},
            {"Kind", "foliage"},
            {"Coordinates", "RH_Y_UP_METERS"},
            {"Name", "Invented_Fern"},
            {"Cooked", true},
            {"LodScreenHeights", {0.4, 0.1}},
            {"AttributeChannels", channels},
            {"AttributeCoordinates", "SPEEDTREE_SOURCE_Z_UP"},
            {"Materials", {material("Stem", false, "textures/a.dds"), material("Card", true, "textures/b.dds")}},
            {"Meshes",
             {{{"Name", "LOD0/Stem"},
               {"Lod", 0},
               {"Material", 0},
               {"Geometry", "meshes/0.bin"},
               {"Attributes", "attributes/0.bin"}},
              {{"Name", "LOD1/Card"},
               {"Lod", 1},
               {"Material", 1},
               {"Geometry", "meshes/1.bin"},
               {"Attributes", "attributes/1.bin"}}}},
            {"Textures",
             {{{"Path", "textures/a.dds"}, {"Sha256", "aa"}, {"Bytes", 8}},
              {{"Path", "textures/b.dds"}, {"Sha256", "bb"}, {"Bytes", 12}}}}};
        entries["meshes/0.bin"] = MeshFile({Vertex(0, 0, 0), Vertex(1, 0, 0), Vertex(0, 2, 0)}, {0, 1, 2});
        entries["attributes/0.bin"] = Attributes(3);
        entries["meshes/1.bin"] =
            MeshFile({Vertex(-1, 0, 0), Vertex(1, 0, 0), Vertex(1, 2, 0), Vertex(-1, 2, 0)}, {0, 1, 2, 0, 2, 3});
        entries["attributes/1.bin"] = Attributes(4);
        entries["textures/a.dds"] = Bytes(8, 'a');
        entries["textures/b.dds"] = Bytes(12, 'b');
    }

    std::optional<Asset> read(std::string &error) const
    {
        auto files = entries;
        const std::string text = manifest.dump();
        files["manifest.json"] = Bytes(text.begin(), text.end());
        const auto archive = storm::zip::Archive::Open(WriteZip("tree.bmfoliage", files), error);
        REQUIRE(archive);
        std::optional<Asset> asset = ReadAsset(*archive, error);
        if (!asset)
            return std::nullopt;
        std::vector<uint32_t> levels(asset->billboard.has_value(), asset->billboard.value_or(0));
        for (const MeshLevel &level : asset->levels)
            levels.push_back(level.lod);
        for (const uint32_t level : levels)
            if (!ReadLevel(*archive, *asset, level, error))
                return std::nullopt;
        return asset;
    }
};

std::string Refusal(const Tree &tree)
{
    std::string error;
    const auto asset = tree.read(error);
    CHECK_FALSE(asset);
    return error;
}

json PlaceJson(size_t count, float spacing = 7.f)
{
    json instances = json::array();
    for (size_t i = 0; i < count; ++i)
    {
        const float x = spacing * static_cast<float>(i % 97), z = spacing * static_cast<float>(i / 97);
        instances.push_back({{"id", "tree-" + std::to_string(i * 7919)},
                             {"assetId", "x"},
                             {"resource", i % 3 ? "foliage/Oak_A.bmfoliage" : "foliage/Palm_B.bmfoliage"},
                             {"transform", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 2, z, 1}}});
    }
    return {{"version", 1}, {"coordinates", "ENGINE_Y_UP"}, {"location", "Invented"}, {"instances", instances}};
}

Place ReadGood(const json &document)
{
    std::string error;
    auto place = ReadPlace(document.dump(), error);
    INFO(error);
    REQUIRE(place);
    return *place;
}
} // namespace

TEST_CASE("an invented tree asset is read whole")
{
    std::string error;
    const auto asset = Tree().read(error);
    INFO(error);
    REQUIRE(asset);
    CHECK(asset->name == "Invented_Fern");
    REQUIRE(asset->levels.size() == 1);
    CHECK(asset->levels[0].lod == 0);
    CHECK(asset->levels[0].until == 0.4f);
    CHECK(asset->billboard == 1u);
    CHECK(asset->materials[0].roughness_scale == 1.f);
    REQUIRE(asset->meshes.size() == 2);
    CHECK(asset->meshes[1].indices == std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
    CHECK(asset->meshes[0].vertices[2].position[1] == 2.f);
    CHECK(asset->meshes[1].attributes.size() == 4 * kAttributeChannels * 2);
    CHECK(asset->meshes[1].attributes[5] == 1.25f);
    CHECK(asset->materials[1].billboard);
    CHECK(asset->materials[0].alpha_cutoff == 0.4f);
}

TEST_CASE("an asset may skip levels, have meshes only or a single level")
{
    std::string error;
    Tree sparse;
    sparse.manifest["Meshes"][1]["Lod"] = 2;
    const auto skips = sparse.read(error);
    INFO(error);
    REQUIRE(skips);
    REQUIRE(skips->levels.size() == 1);
    CHECK(skips->levels[0].until == 0.1f); // level 1 is drawn as level 0: it gives way where level 2 is due
    CHECK(skips->billboard == 2u);

    Tree meshes;
    meshes.manifest["Meshes"][1]["Material"] = 0;
    const auto only_meshes = meshes.read(error);
    REQUIRE(only_meshes);
    REQUIRE(only_meshes->levels.size() == 2);
    CHECK(only_meshes->levels[0].until == 0.4f);
    CHECK(only_meshes->levels[1].until == 0.f); // the last one never gives way
    CHECK_FALSE(only_meshes->billboard);
    CHECK_FALSE(MakeImpostor(*only_meshes, error));

    Tree single;
    single.manifest["Meshes"].erase(1);
    single.manifest["Materials"][0]["RoughnessScale"] = 0.5;
    const auto one = single.read(error);
    REQUIRE(one);
    REQUIRE(one->levels.size() == 1);
    CHECK(one->levels[0].until == 0.f);
    CHECK(one->materials[0].roughness_scale == 0.5f);
}

TEST_CASE("a broken tree asset is refused with its reason")
{
    Tree tree;
    SECTION("mesh magic")
    {
        tree.entries["meshes/0.bin"][3] = 'X';
        CHECK_THAT(Refusal(tree), Catch::Contains("not a BFLM0001"));
    }
    SECTION("mesh size")
    {
        tree.entries["meshes/0.bin"].push_back(0);
        CHECK_THAT(Refusal(tree), Catch::Contains("do not fill"));
    }
    SECTION("vertex stride")
    {
        tree.entries["meshes/0.bin"] = MeshFile({Vertex(0, 0, 0), Vertex(1, 0, 0), Vertex(0, 2, 0)}, {0, 1, 2}, 36);
        CHECK_THAT(Refusal(tree), Catch::Contains("stride of 36"));
    }
    SECTION("index past the vertices")
    {
        tree.entries["meshes/0.bin"] = MeshFile({Vertex(0, 0, 0), Vertex(1, 0, 0), Vertex(0, 2, 0)}, {0, 1, 3});
        CHECK_THAT(Refusal(tree), Catch::Contains("index past"));
    }
    SECTION("attributes for another vertex count")
    {
        tree.entries["attributes/1.bin"] = Attributes(3);
        CHECK_THAT(Refusal(tree), Catch::Contains("attributes/1.bin"));
    }
    SECTION("attribute channels")
    {
        tree.manifest["AttributeChannels"][4] = "st_something_else";
        CHECK_THAT(Refusal(tree), Catch::Contains("AttributeChannels"));
    }
    SECTION("a texture the archive lacks")
    {
        tree.entries.erase("textures/b.dds");
        CHECK_THAT(Refusal(tree), Catch::Contains("textures/b.dds"));
    }
    SECTION("a billboard material on a mesh level")
    {
        tree.manifest["Meshes"][0]["Material"] = 1;
        CHECK_THAT(Refusal(tree), Catch::Contains("no mesh level before its billboard level"));
    }
    SECTION("a mesh level past the billboards")
    {
        tree.manifest["Meshes"].push_back(tree.manifest["Meshes"][0]);
        tree.manifest["Meshes"][2]["Lod"] = 2;
        CHECK_THAT(Refusal(tree), Catch::Contains("level 2 past its billboard level"));
    }
    SECTION("a level of both kinds")
    {
        tree.manifest["Meshes"][1]["Lod"] = 0;
        CHECK_THAT(Refusal(tree), Catch::Contains("mixes billboard and mesh materials on level 0"));
    }
    SECTION("a level without its screen height")
    {
        tree.manifest["Meshes"][1]["Lod"] = 3;
        CHECK_THAT(Refusal(tree), Catch::Contains("level 3 but 2 LodScreenHeights"));
    }
    SECTION("no meshes at all")
    {
        tree.manifest["Meshes"] = json::array();
        CHECK_THAT(Refusal(tree), Catch::Contains("no mesh level"));
    }
    SECTION("a roughness scale of nothing")
    {
        tree.manifest["Materials"][0]["RoughnessScale"] = 0;
        CHECK_THAT(Refusal(tree), Catch::Contains("RoughnessScale"));
    }
    SECTION("vertex opacity")
    {
        tree.manifest["Materials"][0]["VertexOpacity"] = true;
        CHECK_THAT(Refusal(tree), Catch::Contains("vertex opacity"));
    }
    SECTION("another frame")
    {
        tree.manifest["Coordinates"] = "LH_Z_UP";
        CHECK_THAT(Refusal(tree), Catch::Contains("Coordinates"));
    }
}

TEST_CASE("a zip entry that fails its CRC is refused")
{
    std::map<std::string, Bytes> files{{"x.dds", Bytes(64, 'x')}};
    const auto path = WriteZip("crc.zip", files);
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(30 + 5 + 10); // inside the stored data of the only entry
        file.put('y');
    }
    std::string error;
    const auto archive = storm::zip::Archive::Open(path, error);
    REQUIRE(archive);
    CHECK_FALSE(archive->read("x.dds", error));
    CHECK_THAT(error, Catch::Contains("CRC"));
}

TEST_CASE("the settings keep the keys drawn with and refuse what is missing or out of range")
{
    json settings = {{"enabled", true},
                     {"draw_distance", 700},
                     {"impostor_distance", 100},
                     {"lod_scale", 1.0},
                     {"island_draw_distance", 5000},
                     {"island_density", 0.69},
                     {"wind_scale", 1.0},
                     {"animation_speed", 0.2},
                     {"branch_motion", 2.0},
                     {"leaf_motion", 1.23},
                     {"detail_distance", 150},
                     {"island_animation", true},
                     {"island_wind_scale", 3.8},
                     {"island_animation_speed", 0.18},
                     {"island_sway", 2.9},
                     {"island_flutter", 1.5},
                     {"island_animation_distance", 1000},
                     {"shadows", true},
                     {"shadow_distance", 100}};
    for (const char *prefix : {"", "island_"})
        for (const char *key : {"brightness", "saturation", "contrast", "ao_strength", "roughness_scale",
                                "normal_strength", "transmission"})
            settings[std::string(prefix) + key] = 1.0;
    settings["island_brightness"] = 0.77;
    settings["island_ao_strength"] = 6.0;
    std::string error;
    const auto good = ReadSettings(settings.dump(), error);
    REQUIRE(good);
    CHECK(good->island_density == Approx(0.69f));
    CHECK(good->draw_distance == 700.f);
    CHECK(good->land_wind.flutter == Approx(1.23f));
    CHECK(good->island_wind.detail_distance == 1000.f);
    CHECK(good->island_look.brightness == Approx(0.77f));
    CHECK(good->island_look.ao_strength == 6.f);
    CHECK(good->land_look.ao_strength == 1.f);
    CHECK(good->land_look.mip_bias == 0.f); // the file lacks the key
    CHECK(good->land_shadows.enabled);
    CHECK(good->land_shadows.distance == 100.f);
    settings["mip_bias"] = -1.0;
    CHECK(ReadSettings(settings.dump(), error)->land_look.mip_bias == -1.f);
    CHECK(ReadSettings(settings.dump(), error)->island_look.mip_bias == 0.f);
    settings.erase("mip_bias");

    // Without the later keys: the older look, the trunk leaning by the boughs' gain, the crown's colour not drawn.
    CHECK(good->land_wind.lean == good->land_wind.bend);
    CHECK_FALSE(good->land_look.shade_ao_strength);
    CHECK(good->island_look.crown_strength == 0.f);
    settings["trunk_motion"] = 0.5;
    settings["shade_ao_strength"] = 0.75;
    settings["color_mode"] = 0;
    settings["crown_color"] = {0.7, 0.0, 0.0};
    settings["crown_strength"] = 0.25;
    auto later = ReadSettings(settings.dump(), error);
    REQUIRE(later);
    CHECK(later->land_wind.lean == 0.5f);
    CHECK(later->land_look.shade_ao_strength == 0.75f);
    CHECK(later->land_look.crown_strength == 0.f); // color_mode 0: the leaves' own colour
    CHECK_FALSE(later->island_look.shade_ao_strength);
    settings["color_mode"] = 1;
    later = ReadSettings(settings.dump(), error);
    REQUIRE(later);
    CHECK(later->land_look.crown_strength == 0.25f);
    CHECK(later->land_look.crown_color == std::array<float, 3>{0.7f, 0.f, 0.f});
    settings["color_mode"] = 2;
    CHECK_FALSE(ReadSettings(settings.dump(), error));
    CHECK_THAT(error, Catch::Contains("color_mode 2"));
    settings["color_mode"] = 1;
    settings["crown_color"] = {0.7, 0.0};
    CHECK_FALSE(ReadSettings(settings.dump(), error));
    CHECK_THAT(error, Catch::Contains("crown_color"));
    settings["crown_color"] = {0.7, 0.0, 0.0};
    settings.erase("island_density");
    CHECK_FALSE(ReadSettings(settings.dump(), error));
    CHECK_THAT(error, Catch::Contains("lacks island_density"));
    settings["island_density"] = 1.5;
    CHECK_FALSE(ReadSettings(settings.dump(), error));
    CHECK_THAT(error, Catch::Contains("outside 0..1"));
    settings["island_density"] = "high";
    CHECK_FALSE(ReadSettings(settings.dump(), error));
    CHECK_THAT(error, Catch::Contains("mistyped island_density"));
}

TEST_CASE("a place's trees are read and a broken instance is refused by its index")
{
    const Place place = ReadGood(PlaceJson(5));
    CHECK(place.assets == std::vector<std::string>{"foliage/palm_b.bmfoliage", "foliage/oak_a.bmfoliage"});
    REQUIRE(place.instances.size() == 5);
    CHECK(place.instances[1].asset == 1);
    CHECK(place.instances[3].transform[3] == glm::vec4(21, 2, 0, 1));
    CHECK(place.instances[2].rank == Rank("tree-15838"));

    std::string error;
    json broken = PlaceJson(5);
    broken["instances"][3]["transform"].erase(15);
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    CHECK_THAT(error, Catch::Contains("instance 3 has a transform of 15"));
    broken = PlaceJson(5);
    broken["instances"][2]["transform"][3] = 0.5;
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    CHECK_THAT(error, Catch::Contains("instance 2 has a transform that is not affine"));
    broken = PlaceJson(5);
    broken["instances"][4]["resource"] = "trees/Oak.gm";
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    CHECK_THAT(error, Catch::Contains("instance 4 names"));
    broken = PlaceJson(5);
    broken["instances"][0]["id"] = "";
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    CHECK_THAT(error, Catch::Contains("empty id"));
    broken = PlaceJson(5);
    broken["coordinates"] = "ENGINE_Z_UP";
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    broken = PlaceJson(5);
    broken["version"] = 2;
    CHECK_FALSE(ReadPlace(broken.dump(), error));
    CHECK_THAT(error, Catch::Contains("version 2"));
}

TEST_CASE("the trees of a second file join a place, an asset both name once")
{
    Place place = ReadGood(PlaceJson(2)); // a palm, an oak
    json more = PlaceJson(2);
    more["instances"][0]["resource"] = "foliage/Fern_C.bmfoliage";
    AddPlace(place, ReadGood(more)); // a fern, an oak
    CHECK(place.assets ==
          std::vector<std::string>{"foliage/palm_b.bmfoliage", "foliage/oak_a.bmfoliage", "foliage/fern_c.bmfoliage"});
    REQUIRE(place.instances.size() == 4);
    CHECK(place.instances[2].asset == 2);
    CHECK(place.instances[3].asset == 1);
}

namespace
{
std::set<uint32_t> Drawn(const Place &place, const Cells &cells, float share)
{
    std::set<uint32_t> drawn;
    for (uint32_t c = 0; c + 1 < cells.begin.size(); ++c)
        for (const uint32_t i : cells.drawn(place, c, RankLimit(share)))
            drawn.insert(i);
    return drawn;
}
} // namespace

TEST_CASE("a share draws the same trees each time and a larger share only adds")
{
    const Place place = ReadGood(PlaceJson(5000, 3.f));
    const Cells cells = BuildCells(place, 64.f);

    // Each tree in exactly one cell, and inside it.
    std::vector<int> seen(place.instances.size());
    bool inside = true;
    for (uint32_t c = 0; c + 1 < cells.begin.size(); ++c)
    {
        for (uint32_t k = cells.begin[c]; k < cells.begin[c + 1]; ++k)
        {
            const glm::vec4 at = place.instances[cells.order[k]].transform[3];
            const uint32_t column = c % cells.columns, row = c / cells.columns;
            inside = inside && at.x >= cells.origin.x + cells.size * column &&
                     at.x < cells.origin.x + cells.size * (column + 1) && at.z >= cells.origin.y + cells.size * row &&
                     at.z < cells.origin.y + cells.size * (row + 1);
            ++seen[cells.order[k]];
        }
    }
    CHECK(inside);
    CHECK(std::all_of(seen.begin(), seen.end(), [](int n) { return n == 1; }));

    CHECK(Drawn(place, cells, 0.f).empty());
    CHECK(Drawn(place, cells, 1.f).size() == place.instances.size());
    std::set<uint32_t> previous;
    for (float share = 0.05f; share <= 1.001f; share += 0.05f)
    {
        const std::set<uint32_t> drawn = Drawn(place, cells, share);
        CHECK(std::includes(drawn.begin(), drawn.end(), previous.begin(), previous.end()));
        // The ranks spread evenly: the drawn share stays within 2 % of the trees of the asked one.
        CHECK(std::abs(static_cast<double>(drawn.size()) / place.instances.size() - share) < 0.02);
        previous = drawn;
    }

    // The same trees from a second reading and a second grid.
    const Place again = ReadGood(PlaceJson(5000, 3.f));
    CHECK(Drawn(again, BuildCells(again, 64.f), 0.37f) == Drawn(place, cells, 0.37f));
    // And by tree, whatever the cell size.
    CHECK(Drawn(place, BuildCells(place, 256.f), 0.37f) == Drawn(place, cells, 0.37f));
}

namespace
{
// A billboard level of eight vertical planes, plane k seen from the engine-frame azimuth k·45° (file frame: z
// mirrored), 5 m wide across, 10 m high; its u starts at k / 10 and grows across, its file v grows with the height.
Asset BillboardAsset(size_t planes = kViews, float tilt = 0)
{
    Asset asset;
    asset.levels = {{0, 0.5f}};
    asset.billboard = 1;
    asset.materials.resize(2);
    asset.materials[1].billboard = true;
    asset.materials[1].alpha_cutoff = 0.35f;
    Mesh mesh;
    mesh.lod = 1;
    mesh.material = 1;
    for (size_t k = 0; k < planes; ++k)
    {
        const float angle = glm::radians(k * 45.f + tilt);
        const glm::vec3 normal(std::cos(angle), 0, std::sin(angle));
        const glm::vec3 across = glm::cross(glm::vec3(0, 1, 0), normal);
        for (const float x : {-2.f, 3.f})
            for (const float y : {0.f, 10.f})
            {
                const glm::vec3 p = across * x + glm::vec3(0, y, 0);
                mesh.vertices.push_back(
                    {{p.x, p.y, -p.z}, {normal.x, 0, -normal.z}, {k * 0.1f + (x + 2) * 0.01f, y * 0.05f}, 1, 0});
            }
    }
    asset.meshes.push_back(mesh);
    return asset;
}
} // namespace

TEST_CASE("an impostor's views are the billboard planes seen from their azimuths in the engine's frame")
{
    std::string error;
    const std::optional<Impostor> impostor = MakeImpostor(BillboardAsset(), error);
    REQUIRE(impostor);
    CHECK(impostor->material == 1);
    CHECK(impostor->alpha_cutoff == Approx(0.35f));
    CHECK(impostor->height == Approx(10.f));
    for (size_t k = 0; k < kViews; ++k)
    {
        INFO("view " << k);
        CHECK(impostor->extent[k].x == Approx(-2.f));
        CHECK(impostor->extent[k].y == Approx(3.f));
        CHECK(impostor->extent[k].z == Approx(0.f).margin(1e-5));
        CHECK(impostor->extent[k].w == Approx(10.f));
        CHECK(impostor->uv[k].x == Approx(k * 0.1f));
        CHECK(impostor->uv[k].y == Approx(k * 0.1f + 0.05f));
        CHECK(impostor->uv[k].z == Approx(1.f)); // v down: the foot is at the atlas's bottom
        CHECK(impostor->uv[k].w == Approx(0.5f));
    }
}

TEST_CASE("an impostor needs a plane for each of the eight views")
{
    std::string error;
    CHECK_FALSE(MakeImpostor(BillboardAsset(7), error));
    CHECK(error.find("315") != std::string::npos);
    CHECK_FALSE(MakeImpostor(BillboardAsset(kViews, 10.f), error));
    CHECK(error.find("between") != std::string::npos);
}

TEST_CASE("a level's meshes are read only when that level is asked for")
{
    Tree tree;
    std::string error;
    auto files = tree.entries;
    const std::string text = tree.manifest.dump();
    files["manifest.json"] = Bytes(text.begin(), text.end());
    files["meshes/0.bin"][3] = 'X'; // broken, and never read below
    const auto archive = storm::zip::Archive::Open(WriteZip("lazy.bmfoliage", files), error);
    REQUIRE(archive);
    std::optional<Asset> asset = ReadAsset(*archive, error);
    INFO(error);
    REQUIRE(asset);
    CHECK(asset->meshes[0].vertices.empty());
    CHECK(asset->meshes[1].vertices.empty());
    REQUIRE(ReadLevel(*archive, *asset, 1, error));
    CHECK(asset->meshes[1].indices.size() == 6);
    CHECK(asset->meshes[0].vertices.empty());
    CHECK_FALSE(ReadLevel(*archive, *asset, 0, error));
    CHECK_THAT(error, Catch::Contains("meshes/0.bin"));
}

TEST_CASE("a level gives way where the tree takes its screen-height share")
{
    Asset asset;
    asset.levels = {{0, 0.5f}, {1, 0.2f}, {2, 0.08f}};
    // A projection scale of 2 (90° field of view): a tree of height h at distance d takes h / d of the screen.
    const LodBands all = MakeLodBands(asset, 2.f, 1.f, 0);
    CHECK(all.first == 0);
    REQUIRE(all.edges.size() == 3);
    CHECK(all.edges[0] == Approx(2.f)); // half the screen at two heights away
    CHECK(all.edges[1] == Approx(5.f));
    CHECK(all.edges[2] == Approx(12.5f)); // the last mesh level gives way to the impostor
    const LodBands coarse = MakeLodBands(asset, 2.f, 0.5f, 2);
    CHECK(coarse.first == 2);
    REQUIRE(coarse.edges.size() == 1);
    CHECK(coarse.edges[0] == Approx(6.25f));
    CHECK(MakeLodBands(asset, 2.f, 1.f, 7).first == 2); // past the last mesh level: the last one
    // Levels 0 and 3 of an asset without billboards: 1 and 2 are drawn as 0, and 3 never gives way.
    asset.levels = {{0, 0.08f}, {3, 0.f}};
    const LodBands sparse = MakeLodBands(asset, 2.f, 1.f, 2);
    CHECK(sparse.first == 0);
    REQUIRE(sparse.edges.size() == 2);
    CHECK(sparse.edges[0] == Approx(12.5f));
    CHECK(std::isinf(sparse.edges[1]));
    CHECK(MakeLodBands(asset, 2.f, 1.f, 3).first == 1);
}

TEST_CASE("across a level's edge every pixel is drawn by exactly one of the two levels")
{
    const float share = 0.1f, edge = 40.f;
    for (float distance = 30.f; distance < 50.f; distance += 0.37f)
    {
        const float nearer = FadeCode(distance, 10.f, edge, share), farther = FadeCode(distance, edge, 200.f, share);
        INFO("distance " << distance);
        CHECK(InBand(distance, 10.f, edge, share) == (nearer != 3.f));
        CHECK(InBand(distance, edge, 200.f, share) == (farther != 0.f));
        for (float noise = 0.f; noise < 1.f; noise += 0.0625f)
            CHECK(FadeDraws(nearer, noise) != FadeDraws(farther, noise));
    }
    CHECK(FadeCode(5.f, 0.f, edge, share) == 1.f); // no near edge: drawn from the camera
    CHECK_FALSE(InBand(15.f, 20.f, 20.f, share));  // an empty band draws nothing
}

TEST_CASE("a texture's levels finer than the screen are left out")
{
    // Two triangles of one square metre each: one takes the whole texture's half, the other a quarter of its sides.
    Mesh mesh;
    const auto vertex = [](float x, float y, float u, float v) {
        return MeshVertex{{x, y, 0}, {0, 0, 1}, {u, v}, 1, 0};
    };
    mesh.vertices = {vertex(0, 0, 0, 0), vertex(1, 0, 1, 0), vertex(0, 1, 0, 1)};
    mesh.indices = {0, 1, 2};
    CHECK(UvDensity(mesh) == Approx(1.f));
    mesh.vertices.insert(mesh.vertices.end(), {vertex(0, 0, 0, 0), vertex(1, 0, 0.25f, 0), vertex(0, 1, 0, 0.25f)});
    mesh.indices.insert(mesh.indices.end(), {3, 4, 5});
    CHECK(UvDensity(mesh) == Approx(0.25f)); // the looser half counts
    CHECK(UvDensity(Mesh{}) == 0.f);

    CHECK(UnseenLevels(2048, 2048, 1.f, 1025.f) == 0); // the next level would be short of a texel a pixel
    CHECK(UnseenLevels(2048, 2048, 1.f, 1024.f) == 1);
    CHECK(UnseenLevels(2048, 2048, 0.25f, 256.f) == 1);
    CHECK(UnseenLevels(1024, 1024, 1.f, 32.f) == 5);
    CHECK(UnseenLevels(2048, 2048, 0.f, 32.f) == 0);
    CHECK(UnseenLevels(2048, 2048, 1.f, 0.f) == 0); // any distance: every level
}

TEST_CASE("a mesh is mirrored into the engine's frame with its winding kept facing out")
{
    Mesh mesh;
    mesh.vertices = {{{0, 0, 1}, {0, 0, 1}, {0.25f, 0.f}, 1, 0},
                     {{1, 0, 1}, {0, 0, 1}, {1.f, 0.f}, 1, 0},
                     {{0, 1, 1}, {0, 0, 1}, {0.f, 1.f}, 1, 0}};
    mesh.indices = {0, 1, 2}; // counter-clockwise seen from +z, the side its normal faces
    mesh.attributes.assign(3 * kAttributeChannels * 2, 0.f);
    // Vertex 1's leaf card: anchored at the source's (x 0.5, y -2, z 3) (z up), a leaf.
    float *leaf = mesh.attributes.data() + kAttributeChannels * 2;
    leaf[4] = 0.5f, leaf[5] = -2.f, leaf[6] = 3.f, leaf[33] = 4.f;
    std::vector<DrawVertex> vertices;
    std::vector<uint16_t> indices;
    ConvertMesh(mesh, vertices, indices);
    REQUIRE(vertices.size() == 3);
    CHECK(vertices[1].position[2] == -1.f);
    CHECK(vertices[1].normal[2] == -1.f);
    CHECK(vertices[0].uv[0] == 0.25f);
    CHECK(vertices[2].uv[1] == 0.f);
    // The anchor in the engine's frame: up is the source's z, and the source's y becomes z (mirrored with the mesh).
    CHECK(vertices[1].anchor[0] == 0.5f);
    CHECK(vertices[1].anchor[1] == 3.f);
    CHECK(vertices[1].anchor[2] == -2.f);
    CHECK(vertices[1].anchor[3] == 4.f);
    // Seen from -z (where the normal now faces) the triangle must still turn the same way.
    const auto turn = [&](size_t a, size_t b, size_t c) {
        const glm::vec2 p(vertices[a].position[0], vertices[a].position[1]),
            q(vertices[b].position[0], vertices[b].position[1]), r(vertices[c].position[0], vertices[c].position[1]);
        // Seen from -z the x axis runs the other way.
        return -((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x));
    };
    CHECK(turn(indices[0], indices[1], indices[2]) > 0.f);
}
