// Caribbean Legend's foliage files (README.md): the settings, a place's trees and a tree asset. Each reader checks its
// whole input and refuses it with the first problem named; what it returns is trusted from then on.
#pragma once

#include <storm_glm.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace storm::zip
{
class Archive;
}

namespace storm::foliage
{

// Resource/INI/foliage.json: the keys this engine draws with.
struct Settings
{
    bool enabled = false;
    float draw_distance = 0, impostor_distance = 0, lod_scale = 0; // land, metres
    float island_draw_distance = 0, island_density = 0;            // islands seen from the sea; density 0..1
    // The wind (render::EffectsSway::Foliage): on land and, for the island's trees seen from the sea, its twin.
    struct Wind
    {
        bool enabled = true;
        // `lean` the trunk's (a file without its key: `bend`), `bend` the boughs', `flutter` the leaves'.
        float scale = 0, speed = 0, lean = 0, bend = 0, flutter = 0, detail_distance = 0;
    } land_wind, island_wind;
    // How the trees' material looks (as Caribbean Legend's material expects): the albedo through
    // brightness, saturation and contrast about 0.18; the ambient's occlusion the SubsurfaceAo map's alpha to the power
    // ao_strength; the roughness the NormalGloss map's 1 - alpha times roughness_scale; the normal map's slope times
    // normal_strength; the sun through the leaves the SubsurfaceAo colour times brightness times transmission; the
    // albedo (and its alpha test) is sampled mip_bias levels finer (negative) or coarser; a file without the key: 0.
    struct Look
    {
        float brightness = 1, saturation = 1, contrast = 1, ao_strength = 1, roughness_scale = 1, normal_strength = 1,
              transmission = 0, mip_bias = 0;
        // A file with this key means its look by newer rules (render::EffectsFoliageLook::shade_ao_strength).
        std::optional<float> shade_ao_strength;
        std::array<float, 3> crown_color{}; // with color_mode 1 of such a file: one colour over the leaves' own
        float crown_strength = 0;
    } land_look, island_look;
    // The trees' sun shadows on land: whether they cast, and how far from the shadowed region's centre (metres).
    struct Shadows
    {
        bool enabled = false;
        float distance = 0;
    } land_shadows;
};
std::optional<Settings> ReadSettings(std::string_view json, std::string &error);

// <folder>.foliage: the trees of one location or island model folder, in the world frame.
struct Instance
{
    uint32_t asset = 0; // index into Place::assets
    uint32_t rank = 0;  // the id's rank (selection.hpp)
    glm::mat4 transform{};
};
struct Place
{
    std::vector<std::string> assets; // resources as written, lower case: "foliage/<name>.bmfoliage"
    std::vector<Instance> instances;
};
std::optional<Place> ReadPlace(std::string_view json, std::string &error);
// Adds the trees of `more` to `place`; an asset both name is there once.
void AddPlace(Place &place, const Place &more);
// The game path of an asset a place names ("foliage/<name>.bmfoliage"), as the engine opens and reports it.
inline std::string AssetGamePath(std::string_view resource)
{
    return "resource\\models\\" + std::string(resource);
}

// Models/Foliage/<name>.bmfoliage: a zip of a manifest, the meshes of every level, their per-vertex attributes and the
// DDS textures.
inline constexpr size_t kAttributeChannels = 18; // two floats each, in the order of kChannelNames
extern const std::array<std::string_view, kAttributeChannels> kChannelNames;

struct MeshVertex
{
    float position[3]; // metres, y up
    float normal[3];
    float uv[2];
    float occlusion;
    uint32_t color; // RGBA8
};
static_assert(sizeof(MeshVertex) == 40);

struct Material
{
    std::string name;
    bool two_sided = false;
    bool billboard = false; // the last level's atlas of views
    float alpha_cutoff = 0;
    float roughness_scale = 1;                      // times the look's
    std::string color, normal_gloss, subsurface_ao; // texture entries of the archive
};
struct Mesh
{
    uint32_t lod = 0, material = 0;
    std::string geometry, attributes_entry; // archive entries, read by ReadLevel
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices; // triangle list
    std::vector<float> attributes; // kAttributeChannels * 2 per vertex
};
struct Texture
{
    std::string path, sha256;
    uint32_t bytes = 0;
};
// A level of detail drawn as a mesh, until the tree takes less than `until` of the screen's height (0: it never gives
// way). An asset may skip level numbers: a missing level is drawn as the nearest finer one.
struct MeshLevel
{
    uint32_t lod = 0;
    float until = 0;
};
struct Asset
{
    std::string name;
    std::vector<MeshLevel> levels;     // finest first, at least one
    std::optional<uint32_t> billboard; // the billboard level, coarser than every mesh level
    std::vector<Material> materials;
    std::vector<Mesh> meshes;
    std::vector<Texture> textures;
};
// The manifest: every mesh named, none read (ReadLevel).
std::optional<Asset> ReadAsset(const zip::Archive &archive, std::string &error);
// Reads the meshes of level `lod` that are not read yet; false with the problem named (those meshes stay unread).
bool ReadLevel(const zip::Archive &archive, Asset &asset, uint32_t lod, std::string &error);

} // namespace storm::foliage
