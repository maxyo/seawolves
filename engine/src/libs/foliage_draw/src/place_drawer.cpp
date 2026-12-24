#include "storm/foliage/place_drawer.hpp"

#include "core.h"
#include "foliage_files.hpp"
#include "impostor.hpp"
#include "lods.hpp"
#include "selection.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/instances.hpp"
#include "storm/render/sway.hpp"
#include "v_file_service.h"
#include "zip_archive.hpp"

#include <renderer.h>
#include <glm/gtc/matrix_access.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>

namespace storm::foliage
{
namespace
{

// What each preset draws (0 Низкая, 1 Средняя, 2 Высокая): the one table to tune on phones. Distances are capped by
// foliage.json's own; the islands' share multiplies the game's and the player's. Trees nearer than the mesh distance
// are drawn as meshes from `first_level` on, their levels changing at the asset's screen heights times `lod_scale`
// (times foliage.json's); farther ones are impostors. The land numbers hold the trees' triangles in Caribbean Legend's
// densest jungle (Jungle6, follow camera, 1280x720) at 113k / 271k / 422k; Высокая with meshes to 100 m at full
// levels drew 810k there.
struct PresetBands
{
    float land_distance;   // impostors on land, metres
    float island_distance; // impostors of an island seen from the sea, metres
    float island_share;
    float land_meshes, island_meshes; // metres
    uint32_t first_level;
    float lod_scale;
};
constexpr std::array<PresetBands, 3> kPresets{{
    {300.f, 2000.f, 0.5f, 40.f, 0.f, 2, 0.5f},
    {500.f, 3500.f, 1.f, 50.f, 150.f, 1, 0.5f},
    {700.f, 5000.f, 1.f, 70.f, 250.f, 0, 0.5f},
}};
// An asset without billboards ends where it takes this share of the screen's height (7 of 720 lines).
constexpr float kLeastScreenHeight = 0.01f;
// Textures come without the top mip levels nobody sees (UnseenLevels): a metre a metre away takes this much of a screen
// of 1080 lines with the locations' camera (its vertical scale 2.375); in Jungle2 of the 2.0.3 files 438 MB become 310.
constexpr float kPixelsPerMetre = 1283.f;
// The cross-fades between levels and at the far end, a share of their distance.
constexpr float kFadeShare = 0.1f;
// The impostor's quad: corners in a_position.xy (render/instances.hpp).
struct Corner
{
    float x, y, z, nx, ny, nz, u, v;
};
constexpr Corner kQuad[4] = {
    {0, 0, 0, 0, 0, -1, 0, 0}, {1, 0, 0, 0, 0, -1, 1, 0}, {0, 1, 0, 0, 0, -1, 0, 1}, {1, 1, 0, 0, 0, -1, 1, 1}};
constexpr uint16_t kQuadIndices[6] = {0, 1, 2, 2, 1, 3};
// A mesh level's vertex (lods.hpp DrawVertex): the second coordinates carry its occlusion, the third its leaf anchor.
constexpr uint32_t kMeshFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX3 | D3DFVF_TEXCOORDSIZE4(2);
// Cells of the grid the trees are picked by (DESIGN: a land location is a few hundred metres, an island kilometres).
constexpr float kLandCell = 64.f, kIslandCell = 256.f;

std::string ReadText(const std::filesystem::path &path)
{
    std::ifstream stream(path, std::ios::binary);
    return stream ? std::string(std::istreambuf_iterator<char>(stream), {}) : std::string();
}

std::filesystem::path ResourcePath(const std::string &game_path)
{
    return std::filesystem::u8path(fio->ConvertPathResource(game_path.c_str()));
}

// foliage.json, read once per session; nullopt when the game has none or it is broken (logged).
const std::optional<Settings> &GameSettings()
{
    static const std::optional<Settings> settings = [] {
        constexpr const char *kFile = "resource\\ini\\foliage.json";
        const std::filesystem::path path = ResourcePath(kFile);
        if (!std::filesystem::exists(path))
            return std::optional<Settings>();
        std::string error;
        std::optional<Settings> read = ReadSettings(ReadText(path), error);
        if (!read)
            spdlog::error("foliage: {}: {}: no trees are drawn", kFile, error);
        else if (!read->enabled)
            spdlog::info("foliage: {} turns the trees off", kFile);
        return read;
    }();
    return settings;
}

struct MeshDraw
{
    uint32_t material = 0;
    int32_t vertices = -1, indices = -1; // renderer buffers
    uint32_t vertex_count = 0, triangles = 0;
};
struct MaterialDraw
{
    int32_t color = -1, normal = -1, subsurface = -1; // renderer textures, made when a level using them is first drawn
    bool tried = false;
    float uv_density = INFINITY; // the loosest of the meshes read (UvDensity)
};

struct AssetDraw
{
    std::string game_path;
    std::optional<zip::Archive> archive;
    Asset asset;
    std::optional<Impostor> impostor; // none: its last mesh level is drawn as far as it goes
    float height = 0;
    glm::vec3 center{}; // a sphere around the whole tree, in its own frame
    float radius = 0;
    int32_t color = -1, normal = -1, subsurface = -1; // the impostor's textures
    render::ImpostorViews views;
    std::shared_ptr<render::InstanceBuffer> buffer, mesh_buffer;
    std::vector<glm::vec4> records; // of the trees drawn now
    uint32_t count = 0;
    float largest = 1;                         // the largest scale of its instances
    std::vector<std::vector<MeshDraw>> levels; // per Asset::levels: its meshes once read
    std::vector<MaterialDraw> materials;
    std::vector<uint32_t> near_trees;                  // place instances in the cells its meshes reach
    std::vector<std::vector<glm::vec4>> level_records; // per Asset::levels, this frame
    std::vector<glm::vec4> mesh_records;               // the levels' records one after another
    struct Run
    {
        uint32_t first = 0, count = 0; // records
    };
    std::vector<Run> level_runs; // per Asset::levels
    bool mirrored = false;       // some instance is: its triangles turn the other way
};

void ReleaseAsset(VRenderer &renderer, AssetDraw &asset)
{
    renderer.TextureRelease(asset.color);
    renderer.TextureRelease(asset.normal);
    renderer.TextureRelease(asset.subsurface);
    for (const MaterialDraw &material : asset.materials)
    {
        renderer.TextureRelease(material.color);
        renderer.TextureRelease(material.normal);
        renderer.TextureRelease(material.subsurface);
    }
    for (const std::vector<MeshDraw> &level : asset.levels)
        for (const MeshDraw &mesh : level)
        {
            renderer.ReleaseVertexBuffer(mesh.vertices);
            renderer.ReleaseIndexBuffer(mesh.indices);
        }
}

// resource\models\<folder>\ of a folder as the scripts write it; empty for none.
std::string FolderPath(std::string_view models_folder)
{
    while (!models_folder.empty() && (models_folder.back() == '\\' || models_folder.back() == '/'))
        models_folder.remove_suffix(1);
    return models_folder.empty() ? std::string() : "resource\\models\\" + std::string(models_folder) + "\\";
}

std::string VariantPath(const std::string &folder_path, std::string_view model)
{
    return folder_path + std::string(model) + ".variant.foliage";
}

} // namespace

struct PlaceDrawer::State
{
    VRenderer *renderer = nullptr;
    std::string name;
    Scene scene = Scene::Land;
    Place place;
    Cells cells;
    std::vector<std::optional<AssetDraw>> assets; // per Place::assets; empty: that asset is not drawn (logged)
    glm::vec3 center{};
    float radius = 0;
    // What the drawn set was picked for.
    glm::vec2 picked_at{INFINITY};
    float picked_distance = -1, picked_share = -1;
    int preset = 2;
    bool past_far_plane_logged = false;
    bool casting = false; // the trees are the sun's still casters (render::SetEffectsFoliageCasters)

    ~State()
    {
        if (casting)
            render::SetEffectsFoliageCasters({}, 0.f);
        for (std::optional<AssetDraw> &asset : assets)
            if (asset)
                ReleaseAsset(*renderer, *asset);
    }

    float distance() const
    {
        const Settings &settings = *GameSettings();
        const PresetBands &bands = kPresets[preset];
        return scene == Scene::Land ? std::min(bands.land_distance, settings.draw_distance)
                                    : std::min(bands.island_distance, settings.island_draw_distance);
    }
    float mesh_distance() const
    {
        const PresetBands &bands = kPresets[preset];
        return scene == Scene::Background ? 0.f
               : scene == Scene::Island   ? bands.island_meshes
                                          : std::min(bands.land_meshes, GameSettings()->impostor_distance);
    }
    // How far an asset's meshes are drawn: to where the impostors take over, or as far as the place's trees.
    float mesh_distance(const AssetDraw &asset) const
    {
        return asset.impostor || scene != Scene::Land ? mesh_distance() : distance();
    }
    LodBands bands(const AssetDraw &asset, float projection_scale) const
    {
        LodBands made =
            MakeLodBands(asset.asset, projection_scale, kPresets[preset].lod_scale * GameSettings()->lod_scale,
                         kPresets[preset].first_level);
        if (!asset.impostor)
            made.edges.back() = projection_scale / (2.f * kLeastScreenHeight);
        return made;
    }
    float share() const
    {
        return scene == Scene::Land ? 1.f
                                    : GameSettings()->island_density * PlayerDensity() * kPresets[preset].island_share;
    }
    void pick(const glm::vec2 &camera, float reach, float drawn_share);
    void load_levels();
    void cast_shadows(bool on);
    void place_meshes(const glm::vec3 &camera, const glm::vec3 &offset, const glm::mat4 &view_projection,
                      float projection_scale);
};

namespace
{

// One of the archive's textures through the renderer's texture service; -1 when it cannot be read (logged).
// `uv_density`, `nearest`: how dense the texture lies on what is drawn and how near that comes to the camera, metres;
// 0: any distance.
int32_t LoadTexture(VRenderer &renderer, const AssetDraw &asset, const std::string &entry, bool material_map,
                    float uv_density, float nearest)
{
    std::string error;
    std::optional<std::vector<uint8_t>> bytes = asset.archive->read(entry, error);
    if (!bytes)
    {
        spdlog::error("foliage: {}: {}: {}", asset.game_path, entry, error);
        return -1;
    }
    uint32_t unseen = 0;
    if (nearest > 0.f && std::isfinite(uv_density) && bytes->size() >= 20)
    {
        uint32_t size[2]; // a DDS header's height and width
        std::memcpy(size, bytes->data() + 12, sizeof(size));
        unseen = UnseenLevels(size[1], size[0], uv_density / asset.largest, kPixelsPerMetre / nearest);
    }
    // The archive's textures are named by their content: one texture for every asset that has it as sharp.
    const std::string name = "foliage\\" + (unseen > 0 ? std::to_string(unseen) + "\\" : std::string()) + entry;
    const int32_t texture = renderer.TextureCreateFromFile(name.c_str(), std::move(*bytes), unseen);
    if (texture >= 0 && material_map)
        render::DeclareMaterialMap(renderer.GetTextureFromID(texture));
    return texture;
}

// `largest`: the largest scale of its instances; `nearest`: the nearest its impostors are drawn, metres.
std::optional<AssetDraw> LoadAsset(VRenderer &renderer, const std::string &resource, float largest, float nearest)
{
    AssetDraw draw;
    draw.largest = largest;
    draw.game_path = AssetGamePath(resource);
    std::string error;
    draw.archive = zip::Archive::Open(ResourcePath(draw.game_path), error);
    std::optional<Asset> asset = draw.archive ? ReadAsset(*draw.archive, error) : std::nullopt;
    const uint32_t coarsest = asset ? asset->billboard.value_or(asset->levels.back().lod) : 0;
    if (!asset || !ReadLevel(*draw.archive, *asset, coarsest, error))
    {
        spdlog::error("foliage: {}: {}: its trees are not drawn", draw.game_path, error);
        return std::nullopt;
    }
    draw.asset = std::move(*asset);
    if (draw.asset.billboard)
    {
        draw.impostor = MakeImpostor(draw.asset, error);
        if (!draw.impostor)
            spdlog::info("foliage: {}: {}: it is drawn as meshes at every distance", draw.game_path, error);
    }
    if (draw.impostor)
    {
        const Material &material = draw.asset.materials[draw.impostor->material];
        float density = INFINITY;
        for (const Mesh &mesh : draw.asset.meshes)
            if (mesh.lod == coarsest)
                density = std::min(density, UvDensity(mesh));
        draw.color = LoadTexture(renderer, draw, material.color, false, density, nearest);
        draw.normal = LoadTexture(renderer, draw, material.normal_gloss, true, density, nearest);
        draw.subsurface = LoadTexture(renderer, draw, material.subsurface_ao, false, density, nearest);
        if (draw.color < 0 || draw.normal < 0 || draw.subsurface < 0)
        {
            renderer.TextureRelease(draw.color);
            renderer.TextureRelease(draw.normal);
            renderer.TextureRelease(draw.subsurface);
            return std::nullopt;
        }
        draw.views.extent = draw.impostor->extent;
        draw.views.uv = draw.impostor->uv;
        draw.height = draw.impostor->height;
    }
    // The level read above, the coarsest there is, spans the tree.
    glm::vec3 low(INFINITY), high(-INFINITY);
    for (const Mesh &mesh : draw.asset.meshes)
        for (const MeshVertex &vertex : mesh.vertices)
        {
            const glm::vec3 position(vertex.position[0], vertex.position[1], -vertex.position[2]);
            low = glm::min(low, position);
            high = glm::max(high, position);
        }
    draw.center = (low + high) * 0.5f;
    draw.radius = glm::distance(low, high) * 0.5f;
    if (!draw.impostor)
        draw.height = high.y;
    draw.buffer = render::MakeInstanceBuffer(2);
    draw.mesh_buffer = render::MakeInstanceBuffer(3);
    draw.levels.resize(draw.asset.levels.size());
    draw.materials.resize(draw.asset.materials.size());
    draw.level_records.resize(draw.asset.levels.size());
    draw.level_runs.resize(draw.asset.levels.size());
    return draw;
}

// Reads the asset's mesh level Asset::levels[`level`] and makes its buffers; false when it cannot be read (logged).
bool LoadLevel(VRenderer &renderer, AssetDraw &asset, size_t level)
{
    const uint32_t lod = asset.asset.levels[level].lod;
    std::string error;
    if (!ReadLevel(*asset.archive, asset.asset, lod, error))
    {
        spdlog::error("foliage: {}: {}: its level {} is not drawn", asset.game_path, error, lod);
        return false;
    }
    std::vector<DrawVertex> vertices;
    std::vector<uint16_t> indices;
    for (Mesh &mesh : asset.asset.meshes)
    {
        if (mesh.lod != lod)
            continue;
        asset.materials[mesh.material].uv_density =
            std::min(asset.materials[mesh.material].uv_density, UvDensity(mesh));
        ConvertMesh(mesh, vertices, indices);
        MeshDraw draw{.material = mesh.material,
                      .vertex_count = static_cast<uint32_t>(vertices.size()),
                      .triangles = static_cast<uint32_t>(indices.size() / 3)};
        draw.vertices = renderer.CreateVertexBuffer(kMeshFvf, vertices.size() * sizeof(DrawVertex), D3DUSAGE_WRITEONLY);
        draw.indices = renderer.CreateIndexBuffer(indices.size() * sizeof(uint16_t));
        void *vertex_data = draw.vertices >= 0 ? renderer.LockVertexBuffer(draw.vertices) : nullptr;
        void *index_data = draw.indices >= 0 ? renderer.LockIndexBuffer(draw.indices) : nullptr;
        if (vertex_data)
        {
            std::memcpy(vertex_data, vertices.data(), vertices.size() * sizeof(DrawVertex));
            renderer.UnLockVertexBuffer(draw.vertices);
        }
        if (index_data)
        {
            std::memcpy(index_data, indices.data(), indices.size() * sizeof(uint16_t));
            renderer.UnLockIndexBuffer(draw.indices);
        }
        asset.levels[level].push_back(draw);
        // The GPU copy is all that is drawn from now on.
        mesh.vertices = {};
        mesh.indices = {};
        mesh.attributes = {};
        if (!vertex_data || !index_data)
        {
            spdlog::error("foliage: {}: no buffers for level {}: it is not drawn", asset.game_path, lod);
            return false;
        }
    }
    return true;
}

// A mesh material's textures, made when first asked for. Its meshes stand a metre from the camera at the nearest.
const MaterialDraw &MaterialTextures(VRenderer &renderer, AssetDraw &asset, uint32_t index)
{
    const Material &material = asset.asset.materials[index];
    MaterialDraw &textures = asset.materials[index];
    if (!textures.tried)
    {
        textures.tried = true;
        textures.color = LoadTexture(renderer, asset, material.color, false, textures.uv_density, 1.f);
        textures.normal = LoadTexture(renderer, asset, material.normal_gloss, true, textures.uv_density, 1.f);
        textures.subsurface = LoadTexture(renderer, asset, material.subsurface_ao, false, textures.uv_density, 1.f);
    }
    return textures;
}

} // namespace

void PlaceDrawer::State::pick(const glm::vec2 &camera, float reach, float drawn_share)
{
    picked_at = camera;
    picked_distance = reach;
    picked_share = drawn_share;
    for (std::optional<AssetDraw> &asset : assets)
        if (asset)
        {
            asset->records.clear();
            asset->near_trees.clear();
        }
    const uint64_t limit = RankLimit(drawn_share);
    // The camera moves up to a quarter of a cell before the next pick.
    const auto mesh_reach = [this](const AssetDraw &asset) {
        return mesh_distance(asset) * (1.f + kFadeShare) + cells.size * 0.25f;
    };
    // A cell is taken when its nearest point is within the distance; the shader fades each tree by its own.
    for (uint32_t row = 0; row < cells.rows; ++row)
        for (uint32_t column = 0; column < cells.columns; ++column)
        {
            const glm::vec2 low = cells.origin + glm::vec2(column, row) * cells.size;
            const glm::vec2 nearest = glm::clamp(camera, low, low + cells.size);
            const float cell_distance = glm::distance(nearest, camera);
            if (cell_distance > reach)
                continue;
            for (const uint32_t index : cells.drawn(place, row * cells.columns + column, limit))
            {
                const Instance &instance = place.instances[index];
                std::optional<AssetDraw> &asset = assets[instance.asset];
                if (!asset)
                    continue;
                const glm::mat4 &t = instance.transform;
                asset->records.emplace_back(glm::vec3(t[3]), glm::length(glm::vec3(t[1])));
                asset->records.emplace_back(t[0].x, t[0].z, t[2].x, t[2].z);
                if (cell_distance <= mesh_reach(*asset))
                    asset->near_trees.push_back(index);
            }
        }
    for (std::optional<AssetDraw> &asset : assets)
        if (asset)
        {
            asset->count = static_cast<uint32_t>(asset->records.size() / 2);
            render::UpdateInstanceBuffer(*asset->buffer, asset->records);
        }
}

// On land on «Высокая» the trees cast the sun's shadows as still casters (the game draws its trees into its sun map,
// cut by their alpha): each tree's coarsest mesh level, its cards cut by their textures, the bark solid. Jungle6: 1.18M
// triangles, 53 MB of tiles, built in 0.6 s on a desktop; the billboard level (13k triangles) shaded the whole floor.
void PlaceDrawer::State::cast_shadows(bool on)
{
    if (on == casting)
        return;
    casting = on;
    if (!on)
    {
        render::SetEffectsFoliageCasters({}, 0.f);
        return;
    }
    std::vector<glm::vec3> positions;
    std::vector<std::array<float, 2>> uvs;
    std::vector<uint32_t> indices;
    std::vector<render::EffectsLocationGeometry::Surface> surfaces;
    for (size_t a = 0; a < assets.size(); ++a)
    {
        std::optional<AssetDraw> &asset = assets[a];
        if (!asset)
            continue;
        const uint32_t lod = asset->asset.levels.back().lod;
        std::string error;
        if (!ReadLevel(*asset->archive, asset->asset, lod, error))
        {
            spdlog::error("foliage: {}: {}: its trees cast no shadow", asset->game_path, error);
            continue;
        }
        for (Mesh &mesh : asset->asset.meshes)
        {
            if (mesh.lod != lod)
                continue;
            const Material &material = asset->asset.materials[mesh.material];
            const MaterialDraw &textures = MaterialTextures(*renderer, *asset, mesh.material);
            const auto first_index = static_cast<uint32_t>(indices.size());
            for (const Instance &instance : place.instances)
            {
                if (instance.asset != a)
                    continue;
                const auto base = static_cast<uint32_t>(positions.size());
                for (const MeshVertex &v : mesh.vertices)
                {
                    positions.emplace_back(instance.transform *
                                           glm::vec4(v.position[0], v.position[1], -v.position[2], 1.f));
                    uvs.push_back({v.uv[0], 1.f - v.uv[1]});
                }
                for (const uint32_t index : mesh.indices)
                    indices.push_back(base + index);
            }
            // The cards (two-sided) are cut by their alpha; the bark is solid.
            if (material.two_sided && textures.color >= 0)
                surfaces.push_back({first_index, static_cast<uint32_t>(indices.size()) - first_index,
                                    renderer->GetTextureFromID(textures.color)});
            mesh.vertices = {};
            mesh.indices = {};
            mesh.attributes = {};
        }
    }
    render::SetEffectsFoliageCasters(
        {.name = name, .positions = positions, .uvs = uvs, .indices = indices, .surfaces = surfaces},
        GameSettings()->land_shadows.distance);
}

void PlaceDrawer::State::load_levels()
{
    if (mesh_distance() <= 0.f)
        return;
    for (std::optional<AssetDraw> &asset : assets)
        if (asset)
            for (size_t level = bands(*asset, 1.f).first; level < asset->levels.size(); ++level)
                if (asset->levels[level].empty() && !LoadLevel(*renderer, *asset, level))
                    break;
}

// Each tree near the camera into the levels whose band holds it (lods.hpp: the shader fades it by the same edges).
void PlaceDrawer::State::place_meshes(const glm::vec3 &camera, const glm::vec3 &offset,
                                      const glm::mat4 &view_projection, float projection_scale)
{
    // The four side planes of the view (Gribb, Hartmann), in the frame of the camera's position.
    std::array<glm::vec4, 4> planes;
    for (int i = 0; i < 4; ++i)
    {
        const glm::vec4 row = glm::row(view_projection, i / 2);
        const glm::vec4 plane = glm::row(view_projection, 3) + (i % 2 ? -row : row);
        planes[i] = plane / glm::length(glm::vec3(plane));
    }
    for (std::optional<AssetDraw> &asset : assets)
    {
        if (!asset)
            continue;
        const float cap = mesh_distance(*asset);
        const LodBands bands = this->bands(*asset, projection_scale);
        for (std::vector<glm::vec4> &records : asset->level_records)
            records.clear();
        for (const uint32_t index : asset->near_trees)
        {
            const glm::mat4 &t = place.instances[index].transform;
            const float scale_y = glm::length(glm::vec3(t[1]));
            const float distance = glm::distance(glm::vec3(t[3]) + offset, camera);
            const float height = asset->height * scale_y;
            const glm::vec3 middle = glm::vec3(t * glm::vec4(asset->center, 1.f)) + offset - camera;
            // The wind bends a tree a little past its sphere.
            const float radius =
                1.1f * asset->radius * std::max({glm::length(glm::vec3(t[0])), scale_y, glm::length(glm::vec3(t[2]))});
            if (std::any_of(planes.begin(), planes.end(), [&](const glm::vec4 &plane) {
                    return glm::dot(glm::vec3(plane), middle) + plane.w < -radius;
                }))
                continue;
            for (size_t i = 0; i < bands.edges.size(); ++i)
            {
                const float near_edge = i == 0 ? 0.f : std::min(bands.edges[i - 1] * height, cap);
                const float far_edge = std::min(bands.edges[i] * height, cap);
                if (!InBand(distance, near_edge, far_edge, kFadeShare))
                    continue;
                std::vector<glm::vec4> &records = asset->level_records[bands.first + i];
                for (int row = 0; row < 3; ++row)
                    records.push_back(glm::row(t, row));
            }
        }
        asset->mesh_records.clear();
        for (size_t level = 0; level < asset->level_records.size(); ++level)
        {
            const std::vector<glm::vec4> &records = asset->level_records[level];
            asset->level_runs[level] = {static_cast<uint32_t>(asset->mesh_records.size() / 3),
                                        static_cast<uint32_t>(records.size() / 3)};
            asset->mesh_records.insert(asset->mesh_records.end(), records.begin(), records.end());
        }
        render::UpdateInstanceBuffer(*asset->mesh_buffer, asset->mesh_records);
    }
}

PlaceDrawer::PlaceDrawer(std::unique_ptr<State> state) : state_(std::move(state))
{
}

PlaceDrawer::~PlaceDrawer() = default;

bool PlaceDrawer::HasVariant(std::string_view models_folder, std::string_view model)
{
    return std::filesystem::exists(ResourcePath(VariantPath(FolderPath(models_folder), model)));
}

std::unique_ptr<PlaceDrawer> PlaceDrawer::Load(VRenderer &renderer, std::string_view models_folder, Scene scene,
                                               std::span<const std::string> variants)
{
    const std::optional<Settings> &settings = GameSettings();
    if (!settings || !settings->enabled)
        return nullptr;
    const std::string folder = FolderPath(models_folder);
    if (folder.empty())
        return nullptr;
    const std::string stem = folder + folder.substr(folder.find_last_of("\\/", folder.size() - 2) + 1);
    std::vector<std::string> files = {stem.substr(0, stem.size() - 1) +
                                      (scene == Scene::Background ? ".background.foliage" : ".foliage")};
    for (const std::string &model : variants)
        files.push_back(VariantPath(folder, model));
    const auto begun = std::chrono::steady_clock::now();
    auto state = std::make_unique<State>();
    for (const std::string &file : files)
    {
        const std::filesystem::path path = ResourcePath(file);
        if (!std::filesystem::exists(path))
            continue;
        std::string error;
        const std::optional<Place> place = ReadPlace(ReadText(path), error);
        if (!place)
        {
            spdlog::error("foliage: {}: {}: its trees are not drawn", file, error);
            continue;
        }
        AddPlace(state->place, *place);
        state->name += (state->name.empty() ? "" : " + ") + file;
    }
    if (state->place.instances.empty())
        return nullptr;
    state->renderer = &renderer;
    state->scene = scene;
    state->cells = BuildCells(state->place, scene == Scene::Land ? kLandCell : kIslandCell);
    std::vector<float> largest(state->place.assets.size(), 0.f);
    for (const Instance &instance : state->place.instances)
        for (int axis = 0; axis < 3; ++axis)
            largest[instance.asset] =
                std::max(largest[instance.asset], glm::length(glm::vec3(instance.transform[axis])));
    // The nearest an impostor stands on land on any preset; islands are drawn as impostors from anywhere on some.
    const float nearest =
        scene == Scene::Land ? std::ranges::min(kPresets, {}, &PresetBands::land_meshes).land_meshes : 0.f;
    size_t drawn_assets = 0;
    for (size_t a = 0; a < state->place.assets.size(); ++a)
    {
        state->assets.push_back(LoadAsset(renderer, state->place.assets[a], largest[a], nearest));
        drawn_assets += state->assets.back().has_value();
    }
    glm::vec3 low(INFINITY), high(-INFINITY);
    float tallest = 0;
    for (const Instance &instance : state->place.instances)
    {
        low = glm::min(low, glm::vec3(instance.transform[3]));
        high = glm::max(high, glm::vec3(instance.transform[3]));
        std::optional<AssetDraw> &asset = state->assets[instance.asset];
        if (!asset)
            continue;
        asset->mirrored = asset->mirrored || glm::determinant(glm::mat3(instance.transform)) < 0.f;
        tallest = std::max(tallest, asset->height * glm::length(glm::vec3(instance.transform[1])));
    }
    state->preset = std::clamp(render::CurrentEffectsPreset(), 0, static_cast<int>(kPresets.size()) - 1);
    state->load_levels();
    state->center = (low + high) * 0.5f;
    state->radius = glm::distance(low, high) * 0.5f + tallest;
    spdlog::info(
        "foliage: {}: {} trees of {} assets ({} drawn), read in {} ms", state->name, state->place.instances.size(),
        state->place.assets.size(), drawn_assets,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun).count());
    return std::unique_ptr<PlaceDrawer>(new PlaceDrawer(std::move(state)));
}

void PlaceDrawer::Draw(const glm::vec3 &offset)
{
    State &s = *state_;
    VRenderer &rs = *s.renderer;
    // The preset switches at a Present (the options screen, a sweep's variant): the next frame draws its bands.
    const int preset = std::clamp(render::CurrentEffectsPreset(), 0, static_cast<int>(kPresets.size()) - 1);
    if (preset != s.preset)
    {
        s.preset = preset;
        s.load_levels();
    }
    s.cast_shadows(s.scene == Scene::Land && s.preset == 2 && GameSettings()->land_shadows.enabled);
    glm::vec3 camera, angles;
    float perspective = 0;
    rs.GetCamera(camera, angles, perspective);
    D3DMATRIX projection, view;
    rs.GetTransform(D3DTS_PROJECTION, &projection);
    rs.GetTransform(D3DTS_VIEW, &view);
    const glm::vec2 at(camera.x - offset.x, camera.z - offset.z);
    const float reach = s.distance(), share = s.share();
    float near_plane = 0, far_plane = 0;
    rs.GetNearFarPlane(near_plane, far_plane);
    if (reach > far_plane && !s.past_far_plane_logged)
    {
        s.past_far_plane_logged = true;
        spdlog::error("foliage: {}: the trees reach {:.0f} m, past the far plane at {:.0f} m: those beyond it are cut",
                      s.name, reach, far_plane);
    }
    // Picked again when the camera has crossed a quarter of a cell or the band or share changed.
    if (glm::distance(at, s.picked_at) > s.cells.size * 0.25f || reach != s.picked_distance || share != s.picked_share)
        s.pick(at, reach, share);
    const float mesh_distance = s.mesh_distance();
    if (mesh_distance > 0.f)
    {
        // D3D's row vectors read as GLM's columns: the transposes, multiplied the other way round. The view's rotation
        // only: the trees are placed relative to the camera.
        glm::mat4 rotation = glm::make_mat4(&view._11);
        rotation[3] = glm::vec4(0.f, 0.f, 0.f, 1.f);
        s.place_meshes(camera, offset, glm::make_mat4(&projection._11) * rotation, projection._22);
    }

    uint32_t alpha_test, alpha_ref, alpha_func, cull, blend, lighting, stage1, stage1_coords;
    rs.GetRenderState(D3DRS_ALPHATESTENABLE, &alpha_test);
    rs.GetRenderState(D3DRS_ALPHAREF, &alpha_ref);
    rs.GetRenderState(D3DRS_ALPHAFUNC, &alpha_func);
    rs.GetRenderState(D3DRS_CULLMODE, &cull);
    rs.GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
    rs.GetRenderState(D3DRS_LIGHTING, &lighting);
    rs.GetTextureStageState(1, D3DTSS_COLOROP, &stage1);
    rs.GetTextureStageState(1, D3DTSS_TEXCOORDINDEX, &stage1_coords);
    D3DMATRIX world;
    rs.GetTransform(D3DTS_WORLD, &world);
    rs.SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    rs.SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    rs.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    rs.SetRenderState(D3DRS_LIGHTING, TRUE);
    rs.SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    rs.SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1); // the meshes' occlusion
    rs.SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(storm::math::translation(offset.x, offset.y, offset.z)));
    D3DMATERIAL9 material{};
    material.Diffuse = material.Ambient = {1.f, 1.f, 1.f, 1.f};
    rs.SetMaterial(material);
    // The meshes move in the wind; the impostors stand still.
    const Settings::Wind &wind = s.scene == Scene::Island ? GameSettings()->island_wind : GameSettings()->land_wind;
    const Settings::Look &game_look = s.scene == Scene::Land ? GameSettings()->land_look : GameSettings()->island_look;
    render::EffectsFoliageLook look{.brightness = game_look.brightness,
                                    .saturation = game_look.saturation,
                                    .contrast = game_look.contrast,
                                    .ao_strength = game_look.ao_strength,
                                    .roughness_scale = game_look.roughness_scale,
                                    .normal_strength = game_look.normal_strength,
                                    .transmission = game_look.transmission,
                                    .mip_bias = game_look.mip_bias,
                                    .shade_ao_strength = game_look.shade_ao_strength,
                                    .crown_color = game_look.crown_color,
                                    .crown_strength = game_look.crown_strength};
    const render::EffectsSway sway{.kind = render::EffectsSway::Kind::Foliage,
                                   .wind_scale = wind.scale,
                                   .trunk_motion = wind.lean,
                                   .branch_motion = wind.bend,
                                   .leaf_motion = wind.flutter,
                                   .speed = wind.speed,
                                   .detail_distance = wind.detail_distance,
                                   .fades = s.scene == Scene::Island};
    for (std::optional<AssetDraw> &asset : s.assets)
    {
        if (!asset)
            continue;
        const LodBands bands = s.bands(*asset, projection._22);
        render::EffectsInstances instances{.center = s.center + offset, .radius = s.radius};
        instances.band.height = asset->height;
        instances.band.share = kFadeShare;
        instances.band.near_cap = instances.band.far_cap = s.mesh_distance(*asset);
        rs.SetFVF(kMeshFvf);
        for (size_t i = 0; mesh_distance > 0.f && i < bands.edges.size(); ++i)
        {
            const auto [first, count] = asset->level_runs[bands.first + i];
            if (count == 0)
                continue;
            instances.kind = render::EffectsInstances::Kind::Mesh;
            instances.buffer = asset->mesh_buffer.get();
            instances.first = first;
            instances.count = count;
            instances.band.near_heights = i == 0 ? 0.f : bands.edges[i - 1];
            instances.band.far_heights = bands.edges[i];
            for (const MeshDraw &mesh : asset->levels[bands.first + i])
            {
                const Material &m = asset->asset.materials[mesh.material];
                const MaterialDraw &textures = MaterialTextures(rs, *asset, mesh.material);
                if (textures.color < 0)
                    continue;
                rs.SetRenderState(D3DRS_ALPHAREF, static_cast<uint32_t>(m.alpha_cutoff * 255.f + 0.5f));
                // The meshes are mirrored into the engine's frame with their winding: their fronts turn clockwise.
                rs.SetRenderState(D3DRS_CULLMODE, m.two_sided || asset->mirrored ? D3DCULL_NONE : D3DCULL_CCW);
                render::EffectsSurfaceMaterial surface;
                surface.normal = textures.normal >= 0 ? rs.GetTextureFromID(textures.normal) : nullptr;
                surface.normal_y_against_v = true;
                surface.vertex_occlusion = true;
                surface.roughness = 0.8f;
                if (textures.subsurface >= 0)
                {
                    look.roughness_scale = game_look.roughness_scale * m.roughness_scale;
                    surface.foliage = &look;
                    surface.subsurface = rs.GetTextureFromID(textures.subsurface);
                    surface.two_sided = look.shade_ao_strength && m.two_sided;
                }
                rs.TextureSet(0, textures.color);
                render::SetEffectsSurfaceMaterial(&surface);
                render::SetEffectsInstances(&instances);
                render::SetEffectsSway(wind.enabled ? &sway : nullptr);
                rs.DrawIndexedPrimitiveNoVShader(D3DPT_TRIANGLELIST, mesh.vertices, sizeof(DrawVertex), mesh.indices, 0,
                                                 static_cast<int32_t>(mesh.vertex_count), 0,
                                                 static_cast<int32_t>(mesh.triangles));
                render::SetEffectsSway(nullptr);
                render::SetEffectsInstances(nullptr);
                render::SetEffectsSurfaceMaterial(nullptr);
            }
        }
        if (!asset->impostor || asset->count == 0)
            continue;
        // The impostor from where the last mesh level gives way (none drawn: from the camera) to the band's end.
        instances.kind = render::EffectsInstances::Kind::Impostor;
        instances.buffer = asset->buffer.get();
        instances.first = 0;
        instances.count = asset->count;
        instances.impostor = &asset->views;
        instances.band.near_heights = mesh_distance > 0.f ? bands.edges.back() : 0.f;
        instances.band.far_heights = INFINITY;
        instances.band.far_cap = reach;
        rs.SetRenderState(D3DRS_ALPHAREF, static_cast<uint32_t>(asset->impostor->alpha_cutoff * 255.f + 0.5f));
        rs.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        rs.SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
        render::EffectsSurfaceMaterial surface;
        surface.normal = rs.GetTextureFromID(asset->normal);
        surface.normal_y_against_v = true;
        surface.roughness = 0.8f;
        look.roughness_scale =
            game_look.roughness_scale * asset->asset.materials[asset->impostor->material].roughness_scale;
        surface.foliage = &look;
        surface.subsurface = rs.GetTextureFromID(asset->subsurface);
        rs.TextureSet(0, asset->color);
        render::SetEffectsSurfaceMaterial(&surface);
        render::SetEffectsInstances(&instances);
        rs.DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, kQuadIndices, D3DFMT_INDEX16, kQuad, sizeof(kQuad[0]));
        render::SetEffectsInstances(nullptr);
        render::SetEffectsSurfaceMaterial(nullptr);
    }
    rs.SetRenderState(D3DRS_ALPHATESTENABLE, alpha_test);
    rs.SetRenderState(D3DRS_ALPHAREF, alpha_ref);
    rs.SetRenderState(D3DRS_ALPHAFUNC, alpha_func);
    rs.SetRenderState(D3DRS_CULLMODE, cull);
    rs.SetRenderState(D3DRS_ALPHABLENDENABLE, blend);
    rs.SetRenderState(D3DRS_LIGHTING, lighting);
    rs.SetTextureStageState(1, D3DTSS_COLOROP, stage1);
    rs.SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, stage1_coords);
    rs.SetTransform(D3DTS_WORLD, &world);
}

} // namespace storm::foliage
