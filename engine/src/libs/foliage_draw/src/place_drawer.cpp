#include "storm/foliage/place_drawer.hpp"

#include "core.h"
#include "foliage_files.hpp"
#include "impostor.hpp"
#include "selection.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/instances.hpp"
#include "v_file_service.h"
#include "zip_archive.hpp"

#include <renderer.h>
#include <spdlog/spdlog.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>

namespace storm::foliage
{
namespace
{

// What each preset draws (0 Низкая, 1 Средняя, 2 Высокая): the one table to tune on phones. Distances are capped by
// foliage.json's own; the islands' share multiplies the game's and the player's.
struct PresetBands
{
    float land_distance;   // impostors on land, metres
    float island_distance; // impostors of an island seen from the sea, metres
    float island_share;
};
constexpr std::array<PresetBands, 3> kPresets{{
    {300.f, 2000.f, 0.5f},
    {500.f, 3500.f, 1.f},
    {700.f, 5000.f, 1.f},
}};
// The fade at the far end of the band, a share of its distance.
constexpr float kFadeShare = 0.1f;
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

struct AssetDraw
{
    Impostor impostor;
    int32_t color = -1, normal = -1; // renderer textures
    render::ImpostorViews views;
    std::shared_ptr<render::InstanceBuffer> buffer;
    std::vector<glm::vec4> records; // of the trees drawn now
    uint32_t count = 0;
};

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
    int frames_to_preset = 0;
    int preset = 2;

    ~State()
    {
        for (const std::optional<AssetDraw> &asset : assets)
            if (asset)
            {
                renderer->TextureRelease(asset->color);
                renderer->TextureRelease(asset->normal);
            }
    }

    float distance() const
    {
        const Settings &settings = *GameSettings();
        const PresetBands &bands = kPresets[preset];
        return scene == Scene::Island ? std::min(bands.island_distance, settings.island_draw_distance)
                                      : std::min(bands.land_distance, settings.draw_distance);
    }
    float share() const
    {
        return scene == Scene::Island ? GameSettings()->island_density * PlayerDensity() * kPresets[preset].island_share
                                      : 1.f;
    }
    void pick(const glm::vec2 &camera, float reach, float drawn_share);
};

namespace
{

std::optional<AssetDraw> LoadAsset(VRenderer &renderer, const std::string &resource)
{
    const std::string game_path = "resource\\models\\" + resource;
    std::string error;
    std::optional<zip::Archive> archive = zip::Archive::Open(ResourcePath(game_path), error);
    std::optional<Asset> asset = archive ? ReadAsset(*archive, error) : std::nullopt;
    std::optional<Impostor> impostor = asset ? MakeImpostor(*asset, error) : std::nullopt;
    if (!impostor)
    {
        spdlog::error("foliage: {}: {}: its trees are not drawn", game_path, error);
        return std::nullopt;
    }
    AssetDraw draw;
    draw.impostor = *impostor;
    const Material &material = asset->materials[impostor->material];
    const auto texture = [&](const std::string &path) {
        std::optional<std::vector<uint8_t>> bytes = archive->read(path, error);
        if (!bytes)
        {
            spdlog::error("foliage: {}: {}: {}", game_path, path, error);
            return -1;
        }
        // The archive's textures are named by their content: one texture for every asset that has it.
        return renderer.TextureCreateFromFile(("foliage\\" + path).c_str(), std::move(*bytes));
    };
    draw.color = texture(material.color);
    draw.normal = texture(material.normal_gloss);
    if (draw.color < 0 || draw.normal < 0)
    {
        renderer.TextureRelease(draw.color);
        renderer.TextureRelease(draw.normal);
        return std::nullopt;
    }
    render::DeclareMaterialMap(renderer.GetTextureFromID(draw.normal));
    draw.views.extent = impostor->extent;
    draw.views.uv = impostor->uv;
    draw.buffer = render::MakeInstanceBuffer(2);
    return draw;
}

} // namespace

void PlaceDrawer::State::pick(const glm::vec2 &camera, float reach, float drawn_share)
{
    picked_at = camera;
    picked_distance = reach;
    picked_share = drawn_share;
    for (std::optional<AssetDraw> &asset : assets)
        if (asset)
            asset->records.clear();
    const uint64_t limit = RankLimit(drawn_share);
    // A cell is taken when its nearest point is within the distance; the shader fades each tree by its own.
    for (uint32_t row = 0; row < cells.rows; ++row)
        for (uint32_t column = 0; column < cells.columns; ++column)
        {
            const glm::vec2 low = cells.origin + glm::vec2(column, row) * cells.size;
            const glm::vec2 nearest = glm::clamp(camera, low, low + cells.size);
            if (glm::distance(nearest, camera) > reach)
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
            }
        }
    for (std::optional<AssetDraw> &asset : assets)
        if (asset)
        {
            asset->count = static_cast<uint32_t>(asset->records.size() / 2);
            render::UpdateInstanceBuffer(*asset->buffer, asset->records);
            asset->views.fade_end = reach;
            asset->views.fade_length = reach * kFadeShare;
        }
}

PlaceDrawer::PlaceDrawer(std::unique_ptr<State> state) : state_(std::move(state))
{
}

PlaceDrawer::~PlaceDrawer() = default;

std::unique_ptr<PlaceDrawer> PlaceDrawer::Load(VRenderer &renderer, std::string_view models_folder, Scene scene)
{
    const std::optional<Settings> &settings = GameSettings();
    if (!settings || !settings->enabled)
        return nullptr;
    std::string folder(models_folder);
    while (!folder.empty() && (folder.back() == '\\' || folder.back() == '/'))
        folder.pop_back();
    const size_t slash = folder.find_last_of("\\/");
    const std::string game_path =
        "resource\\models\\" + folder + "\\" + folder.substr(slash == std::string::npos ? 0 : slash + 1) + ".foliage";
    const std::filesystem::path path = ResourcePath(game_path);
    if (folder.empty() || !std::filesystem::exists(path))
        return nullptr;
    const auto begun = std::chrono::steady_clock::now();
    std::string error;
    std::optional<Place> place = ReadPlace(ReadText(path), error);
    if (!place)
    {
        spdlog::error("foliage: {}: {}: its trees are not drawn", game_path, error);
        return nullptr;
    }
    auto state = std::make_unique<State>();
    state->renderer = &renderer;
    state->name = game_path;
    state->scene = scene;
    state->place = std::move(*place);
    state->cells = BuildCells(state->place, scene == Scene::Island ? kIslandCell : kLandCell);
    size_t drawn_assets = 0;
    for (const std::string &resource : state->place.assets)
    {
        state->assets.push_back(LoadAsset(renderer, resource));
        drawn_assets += state->assets.back().has_value();
    }
    glm::vec3 low(INFINITY), high(-INFINITY);
    float tallest = 0;
    for (const Instance &instance : state->place.instances)
    {
        low = glm::min(low, glm::vec3(instance.transform[3]));
        high = glm::max(high, glm::vec3(instance.transform[3]));
        if (const std::optional<AssetDraw> &asset = state->assets[instance.asset])
            tallest = std::max(tallest, asset->impostor.height * glm::length(glm::vec3(instance.transform[1])));
    }
    state->center = (low + high) * 0.5f;
    state->radius = glm::distance(low, high) * 0.5f + tallest;
    spdlog::info(
        "foliage: {}: {} trees of {} assets ({} drawn), read in {} ms", game_path, state->place.instances.size(),
        state->place.assets.size(), drawn_assets,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun).count());
    return std::unique_ptr<PlaceDrawer>(new PlaceDrawer(std::move(state)));
}

void PlaceDrawer::Draw(const glm::vec3 &offset)
{
    State &s = *state_;
    VRenderer &rs = *s.renderer;
    if (--s.frames_to_preset <= 0)
    {
        s.preset = std::clamp(render::CurrentEffects().preset, 0, static_cast<int>(kPresets.size()) - 1);
        s.frames_to_preset = 60; // the preset changes from the options screen: a second late is enough
    }
    glm::vec3 camera, angles;
    float perspective = 0;
    rs.GetCamera(camera, angles, perspective);
    const glm::vec2 at(camera.x - offset.x, camera.z - offset.z);
    const float reach = s.distance(), share = s.share();
    // Picked again when the camera has crossed a quarter of a cell or the band or share changed.
    if (glm::distance(at, s.picked_at) > s.cells.size * 0.25f || reach != s.picked_distance || share != s.picked_share)
        s.pick(at, reach, share);

    uint32_t alpha_test, alpha_ref, alpha_func, cull, blend, lighting, stage1;
    rs.GetRenderState(D3DRS_ALPHATESTENABLE, &alpha_test);
    rs.GetRenderState(D3DRS_ALPHAREF, &alpha_ref);
    rs.GetRenderState(D3DRS_ALPHAFUNC, &alpha_func);
    rs.GetRenderState(D3DRS_CULLMODE, &cull);
    rs.GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
    rs.GetRenderState(D3DRS_LIGHTING, &lighting);
    rs.GetTextureStageState(1, D3DTSS_COLOROP, &stage1);
    rs.SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
    rs.SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
    rs.SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    rs.SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    rs.SetRenderState(D3DRS_LIGHTING, TRUE);
    rs.SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    rs.SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(storm::math::translation(offset.x, offset.y, offset.z)));
    D3DMATERIAL9 material{};
    material.Diffuse = material.Ambient = {1.f, 1.f, 1.f, 1.f};
    rs.SetMaterial(material);
    rs.SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    struct Corner
    {
        float x, y, z, nx, ny, nz, u, v;
    };
    static constexpr Corner kQuad[4] = {
        {0, 0, 0, 0, 0, -1, 0, 0}, {1, 0, 0, 0, 0, -1, 1, 0}, {0, 1, 0, 0, 0, -1, 0, 1}, {1, 1, 0, 0, 0, -1, 1, 1}};
    static constexpr uint16_t kIndices[6] = {0, 1, 2, 2, 1, 3};
    for (std::optional<AssetDraw> &asset : s.assets)
    {
        if (!asset || asset->count == 0)
            continue;
        rs.SetRenderState(D3DRS_ALPHAREF, static_cast<uint32_t>(asset->impostor.alpha_cutoff * 255.f + 0.5f));
        render::EffectsSurfaceMaterial surface;
        surface.normal = rs.GetTextureFromID(asset->normal);
        surface.roughness = 0.8f;
        const render::EffectsInstances instances{.kind = render::EffectsInstances::Kind::Impostor,
                                                 .buffer = asset->buffer.get(),
                                                 .first = 0,
                                                 .count = asset->count,
                                                 .center = s.center + offset,
                                                 .radius = s.radius,
                                                 .impostor = &asset->views};
        rs.TextureSet(0, asset->color);
        render::SetEffectsSurfaceMaterial(&surface);
        render::SetEffectsInstances(&instances);
        rs.DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, kIndices, D3DFMT_INDEX16, kQuad, sizeof(Corner));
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
}

} // namespace storm::foliage
