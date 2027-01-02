#include "loading_transaction.hpp"
//    Spirenkov Maxim, 2001
//
//    Location

#include "location.h"
#include "location_dynamic_objects.hpp"

#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_set>
#include <set>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <utility>
#include <memory>
#include <cstring>
#include <algorithm>

#include "core.h"
#include "v_file_service.h"
#include "character.h"
#include "player.h"
#include "grass.h"
#include "lights.h"
#include "prop_lights.hpp"
#include "world_pickups.hpp"
#include "storm/effects/lit_effects.hpp"

#include "shared/messages.h"
#include "storm/render/effects.hpp"
#include "storm/render/shadow_casters.hpp"
#include "preload.hpp"
#include "storm/render/pipelines.hpp"
#include "string_compare.hpp"
#include "istring.hpp"
#include "geometry.h"
#include "land_messages.hpp"
#include "land_protocol.hpp"
#include "sea_base.h"
#include "sea_scene_shore.h"
#include "storm/scene_data/scene_data.hpp"

#include <fmt/ranges.h>
#include <spdlog/spdlog.h>

#include <utility>

float fCausticScale, fCausticDelta, fFogDensity, fCausticDistance;
glm::vec4 v4CausticColor;
bool bCausticEnable = false;
float fCausticFrame = 0.0f;
int32_t iCausticTex[32];
float fCausticSpeed = 0.0f;

Location::Location()
{
    storm::sea::ClearSceneShore(); // a new place: its own surf map, from its models
    using std::chrono::duration_cast;
    using std::chrono::milliseconds;
    using std::chrono::system_clock;

    numLocators = 0;
    maxLocators = 16;
    locators.resize(maxLocators);
    patchJump = -1;
    isDebugView = true;
    sphereVertex = nullptr;
    sphereNumTrgs = 0;
    lastLoadStaticModel = -1;
    srand(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count() | 1);
    isPause = false;
    curMessage = 0;
    for (int32_t i = 0; i < sizeof(message) / sizeof(DmgMessage); i++)
        message[i].alpha = 0.0f;
    locationTimeUpdate = 0.0f;
    enemyBarsCount = 0;
    bDrawBars = true;
    bSwimming = true;
    bCausticEnable = false;
}

Location::~Location()
{
    storm::sea::ClearSceneShore();
    storm::render::SetEnvironmentFrame({});
    if (geometryReported_)
        storm::render::SetEffectsLocationGeometry({}); // the next location reports its own
    if (lightmapsReported_)
        storm::render::SetEffectsLightmaps({}, {}, {}, {}, {}, {});
    if (!AttributesPointer)
        return;
    auto *const atr = AttributesPointer->FindAClass(AttributesPointer, "locators");
    if (atr)
        AttributesPointer->DeleteAttributeClassX(atr);
    for (const auto &[prop, flames] : propFlames_)
        for (const auto flame : flames)
            storm::render::effekseer::Stop(flame);
    core.EraseEntity(lighter);
    core.EraseEntity(lizards);
    core.EraseEntity(rats);
    core.EraseEntity(crabs);
    core.EraseEntity(eagle);
    core.EraseEntity(grass);
    core.EraseEntity(lightsid);
    core.EraseEntity(loceffectsid);
    core.EraseEntity(blood);

    for (int32_t i = 0; i < numLocators; i++)
        delete locators[i];
    delete[] sphereVertex;
}

namespace
{
// A file of the game, or nullopt when it has none; said when it cannot be read.
std::optional<std::string> ReadGameFile(const std::string &file)
{
    if (!fio->_FileOrDirectoryExists(file.c_str()))
        return std::nullopt;
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->LoadFile(file.c_str(), &data, &size))
    {
        spdlog::error("location: {} could not be read", file);
        return std::nullopt;
    }
    const std::unique_ptr<char[]> owned(data);
    return std::string(data, size);
}

// The game's own interior light: <folder>_interior_lighting.json beside the models with the probes its
// .irradiance baked for its volumes (Caribbean Legend), and its windows from the locators of the group good_rays
// (`rays`: name and position). Nullopt when the place has none or a file is malformed (said).
std::optional<storm::fx::InteriorLight> LoadInteriorLight(std::string_view models_dir,
                                                         std::span<const std::pair<std::string, glm::vec3>> rays)
{
    namespace sd = storm::scene_data;
    while (!models_dir.empty() && (models_dir.back() == '\\' || models_dir.back() == '/'))
        models_dir.remove_suffix(1);
    if (models_dir.empty())
        return std::nullopt;
    const size_t slash = models_dir.find_last_of("\\/");
    const std::string_view folder = slash == std::string_view::npos ? models_dir : models_dir.substr(slash + 1);
    const std::string base =
        "resource\\models\\" + std::string(models_dir) + "\\" + std::string(folder) + "_interior_lighting";
    const std::optional<std::string> settings = ReadGameFile(base + ".json");
    if (!settings)
        return std::nullopt;
    sd::Report report;
    const sd::InteriorLighting lighting = sd::ParseInteriorLighting(*settings, report);
    const std::optional<std::string> baked = ReadGameFile(base + ".irradiance");
    const sd::InteriorIrradiance grids = baked ? sd::ParseInteriorIrradiance(*baked, report) : sd::InteriorIrradiance{};
    if (!report.ok())
    {
        spdlog::error("location: {}: {}; no interior light", base, report.errors.front());
        return std::nullopt;
    }
    storm::fx::InteriorLight out;
    if (lighting.windows.enabled)
    {
        storm::fx::InteriorWindowSet found = storm::fx::InteriorWindows(rays, lighting.reversed_windows);
        out.windows = std::move(found.windows);
        for (const std::string &stray : found.strays)
            spdlog::error("location: {}: {}", base, stray);
        std::vector<int> baked_windows;
        for (const sd::IrradianceGrid &grid : grids.grids)
            baked_windows.push_back(grid.windows);
        const bool as_baked = storm::fx::WindowsAsBaked(out.windows.size(), baked_windows);
        for (const std::string &window : found.left_out)
            if (as_baked)
                spdlog::info("location: {}: {}: no light from it, as in the game's bake", base, window);
            else
                spdlog::error("location: {}: {}", base, window);
        out.window_day = {lighting.windows.day_intensity, lighting.windows.day_reach};
        out.window_night = {lighting.windows.night_intensity, lighting.windows.night_reach};
    }
    const auto box = [](const auto &position, const auto &size, const auto &rotation) {
        return storm::fx::InteriorBox{{position[0], position[1], position[2]},
                                      {size[0], size[1], size[2]},
                                      storm::fx::InteriorBoxAxes({rotation[0], rotation[1], rotation[2]})};
    };
    std::string probes;
    for (const sd::InteriorLightingVolume &volume : lighting.volumes)
    {
        if (!volume.enabled)
            continue;
        if (out.volumes.size() == storm::fx::kInteriorVolumes)
        {
            spdlog::error("location: {}: more than {} lighting volumes; {} is left out", base,
                          storm::fx::kInteriorVolumes, volume.id);
            continue;
        }
        storm::fx::InteriorLight::Volume &v = out.volumes.emplace_back();
        v.box = box(volume.position, volume.size, volume.rotation);
        v.blend_distance = volume.blend_distance;
        v.static_lighting = volume.static_lighting;
        for (size_t p = 0; p < v.periods.size(); ++p)
        {
            const sd::InteriorPeriodLighting &from = volume.periods[p];
            v.periods[p] = {from.diffuse,      from.tint_mix,          {from.tint[0], from.tint[1], from.tint[2]},
                            from.exposure_ev,  from.gi_strength,       from.gi_saturation,
                            from.gi_directionality,
                            {from.window_tint[0], from.window_tint[1], from.window_tint[2]}};
        }
        // The probes lie where the bake put them: over the grids' own box, which the volume may have left since.
        const sd::IrradianceGrid *first = nullptr, *sight = nullptr;
        std::array<storm::fx::InteriorBake, sd::kPeriods> bakes;
        for (const sd::IrradianceGrid &grid : grids.grids)
        {
            if (grid.volume != volume.id || (volume.static_lighting && grid.period != sd::kDay))
                continue;
            first = first ? first : &grid;
            if (grid.position != first->position || grid.size != first->size || grid.rotation != first->rotation)
            {
                spdlog::error("location: {}: the {} probes of {} lie over another box than its {} ones: left out", base,
                              sd::kPeriodNames[size_t(grid.period)], volume.id,
                              sd::kPeriodNames[size_t(first->period)]);
                continue;
            }
            if (grid.windows > 0 && !out.windows.empty())
            {
                if (size_t(grid.windows) == out.windows.size())
                    sight = &grid;
                else
                    spdlog::error("location: {}: the probes of {} were baked for {} windows, the place has {}: its "
                                  "windows light through its walls",
                                  base, volume.id, grid.windows, out.windows.size());
            }
            storm::fx::InteriorBake &bake = bakes[size_t(grid.period)];
            bake.dims = grid.dims;
            for (const sd::IrradianceProbe &p : grid.probes)
                bake.probes.push_back({{p.dc[0], p.dc[1], p.dc[2]},
                                       {glm::vec3{p.l1[0][0], p.l1[0][1], p.l1[0][2]},
                                        glm::vec3{p.l1[1][0], p.l1[1][1], p.l1[1][2]},
                                        glm::vec3{p.l1[2][0], p.l1[2][1], p.l1[2][2]}},
                                       p.valid,
                                       p.depth});
        }
        if (!first)
            continue;
        v.grid = storm::fx::InteriorGrid(box(first->position, first->size, first->rotation), std::move(bakes),
                                         sight ? sight->windows : 0,
                                         sight ? sight->window_sight : std::vector<uint8_t>{},
                                         sight ? sight->period : sd::kDay);
        probes += fmt::format(", {} x {} x {} probes{}", v.grid.dims[0], v.grid.dims[1], v.grid.dims[2],
                              v.grid.windows ? " that see the windows" : "");
    }
    if (out.volumes.empty())
        return std::nullopt;
    spdlog::info("location: interior light of {} ({} volumes{}, {} windows)", base, out.volumes.size(), probes,
                 out.windows.size());
    return out;
}
} // namespace

// The share of the place one walks in that lies under a roof, 0..1: from the triangles of the walk patch (by their
// area; a few hundred of them), at head height, rays straight up and four at 60 degrees above the ground; the share
// of them the location's models stop. A room, a cave, a hold: near 1; a street, a deck, a shore: under a third.
float Location::RoofedShare()
{
    if (ptc.numTriangles <= 0)
        return 0.0f;
    const glm::vec3 directions[5] = {{0.0f, 1.0f, 0.0f}, {0.5f, 0.866f, 0.0f}, {-0.5f, 0.866f, 0.0f}, {0.0f, 0.866f, 0.5f},
                                     {0.0f, 0.866f, -0.5f}};
    const int32_t step = std::max(1, ptc.numTriangles / 300);
    double roofed = 0.0, all = 0.0;
    for (int32_t t = 0; t < ptc.numTriangles; t += step)
    {
        glm::vec3 corner[3];
        for (int k = 0; k < 3; ++k)
        {
            const PtcVertex &v = ptc.vertex[ptc.triangle[t].i[k]];
            corner[k] = {v.x, v.y, v.z};
        }
        const float area = 0.5f * glm::length(glm::cross(corner[1] - corner[0], corner[2] - corner[0]));
        const glm::vec3 head = (corner[0] + corner[1] + corner[2]) / 3.0f + glm::vec3(0.0f, 1.6f, 0.0f);
        for (const glm::vec3 &direction : directions)
        {
            roofed += model.Trace(head, head + direction * 200.0f) <= 1.0f ? area : 0.0;
            all += area;
        }
    }
    return all > 0.0 ? static_cast<float>(roofed / all) : 0.0f;
}

// The triangles of the objects the place's material files mark as its sea floor ("seabed": true), for the colour of
// the water over them (sea_scene_shore.h), as the game's engine maps its floor. Not its seabed models as a whole (named
// <name>_sb): the game's own water over them stays deep. And of those they mark as wetted by the sea
// ("shore_wetness": true), the ground its swash runs up, as that engine takes its shore's ground.
void Location::ReportShoreObjects()
{
    const auto marked = [this](GEOS::MarkedObjects which, const char *use) {
        std::vector<glm::vec3> triangles, local;
        std::vector<uint32_t> indices;
        for (int32_t i = 0; i < model.Models(); ++i)
        {
            MODEL *m = model[i];
            const char *name = model.GetModelName(i);
            if (!m || !name)
                continue;
            for (int32_t n = 0;; ++n)
            {
                NODE *node = m->GetNode(n);
                if (!node)
                    break;
                if (!node->geo)
                    continue;
                local.clear();
                indices.clear();
                if (!node->geo->AppendMarkedTriangles(which, local, indices))
                {
                    spdlog::error("location: the buffers of model {} cannot be read: {}", name, use);
                    continue;
                }
                for (const uint32_t index : indices)
                    triangles.push_back(storm::math::transformPoint(node->glob_mtx, local[index]));
            }
        }
        return triangles;
    };
    storm::sea::SetSceneSeaFloor(
        marked(GEOS::MarkedObjects::Seabed, "the water over its sea floor keeps the deep colour"));
    storm::sea::SetSceneShoreGround(
        marked(GEOS::MarkedObjects::ShoreWetness, "the swash does not run up its ground"));
}

void Location::ReportGeometry()
{
    geometryReported_ = true;
    ReportShoreObjects();
    const char *id = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("id")) : nullptr;
    const char *weather = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("lockWeather")) : nullptr;
    // What casts the lamps' shadows and occludes the ambient light: the still models one can collide with (walls,
    // floors, furniture, houses), with the lighting baked into their vertices. Models without collision are what lies
    // outside the room (the backdrop behind the windows, hundreds of metres wide) or glass; animated and moving models
    // do not stay where a shadow map or a bake has them.
    std::vector<glm::vec3> positions;
    std::vector<std::array<float, 2>> uvs;
    std::vector<uint32_t> colors, indices;
    std::vector<storm::render::EffectsLocationGeometry::Surface> surfaces;
    std::vector<glm::vec3> loose_positions; // the still models without collision
    std::vector<uint32_t> loose_indices;
    std::vector<glm::vec3> local;
    std::vector<uint32_t> local_indices;
    GEOS::SurfaceData local_surface;
    for (int32_t i = 0; i < model.Models(); ++i)
    {
        MODEL *m = model[i];
        if (!m || !model.IsStill(i))
            continue;
        for (int32_t n = 0;; ++n)
        {
            NODE *node = m->GetNode(n);
            if (!node)
                break;
            if (!node->geo)
                continue;
            const bool solid = node->geo->HasCollision();
            local.clear();
            local_indices.clear();
            local_surface = {};
            if (!node->geo->AppendTriangles(local, local_indices, solid ? &local_surface : nullptr))
            {
                core.Trace("ERROR: Location %s: the buffers of model %s cannot be read: the lamps' shadows and the occlusion go without it",
                           id ? id : "?", model.GetModelName(i));
                continue;
            }
            if (!solid)
            {
                const auto first = static_cast<uint32_t>(loose_positions.size());
                for (const glm::vec3 &p : local)
                    loose_positions.push_back(storm::math::transformPoint(node->glob_mtx, p));
                for (const uint32_t index : local_indices)
                    loose_indices.push_back(first + index);
                continue;
            }
            const auto base = static_cast<uint32_t>(positions.size());
            const auto first_index = static_cast<uint32_t>(indices.size());
            for (const glm::vec3 &p : local)
            {
                positions.push_back(storm::math::transformPoint(node->glob_mtx, p));
            }
            colors.insert(colors.end(), local_surface.colors.begin(), local_surface.colors.end());
            for (const glm::vec2 &uv : local_surface.uvs)
                uvs.push_back({uv.x, uv.y});
            for (const uint32_t index : local_indices)
                indices.push_back(base + index);
            // The textures of the runs: where one cuts holes (foliage, nets, gratings) the shadow has them too.
            for (const GEOS::TextureRun &run : local_surface.runs)
                surfaces.push_back({first_index + run.first_index, run.index_count, rs->GetTextureFromID(run.texture)});
            // The node is in the still geometry the lights keep in their static layers: its own draws stay out of
            // their dynamic ones.
            node->shadow_still = storm::render::kShadowStillLocation;
        }
    }
    // An interior is what the place is: one walks under a roof (rooms, caves, dungeons, a ship's hold and cabins).
    // The scripts' weather lock is not that: holds, cabins, grottoes and many houses keep the weather of the island.
    // (Measured in 64 places: every enclosed one 92 % or more, every open one 34 % or less, one fort bastion 51 %.)
    const float roofed = RoofedShare();
    const bool interior = roofed >= kInteriorRoofedShare;
    interior_ = interior;
    const char *type = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("type")) : nullptr;
    if (interior && type && !storm::iEquals(type, "cave") && !storm::iEquals(type, "dungeon") &&
        !storm::iEquals(type, "underwater"))
        core.Send_Message(loceffectsid, "s", "RoomDust");
    core.Trace("Location %s: %.0f %% of where one walks is under a roof: %s (the scripts lock its weather: %s)", id ? id : "?",
               roofed * 100.0f, interior ? "an interior" : "outdoors", weather ? weather : "no");
    // The room: where one walks (the characters' patch) with room for the walls, the furniture and the ceiling.
    glm::vec3 lo{}, hi{};
    if (ptc.numTriangles == 0 && weather && storm::iEquals(weather, "Inside"))
        core.Trace("ERROR: Location %s: its weather is locked to Inside and it has no walk patch: it cannot be told to be an "
                   "interior: no ambient occlusion, and its lit models keep the weather's ambient",
                   id ? id : "?");
    else if (interior)
    {
        lo = {ptc.min.x - 2.0f, ptc.min.y - 0.5f, ptc.min.z - 2.0f};
        hi = {ptc.max.x + 2.0f, ptc.max.y + 4.0f, ptc.max.z + 2.0f};
    }
    // Where one walks: the middles of the walk patch's triangles (every one, or 300 of them spread over it).
    std::vector<glm::vec3> walk;
    for (int32_t t = 0, step = std::max(1, ptc.numTriangles / 300); interior && t < ptc.numTriangles; t += step)
    {
        const PtcVertex &a = ptc.vertex[ptc.triangle[t].i[0]], &b = ptc.vertex[ptc.triangle[t].i[1]],
                        &c = ptc.vertex[ptc.triangle[t].i[2]];
        walk.push_back({(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f});
    }
    std::vector<glm::vec3> ground;
    for (int32_t t = 0; !interior && t < ptc.numTriangles; ++t)
        for (const auto corner : ptc.triangle[t].i)
            ground.push_back({ptc.vertex[corner].x, ptc.vertex[corner].y, ptc.vertex[corner].z});
    std::vector<std::pair<std::string, glm::vec3>> rays;
    if (LocatorArray *group = FindLocatorsGroup("good_rays"))
        for (int32_t i = 0; i < group->Num(); ++i)
        {
            glm::vec3 at{};
            if (group->GetLocatorPos(i, at.x, at.y, at.z))
                rays.emplace_back(group->LocatorName(i), at);
        }
    const std::optional<storm::fx::InteriorLight> interior_light = LoadInteriorLight(model.ModelsPath(), rays);
    storm::render::SetEffectsLocationGeometry({id ? id : "", positions, colors, uvs, indices, surfaces, interior, lo, hi,
                                               walk, interior_light ? &*interior_light : nullptr, ground,
                                               loose_positions, loose_indices});
}

void Location::MarkStillModels()
{
    if (!stillModels_.begin(model.StillSignature()))
        return;
    for (int32_t i = 0; i < model.Models(); ++i)
    {
        MODEL *m = model[i];
        if (!m)
            continue;
        const auto mark = stillModels_.see(model.ID(i), m->mtx, model.IsShown(i) && model.IsStill(i));
        if (mark.now == mark.before)
            continue;
        for (int32_t n = 0; NODE *node = m->GetNode(n); ++n)
            if (node->geo && node->shadow_still != storm::render::kShadowStillLocation)
                node->shadow_still = mark.now ? storm::render::kShadowStillModels : 0;
    }
    if (stillModels_.end())
        storm::render::ShadowCasterStillChanged();
}

namespace
{

// One mip level of a .tx lightmap, the first not wider than kMaxWidth (a texel of a 2048² town lightmap is a few
// centimetres; the ground lookup averages over 0.3 m anyway, and the town light fits its sun and tone on it). Not the
// paint the town light relights: that is the lightmap's own texture at full resolution (src/effects/town_light.hpp).
std::optional<storm::render::EffectsLightmap> ReadLightmap(const std::string &file)
{
    constexpr uint32_t kMaxWidth = 512;
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->LoadFile(file.c_str(), &data, &size))
        return std::nullopt;
    std::unique_ptr<char[]> owned(data);
    struct Header
    {
        int32_t flags, width, height, nmips;
        char format[4];
        int32_t mip_size;
    } head{};
    if (size < sizeof(head))
        return std::nullopt;
    std::memcpy(&head, data, sizeof(head));
    const bool dxt = head.format[0] == 'D' && head.format[1] == 'X' && head.format[2] == 'T' &&
                     (head.format[3] == '1' || head.format[3] == '3' || head.format[3] == '5');
    if (!dxt || head.flags != 0 || head.width <= 0 || head.height <= 0 || head.nmips <= 0)
    {
        core.Trace("ERROR: lightmap %s: format %.4s, flags %d: only plain DXT1/3/5 lightmaps get our own", file.c_str(),
                   head.format, head.flags);
        return std::nullopt;
    }
    const uint32_t block = head.format[3] == '1' ? 8 : 16;
    size_t offset = sizeof(head);
    uint32_t w = static_cast<uint32_t>(head.width), h = static_cast<uint32_t>(head.height);
    for (int32_t m = 1; m < head.nmips && w > kMaxWidth && w > 4 && h > 4; ++m)
    {
        offset += static_cast<size_t>((w + 3) / 4) * ((h + 3) / 4) * block;
        w /= 2;
        h /= 2;
    }
    const size_t level = static_cast<size_t>((w + 3) / 4) * ((h + 3) / 4) * block;
    if (offset + level > size)
    {
        core.Trace("ERROR: lightmap %s is shorter than its %dx%d %d-level header says", file.c_str(), head.width,
                   head.height, head.nmips);
        return std::nullopt;
    }
    storm::render::EffectsLightmap map;
    map.width = w;
    map.height = h;
    std::memcpy(map.format.data(), head.format, 4);
    map.data.assign(reinterpret_cast<const uint8_t *>(data) + offset, reinterpret_cast<const uint8_t *>(data) + offset + level);
    return map;
}

} // namespace

void Location::ReportLightmaps()
{
    lightmapsReported_ = true;
    const char *id = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("id")) : nullptr;
    if (interior_)
    {
        core.Trace("Location %s: one walks under a roof here (ReportGeometry): no town light", id ? id : "?");
        return; // no sun indoors
    }
    std::vector<glm::vec3> positions;
    std::vector<std::array<float, 2>> uvs;
    std::vector<uint32_t> indices, triangle_lightmap;
    std::vector<storm::render::EffectsLightmap> lightmaps;
    std::vector<std::string> files;
    std::vector<glm::vec3> local;
    std::vector<glm::vec2> local_uvs;
    std::vector<uint32_t> local_indices;
    for (int32_t i = 0; i < model.Models(); ++i)
    {
        MODEL *m = model[i];
        if (!m || !model.IsStill(i))
            continue;
        for (int32_t n = 0;; ++n)
        {
            NODE *node = m->GetNode(n);
            if (!node)
                break;
            if (!node->geo || node->geo->LightmapFile().empty())
                continue;
            if (node->geo->LightmapTexture() < 0)
            {
                core.Trace("ERROR: Location %s: model %s has the lightmap %s but no texture of it: it keeps the game's",
                           id ? id : "?", model.GetModelName(i), node->geo->LightmapFile().c_str());
                continue;
            }
            const std::string &file = node->geo->LightmapFile();
            auto known = std::find(files.begin(), files.end(), file);
            uint32_t lightmap = static_cast<uint32_t>(known - files.begin());
            if (known == files.end())
            {
                auto map = ReadLightmap(file);
                if (!map)
                {
                    core.Trace("ERROR: Location %s: lightmap %s of model %s cannot be read: it keeps the game's "
                               "lightmap", id ? id : "?", file.c_str(), model.GetModelName(i));
                    continue;
                }
                map->texture = rs->GetTextureFromID(node->geo->LightmapTexture());
                files.push_back(file);
                lightmaps.push_back(std::move(*map));
            }
            local.clear();
            local_uvs.clear();
            local_indices.clear();
            if (!node->geo->AppendLightmapTriangles(local, local_uvs, local_indices))
            {
                core.Trace("ERROR: Location %s: the buffers of model %s cannot be read: it keeps the game's lightmap",
                           id ? id : "?", model.GetModelName(i));
                continue;
            }
            const auto base = static_cast<uint32_t>(positions.size());
            for (size_t v = 0; v < local.size(); ++v)
            {
                positions.push_back(storm::math::transformPoint(node->glob_mtx, local[v]));
                uvs.push_back({local_uvs[v].x, local_uvs[v].y});
            }
            for (const uint32_t index : local_indices)
                indices.push_back(base + index);
            triangle_lightmap.insert(triangle_lightmap.end(), local_indices.size() / 3, lightmap);
        }
    }
    if (lightmaps.empty())
        core.Trace("Location %s: no model carries a readable lightmap (shadow.tga): no town light", id ? id : "?");
    storm::render::SetEffectsLightmaps(id ? id : "", positions, uvs, indices, triangle_lightmap, lightmaps);
}

bool Location::Init()
{
    // renderer
    rs = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!rs)
        throw std::runtime_error("No service: renderer");
    rs->SetRenderState(D3DRS_LIGHTING, FALSE);

    core.SetLayerType(EXECUTE, layer_type_t::execute);
    core.AddToLayer(EXECUTE, GetId(), 10);

    core.SetLayerType(REALIZE, layer_type_t::realize);
    core.AddToLayer(REALIZE, GetId(), 100000);

    lightsid = core.CreateEntity("Lights");
    loceffectsid = core.CreateEntity("LocationEffects");

    enemyBarsTexture = rs->TextureCreate("LocEfx\\state_bars.tga");
    overheadHud.SetRenderer(rs);

    lighter = core.CreateEntity("Lighter");
    LoadNpcTuning();
    // The location's recorded Vulkan pipelines are created while it loads (storm/render/pipelines.hpp).
    const char *id = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("id")) : nullptr;
    if (!id)
        core.Trace("Location::Init: the location has no id: its pipelines are recorded as location/?");
    const char *type = AttributesPointer ? static_cast<const char *>(AttributesPointer->GetAttribute("type")) : nullptr;
    if (type && (storm::iEquals(type, "jungle") || storm::iEquals(type, "x_jungle")))
        core.Send_Message(loceffectsid, "s", "Fireflies");
    storm::preload::BeginPlace(fmt::format("land/{}/{}", type ? type : "?", id ? id : "?"));
    storm::render::BeginScenePipelines(("location/" + std::string(id ? id : "?")).c_str(), GetId());
    // A place out at sea (a main menu's ship) asks for the open sea's waves by the attribute.
    storm::sea::SetSceneLocation(AttributesPointer && AttributesPointer->GetAttributeAsDword("oceanFollowCamera", 0) != 0);
    // Read once: a script turns it off for one visit before the location is made.
    const ATTRIBUTES *rocking = AttributesPointer ? AttributesPointer->GetAttributeClass("deckRocking") : nullptr;
    if (rocking && rocking->GetAttributeAsDword("enabled", 0) != 0)
    {
        rocking_.emplace();
        spdlog::info("location: the deck rocks on its sea");
    }
    return true;
}

void Location::Execute(uint32_t delta_time)
{
    bSwimming = AttributesPointer->GetAttributeAsDword("swimming", 1) != 0;

    // Updating characters
    if (!isDebugView)
        Update(delta_time);
    // Updating messages
    const auto dltTime = delta_time * 0.001f;
    for (int32_t i = 0; i < sizeof(message) / sizeof(DmgMessage); i++)
    {
        if (message[i].alpha <= 0.0f)
            continue;
        message[i].p.y += dltTime * 0.2f;
        message[i].alpha -= dltTime * 0.4f;
    }
    // Updating data for grass
    auto *grs = static_cast<Grass *>(core.GetEntityPointer(grass));
    if (grs)
    {
        grs->characters.resize(supervisor.character.size());
        for (size_t i = 0; i < supervisor.character.size(); i++)
        {
            supervisor.character[i].c->GetGrassPosition(grs->characters[i].pos, grs->characters[i].lastPos);
            grs->characters[i].chr = supervisor.character[i].c;
            grs->characters[i].useCounter = 0;
        }
    }
    UpdateDynamicObjects(dltTime);
    if (rocking_)
        RockDeck(dltTime);
    // Location update
    locationTimeUpdate += dltTime;
    if (locationTimeUpdate > 1.0f)
    {
        core.Event("LocationTimeUpdate", "f", locationTimeUpdate);
        locationTimeUpdate = 0.0f;
    }
}

void Location::RockDeck(float seconds)
{
    SeaHeightField field;
    auto *sea = static_cast<SEA_BASE *>(core.GetEntityPointer(core.GetEntityId("sea")));
    if (sea && sea->HeightField(field))
        rocking_->Update(seconds, [&](float x, float z) { return sea->WaveXZ(x, z) - field.mean_level; });
    else
        rocking_->Update(seconds, {});
    storm::render::SetEnvironmentFrame(rocking_->Frame());
}

void Location::Realize(uint32_t delta_time)
{
    // The first frame: every model of the location (always, day/night, back) is loaded by now.
    if (!geometryReported_)
        ReportGeometry();
    if (!lightmapsReported_)
        ReportLightmaps();
    MarkStillModels();
    const auto fDeltaTime = static_cast<float>(delta_time) * 0.001f;

    fCausticFrame += fDeltaTime * fCausticSpeed;
    if (farFoliage_)
        farFoliage_->Draw({});
    if (foliage_)
        foliage_->Draw({});

    while (fCausticFrame >= 32.0f)
        fCausticFrame -= 32.0f;

    // Rendering locators
    const bool questMarksShown =
        !AttributesPointer || !AttributesPointer->GetAttributeAsDword("landQuestMarksHidden", 0);
    for (int32_t i = 0; i < numLocators; i++)
    {
        if (locators[i]->isVisible)
            DrawLocators(locators[i]);
        if (questMarksShown)
            overheadHud.DrawQuestPointers(*locators[i]);
    }
    if (IsDebugView())
    {
        // Patch rendering
        ptc.DebugDraw(rs, delta_time * 0.001f);
        // Location information
        const char *c = nullptr;
        if (AttributesPointer)
        {
            c = AttributesPointer->GetAttribute("id");
        }
        if (!c)
            c = "ID not found";
        rs->Print(10, 10, "Location ID: '%s'", c);
        if (IsExDebugView())
        {
            for (int32_t i = 0; i < model.Models(); i++)
            {
                rs->Print(10, 40 + i * 26, "%2i mdl: '%s.gm'", i, model.GetModelName(i));
            }
        }
    }
    // Updating characters
    if (isDebugView && !storm::loading::active)
        Update(delta_time);
    // Rendering messages
    auto i = curMessage;
    for (int32_t c = 0; c < sizeof(message) / sizeof(DmgMessage); c++, i--)
    {
        if (i < 0)
            i = sizeof(message) / sizeof(DmgMessage) - 1;
        if (message[i].alpha <= 0.0f)
            continue;
        // Print(message[i].p, 10.0f, 0, message[i].alpha, message[i].c, 0.8f, "%.0f/%.0f", message[i].hit,
        if (message[i].text.empty())
            Print(message[i].p, 10.0f, 0, message[i].alpha, message[i].c, 0.8f, "%.0f", message[i].hit);
        else
            Print(message[i].p, 10.0f, 0, message[i].alpha, message[i].c, 0.8f, "%s", message[i].text.c_str());
    }
    // Drawing bars over characters
    // Whom the player fights: the attack mark's character, grown bars, chosen anew every frame
    const Character *target = nullptr;
    if (overheadHud.Active() || overheadHud.MarksActive())
    {
        auto *const player = static_cast<Player *>(supervisor.player);
        target = player && player->IsFight() && !player->IsDead() && player->BetweenFightActions()
                     ? player->FindAttackCharacter()
                     : nullptr;
    }
    if (overheadHud.Active())
        overheadHud.Draw(*this, bDrawBars, target);
    else if (bDrawBars)
        DrawEnemyBars();
    if (overheadHud.MarksActive())
        overheadHud.DrawMarks(*this, target, fDeltaTime);
    enemyBarsCount = 0;
}

Lights *Location::GetLights() const
{
    return static_cast<Lights *>(core.GetEntityPointer(lightsid));
}

void Location::Update(uint32_t delta_time)
{
    const uint32_t max_delta_time = 500;
    const auto maxDltTime = 0.1f;
    if (delta_time > max_delta_time)
        delta_time = max_delta_time;
    auto dltTime = delta_time * 0.001f;
    // Model effects
    model.Update(dltTime);
    // Characters
    if (!isPause)
    {
        routeBudget_ = {};
        const float frameTime = dltTime;
        supervisor.PreUpdate(frameTime);
        for (; dltTime > maxDltTime; dltTime -= maxDltTime)
            supervisor.Update(maxDltTime);
        if (dltTime > 0.0f)
            supervisor.Update(dltTime);
        supervisor.PostUpdate(frameTime);
    }
    else
        supervisor.Update(0.0f);
}

uint64_t Location::ProcessMessage(MESSAGE &message)
{
    int32_t i;
    float u0, v0, u1, v1;
    float ax, ay, az;
    int32_t level;
    LocatorArray *la;
    const auto code = message.Long();
    switch (code)
    {
    case MSG_LOCATION_ADD_MODEL: {
        const std::string &name = message.String();
        const std::string &tech = message.String();
        level = message.Long();

        const auto dynamicLightsOn = storm::location::ReadOptionalLong(message, 4).value_or(0);

        lastLoadStaticModel = LoadStaticModel(name.c_str(), tech.c_str(), level, dynamicLightsOn == 1);
        if (lastLoadStaticModel < 0)
            return false;
        AddModelLocators(lastLoadStaticModel);
        if (storm::foliage::PlaceDrawer::HasVariant(foliageFolder_, name))
        {
            foliageVariants_.push_back(name);
            foliage_ = storm::foliage::PlaceDrawer::Load(*rs, foliageFolder_, storm::foliage::Scene::Land, foliageVariants_);
        }
        return true;
    }
    case MSG_LOCATION_ADD_OBJECT_CONTAINER: {
        const std::string &name = message.String();
        const std::string &tech = message.String();
        level = message.Long();
        const auto dynamicLightsOn = storm::location::ReadOptionalLong(message, 4).value_or(0);
        return AddObjectContainer(name, tech.c_str(), level, dynamicLightsOn == 1);
    }
    case MSG_LOCATION_DELETE_OBJECT_CONTAINER:
        DeleteObjectContainer(message.String());
        return 1;
    case MSG_LOCATION_GET_MODEL:
        if (lastLoadStaticModel < 0)
            return 0;
        if (!model.IsValidateIndex(lastLoadStaticModel))
            return 0;
        if (!core.GetEntityPointer(model.ID(lastLoadStaticModel)))
            return 0;
        message.ScriptVariablePointer()->Set(model.ID(lastLoadStaticModel));
        return 1;
    case MSG_LOCATION_MODEL_SET_POS: {
        if (lastLoadStaticModel < 0)
            return 0;
        if (!model.IsValidateIndex(lastLoadStaticModel))
            return 0;
        if (!model[lastLoadStaticModel])
            return 0;
        // Looking for a group
        const std::string &name = message.String();
        la = FindLocatorsGroup(name.c_str());
        if (!la)
            return 0;
        // Looking for a locator
        const std::string &name2 = message.String();
        i = la->FindByName(name2.c_str());
        if (i < 0)
            return 0;
        la->GetLocatorPos(i, model[lastLoadStaticModel]->mtx);
        return 1;
    }
    case MSG_LOCATION_MODEL_SET_ROT:
        if (lastLoadStaticModel < 0)
            return 0;
        u0 = message.Float(); // rx
        v0 = message.Float(); // ry
        u1 = message.Float(); // rz
        model.SetRotation(lastLoadStaticModel, u0, v0, u1);
        return 1;
    case MSG_LOCATION_MODEL_SET_ROT_ANGLE:
        if (lastLoadStaticModel < 0)
            return 0;
        ax = message.Float(); // ax
        ay = message.Float(); // ay
        az = message.Float(); // az
        model.SetRotationAngle(lastLoadStaticModel, ax, ay, az);
        return 1;
    case MSG_LOCATION_MODEL_SET_UVS:
        if (lastLoadStaticModel < 0)
            return 0;
        u0 = message.Float();
        v0 = message.Float();
        u1 = message.Float();
        v1 = message.Float();
        model.SetUVSlide(lastLoadStaticModel, u0, v0, u1, v1);
        return 1;
    case MSG_LOCATION_MODEL_LAMPS:
        if (lastLoadStaticModel < 0)
            return 0;
        if (auto *const lights = GetLights())
            return lights->AddLampModel(model.ID(lastLoadStaticModel));
        return 0;
    case MSG_LOCATION_MODEL_REFLECTION:
        if (lastLoadStaticModel < 0)
            return 0;
        model.SetReflection(lastLoadStaticModel, message.Float());
        return 1;
    case MSG_LOCATION_SET_CHRS_PATCH: {
        const std::string &name = message.String();
        return LoadCharacterPatch(name.c_str());
    }
    case MSG_LOCATION_SET_JMP_PATCH: {
        const std::string &name = message.String();
        return LoadJumpPatch(name.c_str());
    }
    case MSG_LOCATION_SET_GRS_PATCH: {
        const std::string &name = message.String();
        const std::string &tech = message.String();
        return LoadGrass(name.c_str(), tech.c_str());
    }
    case MSG_LOCATION_UPDATELOCATORS:
        UpdateLocators();
        return 1;
    case MSG_LOCATION_MODELSPATH:
        model.modelspath = message.String();
        model.UpdateModelsPath();
        // The scripts send the same folder again for the location's other models.
        if (model.modelspath != foliageFolder_)
        {
            foliageFolder_ = model.modelspath;
            foliageVariants_.clear();
            foliage_ = storm::foliage::PlaceDrawer::Load(*rs, model.modelspath, storm::foliage::Scene::Land);
            farFoliage_ = storm::foliage::PlaceDrawer::Load(*rs, model.modelspath, storm::foliage::Scene::Background);
        }

        core.Send_Message(lighter, "ss", "ModelsPath", model.modelspath.c_str());

        return 1;
    case MSG_LOCATION_TEXTURESPATH:
        model.texturespath = message.String();
        model.UpdateTexturesPath();
        return 1;
    case MSG_LOCATION_LIGHTPATH:
        model.lightpath = message.String();
        model.UpdateLightPath();
        core.Send_Message(lighter, "ss", "LightPath", model.lightpath.c_str());

        return 1;
    case MSG_LOCATION_SHADOWPATH:
        model.shadowpath = message.String();
        model.UpdateShadowPath();
        return 1;
    case MSG_LOCATION_PAUSE:
        isPause = message.Long() != 0;
        return 1;
    case MSG_LOCATION_VIEWLGROUP: {
        const std::string &name = message.String();
        la = FindLocatorsGroup(name.c_str());
        if (!la)
            return 0;
        la->isVisible = true;
        la->kViewRadius = message.Float();
        la->viewDist = message.Float();
        la->color = message.Long();
        isDebugView = true;
        return 1;
    }
    case MSG_LOCATION_HIDELGROUP: {
        const std::string &name = message.String();
        la = FindLocatorsGroup(name.c_str());
        if (!la)
            return 0;
        la->isVisible = false;
        la->kViewRadius = 0.0f;
        isDebugView = false;
        for (i = 0; i < numLocators; i++)
        {
            if (locators[i]->isVisible)
            {
                isDebugView = true;
                break;
            }
        }
        return 1;
    }
    case MSG_LOCATION_SETQUESTPOINTER:
    case MSG_LOCATION_HIDEQUESTPOINTER: {
        const std::string &group = message.String();
        const std::string &name = message.String();
        la = FindLocatorsGroup(group.c_str());
        const int32_t index = la ? la->FindByName(name.c_str()) : -1;
        if (index < 0)
        {
            spdlog::warn("location: no locator '{}' in group '{}' for a quest pointer", name, group);
            return 0;
        }
        la->SetQuestPointer(index, code == MSG_LOCATION_SETQUESTPOINTER);
        return 1;
    }
    case MSG_LOCATION_GRP_RADIUS: {
        const std::string &name = message.String();
        la = FindLocatorsGroup(name.c_str());
        if (!la)
            return 0;
        la->radius = message.Float();
        return 1;
    }
    case MSG_LOCATION_LOC_RADIUS: {
        const std::string &name = message.String();
        la = FindLocatorsGroup(name.c_str());
        if (!la)
            return 0;
        const std::string &name2 = message.String();
        i = la->FindByName(name2.c_str());
        if (i < 0)
            return 0;
        la->SetLocatorRadius(i, message.Float());
        return 1;
    }
    case MSG_LOCATION_LOC_EXISTS: {
        const std::string &name = message.String();
        if (CheckIfLocatorExists(name.c_str()))
            return 1;
        return 0;
    }
    case MSG_LOCATION_CHECKENTRY:
        u0 = message.Float(); // x
        v0 = message.Float(); // y
        u1 = message.Float(); // z
        return supervisor.CheckPosition(u0, v0, u1, nullptr);
    case MSG_LOCATION_SETCHRPOSITIONS:
        supervisor.SetSavePositions();
        break;
    case MSG_LOCATION_TLPCHRPOSITIONS:
        supervisor.DelSavePositions(true);
        break;
    case MSG_LOCATION_CLRCHRPOSITIONS:
        supervisor.DelSavePositions(false);
        break;
    case MSG_LOCATION_ADD_LIGHT: {
        auto *const lights = GetLights();
        if (!lights)
            return false;
        const std::string &name = message.String();
        i = lights->FindLight(name.c_str());
        if (i < 0)
            return false;
        u0 = message.Float();
        v0 = message.Float();
        u1 = message.Float();
        lights->AddLight(i, glm::vec3(u0, v0, u1));
        // The scripts that once asked AddFlys at every light of this type ask EnableLampFlys instead.
        if (lampFlys_ && storm::iEquals(name, "lamp"))
            core.Send_Message(core.GetEntityId("LocationEffects"), "sfffs", "AddScheduledFly", u0, v0, u1, name.c_str());
        return true;
    }
    case MSG_LOCATION_EX_MSG: {
        const std::string &name = message.String();
        return MessageEx(name.c_str(), message);
    }
    case MSG_LOCATION_VIEWSTATEBARS:
        bDrawBars = message.Long() != 0;
        return 1;
    case MSG_LOCATION_DYNAMIC_OBJECT:
        return DynamicObjectMessage(message);
    default:
        storm::location::ReportUnknownCommand("location message", std::to_string(code));
    }
    return 0;
}

// Find locator group
LocatorArray *Location::FindLocatorsGroup(const char *gName)
{
    if (!gName || !gName[0])
        return nullptr;
    const auto hash = LocatorArray::CalcHashString(gName);
    for (int32_t i = 0; i < numLocators; i++)
    {
        if (locators[i]->CompareGroup(gName, hash))
            return locators[i];
    }
    return nullptr;
}

bool Location::CheckIfLocatorExists(const char *lName)
{
    for (int32_t i = 0; i < numLocators; i++)
    {
        if (locators[i]->FindByName(lName) != -1)
        {
            return true;
        }
    }

    return false;
}

int32_t Location::LoadStaticModel(const char *modelName, const char *tech, int32_t level, bool useDynamicLights)
{
    const auto im = model.CreateModel(modelName, tech, level, true, useDynamicLights ? lightsid : invalid_entity);
    if (im < 0)
        return -1;
    storm::sea::OfferSceneSurf(model.ModelsPath());
    // Pointer to geometry
    auto *mdl = model[im];
    if (!mdl)
    {
        model.DeleteModel(im);
        return -1;
    }
    auto *const node = mdl->GetNode(0);
    if (!node)
    {
        model.DeleteModel(im);
        return -1;
    }
    auto *const g = node->geo;
    if (!g)
    {
        model.DeleteModel(im);
        return -1;
    }
    // A model the game baked for other hours but not for this one (the furniture of houses in the late evening)
    // would be drawn with its own colours, full bright in a dark room: it is lit by the lights around it instead, as
    // the models the scripts mark for dynamic light, so it stands in the light of the place.
    if (!useDynamicLights)
        for (int32_t n = 0;; ++n)
        {
            NODE *part = mdl->GetNode(n);
            if (!part)
                break;
            if (part->geo && part->geo->LostBakedLight())
            {
                core.Trace("Location: model %s has no baked colours for this hour: lit by the lights around it", modelName);
                core.Send_Message(model.RealizerID(im), "lii", 1, mdl->GetId(), lightsid);
                break;
            }
        }
    // Add the model to special layers
    core.AddToLayer(SHADOW, mdl->GetId(), 10);
    core.AddToLayer(SUN_TRACE, mdl->GetId(), 10);
    core.AddToLayer(BLOOD, mdl->GetId(), 100);
    core.AddToLayer(RAIN_DROPS, mdl->GetId(), 100);
    core.Send_Message(lighter, "ssi", "AddModel", modelName, mdl->GetId());

    return im;
}

// A script's model brings its locators into the place's, in the place's space: the scripts' models are drawn
// untransformed. A placed prop's locators stay its own (its lights, flames and seats): merged here they would sit in
// the prop's model space, at the place's origin, under names every copy of the prop shares.
void Location::AddModelLocators(int32_t im)
{
    GEOS *const g = model[im]->GetNode(0)->geo;
    GEOS::INFO ginfo;
    GEOS::LABEL label;
    g->GetInfo(ginfo);
    for (int32_t i = 0; i < ginfo.nlabels; i++)
    {
        g->GetLabel(i, label);
        if (!label.group_name || !label.group_name[0])
            continue;
        const auto hash = LocatorArray::CalcHashString(label.group_name);
        int32_t j;
        for (j = 0; j < numLocators; j++)
        {
            if (locators[j]->CompareGroup(label.group_name, hash))
                break;
        }
        if (j == numLocators)
        {
            if (numLocators == maxLocators)
            {
                maxLocators += 16;
                locators.resize(maxLocators);
            }
            numLocators++;
            locators[j] = new LocatorArray(label.group_name);
        }
        const auto locIndex = locators[j]->FindByName(label.name);
        if (locIndex < 0)
        {
            auto &mtxx = *((glm::mat4 *)label.m);
            for (int32_t me = 0; me < 16; me++)
                if (std::isnan(storm::math::data(mtxx)[me]))
                {
                    core.Trace("Location: locator %s::%s in position have NaN value, reset it!", label.group_name,
                               label.name);
                    mtxx = glm::mat4(1.0f);
                    break;
                }
            locators[j]->AddLocator(mtxx, label.name);
        }
        else
        {
            locators[j]->SetNewMatrix(locIndex, *((glm::mat4 *)label.m));
        }
    }
}

void Location::LoadNpcTuning()
{
    constexpr const char *file = "resource\\ini\\npc_ai_tuning.json";
    if (!fio->_FileOrDirectoryExists(file))
        return;
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->LoadFile(file, &data, &size))
    {
        spdlog::error("NPC AI settings: {} cannot be read; the defaults are used", file);
        return;
    }
    const std::unique_ptr<char[]> owned(data);
    const auto load = storm::location::ApplyNpcTuning(std::string_view(data, size), npcTuning);
    if (!load.error.empty())
        spdlog::error("NPC AI settings: {}: {}; the defaults are used", file, load.error);
    // Every location reads the file again: what it lacks is said once.
    static bool reported = false;
    if (std::exchange(reported, true))
        return;
    if (!load.missing.empty())
        spdlog::warn("NPC AI settings: {} leaves out {}: the engine's values are used", file,
                     fmt::join(load.missing, ", "));
    if (!load.unknown.empty())
        spdlog::warn("NPC AI settings: {} names {}, which the engine does not read", file, fmt::join(load.unknown, ", "));
}

const storm::location::ShotEffects &Location::GetShotEffects()
{
    if (shotEffects)
        return *shotEffects;
    shotEffects.emplace();
    const auto read = [](const char *file, const auto &parse) {
        if (!fio->_FileOrDirectoryExists(file))
            return;
        char *data = nullptr;
        uint32_t size = 0;
        if (!fio->LoadFile(file, &data, &size))
        {
            spdlog::error("Shot effects: {} cannot be read", file);
            return;
        }
        const std::unique_ptr<char[]> owned(data);
        std::string error;
        parse(std::string_view(data, size), error);
        if (!error.empty())
            spdlog::error("Shot effects: {}: {}", file, error);
    };
    read("resource\\ini\\shooting_effects.json", [this](std::string_view json, std::string &error) {
        *shotEffects = storm::location::ParseShotEffects(json, error);
        if (!error.empty())
            shotEffects->enabled = false;
    });
    read("resource\\ini\\shooting_ignition.json", [this](std::string_view json, std::string &error) {
        storm::location::ParseShotIgnition(json, *shotEffects, error);
    });
    return *shotEffects;
}

bool Location::AddObjectContainer(const std::string &name, const char *tech, int32_t level, bool useDynamicLights)
{
    if (!objectLibrary)
    {
        objectLibrary = storm::location::LoadObjectLibrary();
        for (const auto &error : objectLibrary->errors)
            spdlog::error("LocationObjects: {}: {}", storm::location::kObjectLibraryFile, error);
        if (objectLibrary->valid)
            spdlog::info("LocationObjects: loaded {} object definitions", objectLibrary->models.size());
    }
    if (!objectLibrary->valid)
    {
        spdlog::error("LocationObjects: container '{}' not placed: no object library", name);
        return false;
    }
    auto *gs = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    if (!gs)
        throw std::runtime_error("No service: geometry");
    const std::string containerPath = model.modelspath + name;
    if (objectContainers.contains(storm::AsciiLower(containerPath)))
    {
        // A place that names its container and whose folder is searched for containers too sends it twice.
        spdlog::info("LocationObjects: container '{}' already stands: not placed again", name);
        return true;
    }
    // The container is read for its locators only.
    GEOS *container = gs->CreateGeometry(containerPath.c_str(), "", LOAD_LABELS_ONLY);
    if (!container)
    {
        spdlog::error("LocationObjects: cannot load container '{}'", containerPath);
        return false;
    }
    const auto locatorsOfContainer = storm::location::ContainerLocators(*container);
    gs->DeleteGeometry(container);

    StartDynamicObjects();
    propLook_ = {tech, level, useDynamicLights};
    const auto expansion = storm::location::ExpandContainer(locatorsOfContainer, *objectLibrary);
    for (const auto &problem : expansion.problems)
        spdlog::error("LocationObjects: container '{}': {}", name, problem);
    const nlohmann::json state = storm::location::LoadContainerState(containerPath);
    const std::set<std::string> absent = AbsentPlacements(containerPath, state);
    // The props live in the shared models\object folder, not in the location's.
    const std::string locationModels = model.modelspath;
    model.modelspath = "object\\";
    core.Send_Message(lighter, "ss", "ModelsPath", model.modelspath.c_str());
    auto &placed = objectContainers[storm::AsciiLower(containerPath)];
    for (const auto &instance : expansion.instances)
    {
        const std::string id = storm::AsciiLower(instance.locator);
        if (absent.contains(id))
        {
            spdlog::info("LocationObjects: '{}' {} at ({:.1f}, {:.1f}, {:.1f}) is absent at this hour", instance.model, id,
                         instance.transform[3].x, instance.transform[3].y, instance.transform[3].z);
            continue;
        }
        const auto im = LoadStaticModel(instance.model.c_str(), tech, level, useDynamicLights);
        if (im < 0)
        {
            spdlog::error("LocationObjects: cannot load model '{}' for locator group '{}' of container '{}'",
                          instance.model, instance.group, name);
            continue;
        }
        model[im]->mtx = instance.transform;
        placed.push_back(model.ID(im));
        const auto own = state.find(id);
        AddDynamicObject(storm::AsciiLower(containerPath), instance, model.ID(im), own == state.end() ? nullptr : &*own);
        if (const auto preset = storm::location::PlacementPreset(state, name, id))
            for (int32_t n = 0; NODE *node = model[im]->GetNode(n); n++)
                if (node->geo)
                    node->geo->SetTexturePreset(*preset);
        AddPropLighting(model.ID(im), instance);
    }
    propsDirty_ = true;
    model.modelspath = locationModels;
    core.Send_Message(lighter, "ss", "ModelsPath", model.modelspath.c_str());
    spdlog::info("LocationObjects: spawned {} instances from container '{}' ({} absent at this hour)", placed.size(),
                 name, absent.size());
    return true;
}

std::optional<entid_t> Location::CreateDynamicObjectModel(const std::string &prefab, const std::string &modelName,
                                                         const glm::mat4 &transform)
{
    const std::string locationModels = model.modelspath;
    model.modelspath = "object\\";
    core.Send_Message(lighter, "ss", "ModelsPath", model.modelspath.c_str());
    const auto im = LoadStaticModel(modelName.c_str(), propLook_.tech.c_str(), propLook_.level, propLook_.dynamicLights);
    model.modelspath = locationModels;
    core.Send_Message(lighter, "ss", "ModelsPath", model.modelspath.c_str());
    if (im < 0)
    {
        spdlog::error("LocationObjects: cannot load model '{}' of created object '{}'", modelName, prefab);
        return std::nullopt;
    }
    model[im]->mtx = transform;
    createdProps_.push_back(model.ID(im));
    AddPropLighting(model.ID(im), {modelName, prefab, prefab, transform});
    propsDirty_ = true;
    return model.ID(im);
}

std::set<std::string> Location::AbsentPlacements(const std::string &containerPath, const nlohmann::json &state)
{
    const bool scheduled = std::ranges::any_of(state.items(), [](const auto &entry) {
        return entry.value().is_object() && entry.value().contains("schedule");
    });
    if (!scheduled)
        return {};
    // The hour of the game the scripts keep, as Caribbean Legend reads it when a container is placed.
    auto *environment = static_cast<VDATA *>(core.GetScriptVariable("Environment"));
    ATTRIBUTES *root = environment ? environment->GetAClass() : nullptr;
    const char *time = root ? static_cast<const char *>(root->GetAttribute("time")) : nullptr;
    const float hour = time ? static_cast<float>(std::atof(time)) : -1.0f;
    if (!(hour >= 0.0f && hour < 24.0f))
    {
        spdlog::error("LocationObjects: container '{}' has placements with hours but Environment.time is {}; all are "
                      "placed",
                      containerPath, time ? time : "missing");
        return {};
    }
    std::vector<std::string> problems;
    auto absent = storm::location::AbsentPlacements(state, hour, problems);
    for (const auto &problem : problems)
        spdlog::error("LocationObjects: container '{}': {}", containerPath, problem);
    return absent;
}

void Location::DeleteObjectContainer(const std::string &name)
{
    const auto found = objectContainers.find(storm::AsciiLower(model.modelspath + name));
    if (found == objectContainers.end())
        return;
    if (dynamicObjects)
        RemoveDynamicObjects(found->second);
    for (const auto id : found->second)
        RemovePropLighting(id);
    for (const auto id : found->second)
        for (int32_t i = 0; i < model.Models(); i++)
            if (model.ID(i) == id)
            {
                model.DeleteModel(i);
                break;
            }
    objectContainers.erase(found);
    propsDirty_ = true;
}

void Location::AddPropLighting(entid_t prop, const storm::location::ObjectInstance &placement)
{
    auto *const lights = GetLights();
    if (!lights)
        return;
    storm::location::PropLightingRules rules;
    rules.light_group = dynamicObjects->registry.LightGroup(placement.model);
    // A prop that names no light type takes the place's: the type the game gives that locator group here.
    rules.group_type = [this](const std::string &group) {
        const char *type =
            AttributesPointer
                ? static_cast<const char *>(AttributesPointer->GetAttribute(("models.night.lights." + group).c_str()))
                : nullptr;
        return std::string(type ? type : "");
    };
    rules.landfire = FindLocatorsGroup("landfire") != nullptr;
    rules.heaters_disabled = AttributesPointer && AttributesPointer->GetAttributeAsDword("heaters_disable", 0) == 1;
    const auto locators = dynamicObjects->ModelLocators(prop);
    const auto lighting = storm::location::PropLightingOf(locators, placement.transform, rules);
    for (const auto &problem : lighting.problems)
        spdlog::error("LocationObjects: prop '{}': {}", placement.model, problem);
    for (const auto &light : lighting.lights)
    {
        const int32_t type = lights->FindLight(light.type.c_str());
        if (type < 0)
        {
            spdlog::error("LocationObjects: prop '{}': light type '{}' is not in lights.ini", placement.model,
                          light.type);
            continue;
        }
        lights->AddLight(type, light.position, prop);
    }
    auto &flames = propFlames_[prop];
    for (const auto &flame : lighting.flames)
        if (const auto instance = storm::effects::PlayLitEffect(
                flame.effect, {flame.position.x, flame.position.y, flame.position.z}, flame.type);
            instance != storm::render::effekseer::kNoInstance)
            flames.push_back(instance);
}

void Location::RemovePropLighting(entid_t prop)
{
    if (auto *const lights = GetLights())
        lights->DelLightsOf(prop);
    if (const auto found = propFlames_.find(prop); found != propFlames_.end())
    {
        for (const auto flame : found->second)
            storm::render::effekseer::Stop(flame);
        propFlames_.erase(found);
    }
}

const storm::location::PropCollision &Location::Props()
{
    if (propsDirty_)
        BuildProps();
    return props_;
}

void Location::BuildProps()
{
    propsDirty_ = false;
    routeGraphs_.clear();
    std::unordered_set<entid_t> placed(createdProps_.begin(), createdProps_.end());
    for (const auto &[name, ids] : objectContainers)
        placed.insert(ids.begin(), ids.end());
    // The props' collision geometry, as Caribbean Legend takes it: every visible prop that stands still, without
    // the parts that are a floor.
    std::vector<std::vector<storm::location::PropTriangle>> props;
    std::vector<glm::vec3> corners;
    for (int32_t i = 0; i < model.Models(); ++i)
    {
        MODEL *m = model[i];
        if (!m || !placed.contains(model.ID(i)) || !model.IsVisible(i) || !model.IsStill(i))
            continue;
        m->Update(); // node matrices from the placement, before the first frame draws it
        corners.clear();
        m->AppendObstacles(corners);
        auto &triangles = props.emplace_back();
        for (size_t c = 0; c + 2 < corners.size(); c += 3)
            triangles.push_back({corners[c], corners[c + 1], corners[c + 2]});
        if (props.back().empty())
            props.pop_back();
    }
    props_.Build(props);
    spdlog::info("LocationObjects: {} of {} props collide ({} triangles)", props.size(), placed.size(),
                 props_.Triangles());
}

storm::location::RouteWorld Location::RouteWorldFor(float radius, float height)
{
    using storm::location::RoutePoint;
    storm::location::RouteWorld world;
    world.trace = [this](int32_t node, const glm::vec3 &from, glm::vec3 &to) {
        // Aimed far below the floor (no walking patch drops 100 m within a step), the trace ends on it.
        glm::vec3 pos = from;
        const int32_t end = ptc.Move(node, {to.x, to.y - 100.0f, to.z}, pos);
        if (end < 0 || std::hypot(pos.x - to.x, pos.z - to.z) > 1e-3f)
            return -1;
        to.y = pos.y;
        return end;
    };
    world.clear = [this, radius, height](const glm::vec3 &from, const glm::vec3 &to) {
        return props_.Clear(from, to, radius, height);
    };
    world.free = [this, radius, height](const glm::vec3 &at) { return props_.Free(at, radius, height); };
    world.sight = [this, height](const glm::vec3 &from, const glm::vec3 &to) {
        // Caribbean Legend: a 2.5 cm cylinder 10 cm high, at half the character's height.
        const glm::vec3 waist(0.0f, height * 0.5f - 0.05f, 0.0f);
        return !props_.Sweep(from + waist, to + waist, 0.025f, 0.1f).hit;
    };
    world.patchPath = [this](const RoutePoint &from, const RoutePoint &goal) {
        // The patch's way crosses one triangle per point; Caribbean Legend takes up to 512.
        constexpr int kPoints = 512;
        std::vector<RoutePoint> path;
        RoutePoint at = from;
        for (int i = 0; at.node != goal.node; ++i)
        {
            RoutePoint next;
            if (i == kPoints || !ptc.FindPathDir(at.node, at.pos, goal.node, goal.pos, next.node, next.pos))
                return std::vector<RoutePoint>{};
            path.push_back(next);
            at = next;
        }
        path.push_back(goal);
        return path;
    };
    const auto r = static_cast<int32_t>(std::lround(radius * 40.0f));
    const auto h = static_cast<int32_t>(std::lround(height * 40.0f));
    world.graph = [this, r, h](int level) {
        auto &[graph, reported] = routeGraphs_[{r, h, level}];
        if (!graph)
            graph = std::make_shared<storm::location::RouteGraph>(storm::location::RouteCell(level));
        if (graph->Full() && !reported)
        {
            reported = true;
            spdlog::warn("Navigation: the route grid of {} m cells is full; its searches see no further",
                         graph->Cell());
        }
        return graph;
    };
    return world;
}

bool Location::LoadCharacterPatch(const char *ptcName)
{
    // Form the path to the file
    char path[512];
    strcpy_s(path, "resource\\models\\");
    strcat_s(path, model.modelspath.c_str());
    strcat_s(path, ptcName);
    strcat_s(path, ".ptc");
    // load the patch
    const auto result = ptc.Load(path);
    if (!result)
        core.Trace("Can't loaded patch data file %s.ptc for npc.", ptcName);
    return result;
}

bool Location::LoadJumpPatch(const char *modelName)
{
    if (patchJump >= 0)
        model.DeleteModel(patchJump);
    patchJump = -1;
    if (!modelName || !modelName[0])
        return false;
    patchJump = model.CreateModel(modelName, "", 0, false);
    return patchJump >= 0;
}

bool Location::LoadGrass(const char *modelName, const char *texture)
{
    core.EraseEntity(grass);
    if (!modelName || !modelName[0])
        return true;
    grass = core.CreateEntity("Grass");
    auto *grs = static_cast<Grass *>(core.GetEntityPointer(grass));
    if (!grs)
        return false;
    if (texture && texture[0])
        grs->SetTexture(texture);
    char nm[512];
    strcpy_s(nm, "resource\\models\\");
    strcat_s(nm, model.modelspath.c_str());
    strcat_s(nm, modelName);
    strcat_s(nm, ".grs");
    int32_t ll = strlen(nm);
    if (grs->LoadData(nm))
        return true;
    core.Trace("Can't load grass data file: %s", nm);
    core.EraseEntity(grass);
    return false;
}

// "LoadWorldPickups", <object>: true with the place's points in the object, false where the place has none.
bool Location::LoadWorldPickups(MESSAGE &message)
{
    ATTRIBUTES *const into = message.AttributePointer();
    const char *id = nullptr;
    if (AttributesPointer)
        id = AttributesPointer->GetAttribute("id");
    if (!into || !id)
    {
        spdlog::error("location: LoadWorldPickups needs a location with an id and an object to fill");
        return false;
    }
    storm::location::WriteWorldPickups({}, *into);
    const std::string file = std::string("resource\\ini\\pickups\\") + id + ".json";
    const std::optional<std::string> json = ReadGameFile(file);
    if (!json)
        return false;
    storm::scene_data::Report report;
    const auto points = storm::scene_data::ParseWorldPickups(*json, report);
    for (const std::string &error : report.errors)
        spdlog::error("location: {}: {}", file, error);
    for (const std::string &key : report.unknown_keys)
        spdlog::warn("location: {}: {} is not read", file, key);
    storm::location::WriteWorldPickups(points, *into);
    return !points.empty();
}

bool Location::MessageEx(const char *name, MESSAGE &message)
{
    if (storm::iEquals(name, "DelAllLights"))
    {
        GetLights()->DelAllLights();
    }
    else if (storm::iEquals(name, "SyncEffectLights"))
    {
        const ATTRIBUTES *const placed =
            AttributesPointer ? AttributesPointer->GetAttributeClass("effectLights") : nullptr;
        auto *const lights = GetLights();
        if (!lights)
            return false;
        lights->SetLightsOf(GetId(), placed ? storm::location::ReadPlacedLights(*placed)
                                                 : std::vector<storm::location::PlacedLight>{});
        return true;
    }
    else if (storm::iEquals(name, "LoadWorldPickups"))
    {
        return LoadWorldPickups(message);
    }
    else if (storm::iEquals(name, "AddFlys"))
    {
        const auto effects = core.GetEntityId("LocationEffects");
        const auto x = message.Float();
        const auto y = message.Float();
        const auto z = message.Float();
        core.Send_Message(effects, "sfff", "AddFly", x, y, z);
        return true;
    }
    else if (storm::iEquals(name, "DelFlys"))
    {
        const auto effects = core.GetEntityId("LocationEffects");
        core.Send_Message(effects, "s", "DelFlys");
        lampFlys_ = false;
        return true;
    }
    else if (storm::iEquals(name, "EnableLampFlys"))
    {
        lampFlys_ = true;
        return true;
    }
    else if (storm::iEquals(name, "GetPatchMiddlePos"))
    {
        VDATA *vx = message.ScriptVariablePointer();
        if (!vx)
            return false;
        VDATA *vy = message.ScriptVariablePointer();
        if (!vy)
            return false;
        VDATA *vz = message.ScriptVariablePointer();
        if (!vz)
            return false;
        vx->Set(ptc.middle.x);
        vy->Set(ptc.middle.y);
        vz->Set(ptc.middle.z);
        return true;
    }
    else if (storm::iEquals(name, "AddEagle"))
    {
        eagle = core.CreateEntity("LocEagle");
        return true;
    }
    else if (storm::iEquals(name, "AddLizards"))
    {
        lizards = core.CreateEntity("Lizards");
        return true;
    }
    else if (storm::iEquals(name, "AddRats"))
    {
        rats = core.CreateEntity("LocRats");
        if (!core.Send_Message(rats, "l", message.Long()))
        {
            core.EraseEntity(rats);
            return false;
        }
        return true;
    }
    else if (storm::iEquals(name, "AddCrabs"))
    {
        crabs = core.CreateEntity("LocCrabs");
        if (!core.Send_Message(crabs, "l", message.Long()))
        {
            core.EraseEntity(crabs);
            return false;
        }

        return true;
    }
    else if (storm::iEquals(name, "AddBlood"))
    {
        if (!core.GetEntityPointer(blood))
        {
            blood = core.CreateEntity("Blood");
            core.AddToLayer(EXECUTE, blood, 65540);
            core.AddToLayer(REALIZE, blood, 65540);
        }
        glm::vec3 vPos;
        vPos.x = message.Float();
        vPos.y = message.Float();
        vPos.z = message.Float();
        core.Send_Message(blood, "lfff", 2, vPos.x, vPos.y, vPos.z);
        return true;
    }
    else if (storm::iEquals(name, "TestLocatorsGroup"))
    {
        TestLocatorsInPatch(message);
        return true;
    }
    else if (storm::iEquals(name, "DeleteLocationModel"))
    {
        const std::string &modelname = message.String();
        const int32_t n = model.FindModel(modelname.c_str());
        if (n >= 0)
            model.DeleteModel(n);
        return true;
    }
    else if (storm::iEquals(name, "HideLocationModel"))
    {
        const std::string &modelname = message.String();
        const int32_t n = model.FindModel(modelname.c_str());
        if (n >= 0)
            core.Send_Message(model.RealizerID(n), "ll", 2, 0);
    }
    else if (storm::iEquals(name, "ShowLocationModel"))
    {
        const std::string &modelname = message.String();
        int32_t layer = message.Long();
        const int32_t n = model.FindModel(modelname.c_str());
        if (n >= 0)
            core.Send_Message(model.RealizerID(n), "ll", 2, 1);
    }
    else if (storm::iEquals(name, "SetGrassParams"))
    {
        const float fScale = message.Float();
        const float fMaxWidth = message.Float();
        const float fMaxHeight = message.Float();
        const float fMinVisibleDist = message.Float();
        const float fMaxVisibleDist = message.Float();
        const float fMinGrassLod = message.Float();
        core.Send_Message(grass, "lffffff", MSG_GRASS_SET_PARAM, fScale, fMaxWidth, fMaxHeight, fMinVisibleDist,
                          fMaxVisibleDist, fMinGrassLod);
    }
    else if (storm::iEquals(name, "LoadCaustic"))
    {
        LoadCaustic();
    }
    else if (storm::iEquals(name, "EnableCaustic"))
    {
        bCausticEnable = message.Long() != 0;
    }
    else if (storm::iEquals(name, "SetLandQuestMarksVisible"))
    {
        AttributesPointer->SetAttributeUseDword("landQuestMarksHidden", message.Long() == 0);
    }
    else if (storm::iEquals(name, "SetArchetypeMarkMode"))
    {
        overheadHud.SetArchetypeMarkMode(message.Long());
    }
    else if (storm::iEquals(name, "SetDialogMarkMode"))
    {
        overheadHud.SetDialogMarkMode(message.Long() != 0);
    }
    else if (storm::iEquals(name, "SetAttackMarkMode"))
    {
        overheadHud.SetAttackMarkMode(message.Long() != 0);
    }
    else if (storm::iEquals(name, "SetDeadMarkMode"))
    {
        overheadHud.SetDeadMarkMode(message.Long() != 0);
    }
    else
        storm::location::ReportUnknownCommand("location", name);
    return false;
}

void Location::UpdateLocators()
{
    glm::mat4 mtx;
    if (!AttributesPointer)
        return;
    ATTRIBUTES *atr = AttributesPointer->FindAClass(AttributesPointer, "locators");
    if (atr)
        AttributesPointer->DeleteAttributeClassX(atr);
    AttributesPointer->CreateSubAClass(AttributesPointer, "locators");
    atr = AttributesPointer->FindAClass(AttributesPointer, "locators");
    if (atr)
    {
        // Creating new attributes
        for (int32_t i = 0; i < numLocators; i++)
        {
            char *groupName = locators[i]->GetGroupName();
            atr->CreateSubAClass(atr, groupName);
            ATTRIBUTES *at = atr->FindAClass(atr, groupName);
            if (at)
            {
                for (int32_t j = 0; j < locators[i]->Num(); j++)
                {
                    at->CreateSubAClass(at, locators[i]->Name(j));
                    ATTRIBUTES *a = at->FindAClass(at, locators[i]->Name(j));
                    if (a)
                    {
                        // Radius
                        a->CreateSubAClass(a, "radius");
                        a->SetAttributeUseFloat("radius", locators[i]->GetLocatorRadius(j));
                        // Matrix
                        locators[i]->GetLocatorPos(j, mtx);
                        // Pos
                        a->SetAttributeUseFloat("x", storm::math::pos(mtx).x);
                        a->SetAttributeUseFloat("y", storm::math::pos(mtx).y);
                        a->SetAttributeUseFloat("z", storm::math::pos(mtx).z);
                        // vz
                        a->CreateSubAClass(a, "vz");
                        ATTRIBUTES *v = a->FindAClass(a, "vz");
                        if (v)
                        {
                            v->SetAttributeUseFloat("x", storm::math::vz(mtx).x);
                            v->SetAttributeUseFloat("y", storm::math::vz(mtx).y);
                            v->SetAttributeUseFloat("z", storm::math::vz(mtx).z);
                        }
                        else
                        {
                            core.Trace("Location: Can't create attribute 'locators.%s.%s.vz'!", groupName,
                                       locators[i]->Name(j));
                        }
                        // vy
                        a->CreateSubAClass(a, "vy");
                        v = a->FindAClass(a, "vy");
                        if (v)
                        {
                            v->SetAttributeUseFloat("x", storm::math::vy(mtx).x);
                            v->SetAttributeUseFloat("y", storm::math::vy(mtx).y);
                            v->SetAttributeUseFloat("z", storm::math::vy(mtx).z);
                        }
                        else
                        {
                            core.Trace("Location: Can't create attribute 'locators.%s.%s.vy'!", groupName,
                                       locators[i]->Name(j));
                        }
                        // vx
                        a->CreateSubAClass(a, "vx");
                        v = a->FindAClass(a, "vx");
                        if (v)
                        {
                            v->SetAttributeUseFloat("x", storm::math::vx(mtx).x);
                            v->SetAttributeUseFloat("y", storm::math::vx(mtx).y);
                            v->SetAttributeUseFloat("z", storm::math::vx(mtx).z);
                        }
                        else
                        {
                            core.Trace("Location: Can't create attribute 'locators.%s.%s.vx'!", groupName,
                                       locators[i]->Name(j));
                        }
                    }
                    else
                    {
                        core.Trace("Location: Can't create attribute 'locators.%s.%s'!", groupName,
                                   locators[i]->Name(j));
                    }
                }
            }
            else
            {
                core.Trace("Location: Can't create attribute 'locators.%s'!", groupName);
            }
        }
    }
    else
    {
        core.Trace("Location: Can't create attribute 'locators'!");
    }
}

void Location::DrawLocators(LocatorArray *la)
{
    if (la->kViewRadius > 0.0f)
    {
        // States
        if (!sphereNumTrgs)
            CreateSphere();
        glm::mat4 mPos;
        // Remove textures
        rs->TextureSet(0, -1);
        rs->TextureSet(1, -1);
        // start the technique
        const bool isSet = rs->TechniqueExecuteStart("DbgDrawLocators");
        rs->SetRenderState(D3DRS_TEXTUREFACTOR, la->color);
        for (int32_t i = 0; i < la->Num(); i++)
        {
            // Draw a ball
            la->GetLocatorPos(i, mPos);
            const float rad = la->GetLocatorRadius(i) * la->kViewRadius;
            if (rad <= 0.0f)
                continue;
            mPos[0][0] *= rad;
            mPos[0][1] *= rad;
            mPos[0][2] *= rad;
            mPos[1][0] *= rad;
            mPos[1][1] *= rad;
            mPos[1][2] *= rad;
            mPos[2][0] *= rad;
            mPos[2][1] *= rad;
            mPos[2][2] *= rad;
            rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(mPos));
            rs->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE, sphereNumTrgs, sphereVertex,
                                sizeof(SphVertex), nullptr);
        }
        if (isSet)
            while (rs->TechniqueExecuteNext())
            {
            }
    }
    // sign
    static glm::mat4 mtx, view, prj;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(prj));
    mtx = prj * view;
    // Get the current vp sizes
    static D3DVIEWPORT9 vp;
    rs->GetViewport(&vp);
    const float w = vp.Width * 0.5f;
    const float h = vp.Height * 0.5f;
    glm::vec3 lvrt;
    storm::math::ProjectedPoint vrt;
    const int32_t fh = rs->CharHeight(FONT_DEFAULT);
    const int32_t gw = rs->StringWidth(la->GetGroupName()) / 2;
    storm::math::invertRigid(view);
    const float d = glm::dot(storm::math::vz(view), storm::math::pos(view));
    const float viewDst = la->viewDist * la->viewDist;
    for (int32_t i = 0; i < la->Num(); i++)
    {
        float lbh = la->GetLocatorRadius(i) * la->kViewRadius;
        if (lbh <= 0.0f)
            continue;
        if (lbh > 1.5f)
            lbh = 1.5f;
        // writing a text
        la->GetLocatorPos(i, lvrt.x, lvrt.y, lvrt.z);
        if (glm::dot(lvrt, storm::math::vz(view)) < d)
            continue;
        if (storm::math::lengthSquared(lvrt - storm::math::pos(view)) > viewDst)
            continue;
        lvrt.y += lbh;
        storm::math::projectPoints(mtx, &lvrt, &vrt, 1, w, h, sizeof(glm::vec3), sizeof(storm::math::ProjectedPoint));
        rs->Print(static_cast<int32_t>(vrt.x - gw), static_cast<int32_t>(vrt.y - fh), la->GetGroupName());
        const int32_t lw = rs->StringWidth((char *)la->LocatorName(i)) / 2;
        rs->Print(static_cast<int32_t>(vrt.x - lw), static_cast<int32_t>(vrt.y), (char *)la->LocatorName(i));
    }
    rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));
}

void Location::DrawLine(const glm::vec3 &s, uint32_t cs, const glm::vec3 &d, uint32_t cd, bool useZ) const
{
    SphVertex lineVertex[2];
    lineVertex[0].v = s;
    lineVertex[0].c = cs;
    lineVertex[1].v = d;
    lineVertex[1].c = cd;
    rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(glm::mat4()));
    // Remove textures
    rs->TextureSet(0, -1);
    rs->TextureSet(1, -1);
    // set Z
    uint32_t oldZState = 1;
    rs->GetRenderState(D3DRS_ZENABLE, &oldZState);
    rs->SetRenderState(D3DRS_ZENABLE, useZ);
    rs->DrawPrimitiveUP(D3DPT_LINELIST, D3DFVF_XYZ | D3DFVF_DIFFUSE, 1, lineVertex, sizeof(SphVertex),
                        "DbgLocationDrawLine");
    // restore
    rs->SetRenderState(D3DRS_ZENABLE, oldZState);
}

void Location::CreateSphere()
{
#define CalcKColor(ind)                                                                                                \
    {                                                                                                                  \
        kColor = glm::dot(light, storm::math::normalizeOrZero(glm::vec3(sphereVertex[t * 3 + ind].v.x,                  \
                    sphereVertex[t * 3 + ind].v.y, sphereVertex[t * 3 + ind].v.z)));                                  \
        if (kColor < 0.0f)                                                                                             \
            kColor = 0.0f;                                                                                             \
    }
#define CLerp(c, min) (uint32_t(c * (kColor * (1.0f - min) + min)))
#define Color                                                                                                          \
    ((CLerp(255.0f, 0.5f) << 24) | (CLerp(255.0f, 0.7f) << 16) | (CLerp(255.0f, 0.7f) << 8) |                          \
     (CLerp(255.0f, 0.7f) << 0));

    if (sphereVertex)
        return;

    const float myPI = 3.1415926535897932f;
    const int32_t a1 = 32;
    const int32_t a2 = (a1 / 2);

    sphereNumTrgs = a1 * a2 * 2;
    sphereVertex = new SphVertex[sphereNumTrgs * 6];

    const glm::vec3 light = storm::math::normalizeOrZero(glm::vec3(0.0f, 0.0f, 1.0f));
    float kColor;
    // Filling the vertices
    int32_t t = 0;
    for (int32_t i = 0; i < a2; i++)
    {
        const float r1 = sinf(myPI * i / static_cast<float>(a2));
        const float y1 = cosf(myPI * i / static_cast<float>(a2));
        const float r2 = sinf(myPI * (i + 1) / static_cast<float>(a2));
        const float y2 = cosf(myPI * (i + 1) / static_cast<float>(a2));
        for (int32_t j = 0; j < a1; j++)
        {
            const float x1 = sinf(2.0f * myPI * j / static_cast<float>(a1));
            const float z1 = cosf(2.0f * myPI * j / static_cast<float>(a1));
            const float x2 = sinf(2.0f * myPI * (j + 1) / static_cast<float>(a1));
            const float z2 = cosf(2.0f * myPI * (j + 1) / static_cast<float>(a1));
            // 0
            sphereVertex[t * 3 + 0].v.x = r1 * x1;
            sphereVertex[t * 3 + 0].v.y = y1;
            sphereVertex[t * 3 + 0].v.z = r1 * z1;
            CalcKColor(0);
            sphereVertex[t * 3 + 0].c = Color;
            // 1
            sphereVertex[t * 3 + 1].v.x = r2 * x1;
            sphereVertex[t * 3 + 1].v.y = y2;
            sphereVertex[t * 3 + 1].v.z = r2 * z1;
            CalcKColor(1);
            sphereVertex[t * 3 + 1].c = Color;
            // 2
            sphereVertex[t * 3 + 2].v.x = r1 * x2;
            sphereVertex[t * 3 + 2].v.y = y1;
            sphereVertex[t * 3 + 2].v.z = r1 * z2;
            CalcKColor(2);
            sphereVertex[t * 3 + 2].c = Color;
            sphereVertex[t * 3 + 3] = sphereVertex[t * 3 + 2];
            sphereVertex[t * 3 + 4] = sphereVertex[t * 3 + 1];
            // 5
            sphereVertex[t * 3 + 5].v.x = r2 * x2;
            sphereVertex[t * 3 + 5].v.y = y2;
            sphereVertex[t * 3 + 5].v.z = r2 * z2;
            CalcKColor(5);
            sphereVertex[t * 3 + 5].c = Color;
            // Added 2 triangles
            t += 2;
        }
    }
    Assert(sphereNumTrgs == t);
}

bool Location::IsExDebugView()
{
    return core.Controls->GetDebugAsyncKeyState('O') < 0;
}

bool Location::IsDebugView()
{
    return core.Controls->GetDebugAsyncKeyState('G') < 0 || core.Controls->GetDebugAsyncKeyState('O') < 0;
}

// Write text
void Location::Print(const glm::vec3 &pos3D, float rad, int32_t line, float alpha, uint32_t color, float scale,
                     const char *format, ...) const
{
    static char buf[256];
    // print to the buffer
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof(buf) - 1, format, args);
    va_end(args);
    buf[sizeof(buf) - 1] = 0;
    PrintText(FONT_DEFAULT, pos3D, rad, line, alpha, color, scale, buf);
}

void Location::PrintText(int32_t font, const glm::vec3 &pos3D, float rad, int32_t line, float alpha, uint32_t color,
                         float scale, const char *text) const
{
    scale *= 2.0f;
    // Find a position of a point on the screen
    static glm::mat4 mtx, view, prj;
    static D3DVIEWPORT9 vp;
    storm::math::ProjectedPoint vrt;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(prj));
    mtx = prj * view;
    storm::math::invertRigid(view);
    float dist = storm::math::lengthSquared(pos3D - storm::math::pos(view));
    if (dist >= rad * rad)
        return;
    const float d = glm::dot(storm::math::vz(view), storm::math::pos(view));
    if (glm::dot(pos3D, storm::math::vz(view)) < d)
        return;
    rs->GetViewport(&vp);
    storm::math::projectPoints(mtx, (glm::vec3 *)&pos3D, &vrt, 1, vp.Width * 0.5f, vp.Height * 0.5f, sizeof(glm::vec3), sizeof(storm::math::ProjectedPoint));
    // Find a position
    const float fh = rs->CharHeight(font) * 0.8f;
    vrt.y -= (line + 0.5f) * fh * scale;
    // Transparency
    const float kDist = 0.75f;
    if (alpha < 0.0f)
        alpha = 0.0f;
    if (alpha > 1.0f)
        alpha = 1.0f;
    if (dist > kDist * kDist * rad * rad)
    {
        dist = 1.0f - (sqrtf(dist) - kDist * rad) / (rad - kDist * rad);
        alpha *= dist;
    }
    if (alpha <= 0.0f)
        return;
    color = (static_cast<uint32_t>(alpha * 255.0f) << 24) | (color & 0xffffff);
    // print the text
    rs->ExtPrint(font, color, 0x00000000, PR_ALIGN_CENTER, false, scale, 0, 0, static_cast<int32_t>(vrt.x),
                 static_cast<int32_t>(vrt.y), text);
}

// Add a damage message
void Location::AddTextMessage(const glm::vec3 &pos3D, const std::string &text, uint32_t color)
{
    curMessage++;
    if (curMessage >= sizeof(message) / sizeof(DmgMessage))
        curMessage = 0;
    message[curMessage].p = pos3D;
    message[curMessage].alpha = 1.0f;
    message[curMessage].text = text;
    message[curMessage].c = color;
}

void Location::AddDamageMessage(const glm::vec3 &pos3D, float hit, float curhp, float maxhp)
{
    curMessage++;
    if (curMessage >= sizeof(message) / sizeof(DmgMessage))
        curMessage = 0;
    message[curMessage].p = pos3D;
    message[curMessage].text.clear();
    message[curMessage].alpha = 1.0f;
    message[curMessage].hit = hit;
    message[curMessage].hp = curhp;
    float k = 0.0f;
    if (maxhp > 0.0f)
        k = curhp / maxhp;
    if (k < 0.0f)
        k = 0.0f;
    if (k > 1.0f)
        k = 1.0f;
    const float r1 = 0.2f, g1 = 1.0f, b1 = 0.2f;
    const float r2 = 1.0f, g2 = 0.2f, b2 = 0.2f;
    const float r = r2 + (r1 - r2) * k;
    const float g = g2 + (g1 - g2) * k;
    const float b = b2 + (b1 - b2) * k;
    message[curMessage].c =
        (static_cast<int32_t>(r * 255.0f) << 16) | (static_cast<int32_t>(g * 255.0f) << 8) | static_cast<int32_t>(b * 255.0f);
}

void Location::SubmitOverheadBars(const Character &chr, float alpha)
{
    if (overheadHud.Submit(chr, alpha))
        return;
    float hp = 0.5f;
    float energy = 0.5f;
    if (VDATA *retVal = core.Event("NpcEvtHP", "i", chr.GetId()); retVal && !retVal->Get(hp))
        hp = 0.5f;
    if (VDATA *retVal = core.Event("NpcEvtEny", "i", chr.GetId()); retVal && !retVal->Get(energy))
        energy = 0.5f;
    glm::vec3 pos;
    chr.GetPosition(pos);
    DrawEnemyBars(pos + glm::vec3(0.0f, 2.0f, 0.0f), hp, energy, alpha);
}

// Draw bars above the enemy in this frame
void Location::DrawEnemyBars(const glm::vec3 &pos, float hp, float energy, float alpha)
{
    if (enemyBarsCount >= sizeof(enemyBar) / sizeof(enemyBar[0]))
    {
        return;
    }
    if (alpha < 1.0f / 255.0f)
    {
        return;
    }
    if (alpha > 1.0f)
        alpha = 1.0f;
    enemyBar[enemyBarsCount].p = pos;
    enemyBar[enemyBarsCount].alpha = alpha * 255.0f;
    enemyBar[enemyBarsCount].hp = hp;
    enemyBar[enemyBarsCount].energy = energy;
    enemyBarsCount++;
}

void Location::TestLocatorsInPatch(MESSAGE &message)
{
    char buf[4096];
    const std::string &bufStr = message.String();
    strcpy_s(buf, bufStr.c_str());
    LocatorArray *la = FindLocatorsGroup(buf);
    if (!la)
    {
        sprintf_s(buf + 2048, sizeof(buf) - 2048, "Warning: Locators group '%s' not found.", buf);
        buf[sizeof(buf) - 1] = 0;
        core.Event("LocatorsEventTrace", "lsss", 0, buf + 2048, buf, "");
        return;
    }
    const int32_t num = la->Num();
    if (num <= 0)
    {
        sprintf_s(buf, sizeof(buf), "Warning: Locators group '%s' not contain locators.", la->GetGroupName());
        buf[sizeof(buf) - 1] = 0;
        core.Event("LocatorsEventTrace", "lsss", 0, buf, la->GetGroupName(), "");
        return;
    }
    glm::vec3 pos;
    for (int32_t i = 0; i < num; i++)
    {
        la->GetLocatorPos(i, pos.x, pos.y, pos.z);
        float y = 0.0f;
        if (ptc.FindNode(pos, y) < 0)
        {
            sprintf_s(buf, sizeof(buf), "Error: Locator '%s':'%s' not in patch.", la->GetGroupName(),
                      la->LocatorName(i));
            buf[sizeof(buf) - 1] = 0;
            core.Event("LocatorsEventTrace", "lsss", 1, buf, la->GetGroupName(), la->LocatorName(i));
        }
        else
        {
            const float ldist = pos.y - y;
            if (fabsf(ldist) > 0.2f)
            {
                sprintf_s(buf, sizeof(buf), "Warning: Locator '%s':'%s' very far from patch: %fm", la->GetGroupName(),
                          la->LocatorName(i), ldist);
                buf[sizeof(buf) - 1] = 0;
                core.Event("LocatorsEventTrace", "lsss", 0, buf, la->GetGroupName(), la->LocatorName(i));
            }
        }
    }
}

// Drawing bars over characters
void Location::DrawEnemyBars()
{
    const float maxViewDist = 12.0f;
    const float alphaThresholdRelativeDist = 0.8f;
    // Current scene parameters
    static glm::mat4 mtx, view, prj;
    static D3DVIEWPORT9 vp;
    struct SortElement
    {
        storm::math::ProjectedPoint vrt;
        uint32_t color;
        float hp;
        float energy;
    } sort[sizeof(enemyBar) / sizeof(enemyBar[0])];
    SortElement *selements[sizeof(enemyBar) / sizeof(enemyBar[0])];
    int32_t sortCount = 0;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(prj));
    mtx = prj * view;
    storm::math::invertRigid(view);
    rs->GetViewport(&vp);
    // Looping through all entries
    for (int32_t i = 0; i < enemyBarsCount; i++)
    {
        // Find a position of a point on the screen
        glm::vec3 &pos3D = enemyBar[i].p;
        const float dist = storm::math::lengthSquared(pos3D - storm::math::pos(view));
        if (dist >= maxViewDist * maxViewDist)
            continue;
        const float d = glm::dot(storm::math::vz(view), storm::math::pos(view));
        if (glm::dot(pos3D, storm::math::vz(view)) < d)
            continue;
        storm::math::ProjectedPoint vrt;
        storm::math::projectPoints(mtx, static_cast<glm::vec3 *>(&pos3D), &vrt, 1, vp.Width * 0.5f, vp.Height * 0.5f, sizeof(glm::vec3), sizeof(storm::math::ProjectedPoint));
        // Calculating transparency
        float k = sqrtf(dist) / maxViewDist;
        if (k > alphaThresholdRelativeDist)
        {
            k = 1.0f - (k - alphaThresholdRelativeDist) / (1.0f - alphaThresholdRelativeDist);
        }
        else
        {
            k = 1.0f;
        }
        uint32_t color = static_cast<int32_t>(k * enemyBar[i].alpha);
        if (!color)
            continue;
        color = (color << 24) | 0x007f7f7f;
        // Add to the rendering list
        sort[sortCount].vrt = vrt;
        sort[sortCount].color = color;
        sort[sortCount].hp = enemyBar[i].hp;
        sort[sortCount].energy = enemyBar[i].energy;
        selements[sortCount] = &sort[sortCount];
        sortCount++;
    }
    // Sort by distance
    for (int32_t i = 0; i < sortCount - 1; i++)
    {
        for (int32_t j = i + 1; j < sortCount; j++)
        {
            if (selements[i]->vrt.z < selements[j]->vrt.z)
            {
                SortElement *tmp = selements[i];
                selements[i] = selements[j];
                selements[j] = tmp;
            }
        }
    }
    for (int32_t i = 0; i < sortCount; i++)
    {
        storm::math::ProjectedPoint &vrt = selements[i]->vrt;
        uint32_t &color = selements[i]->color;
        static BarVertex bar[18];
        float width = (256.0f * vrt.rhw) * 0.5f;
        float height = (64.0f * vrt.rhw) * 0.5f;
        if (width > vp.Width * 0.1f)
        {
            const float k = vp.Width * 0.1f / width;
            width *= k;
            height *= k;
        }
        // Background
        bar[0].p.x = vrt.x - width;
        bar[0].p.y = vrt.y - height;
        bar[0].u = 0.0f;
        bar[0].v = 0.0f;
        bar[1].p.x = vrt.x + width;
        bar[1].p.y = vrt.y - height;
        bar[1].u = 1.0f;
        bar[1].v = 0.0f;
        bar[2].p.x = vrt.x - width;
        bar[2].p.y = vrt.y + height;
        bar[2].u = 0.0f;
        bar[2].v = 0.5f;
        bar[3] = bar[2];
        bar[4] = bar[1];
        bar[5].p.x = vrt.x + width;
        bar[5].p.y = vrt.y + height;
        bar[5].u = 1.0f;
        bar[5].v = 0.5f;
        // A life
        bar[6].p.x = vrt.x - width;
        bar[6].p.y = vrt.y - height;
        bar[6].u = 0.0f;
        bar[6].v = 0.5f;
        bar[7].p.x = vrt.x + width;
        bar[7].p.y = vrt.y - height;
        bar[7].u = 1.0f;
        bar[7].v = 0.5f;
        bar[8].p.x = vrt.x - width;
        bar[8].p.y = vrt.y;
        bar[8].u = 0.0f;
        bar[8].v = 0.75f;
        bar[9] = bar[8];
        bar[10] = bar[7];
        bar[11].p.x = vrt.x + width;
        bar[11].p.y = vrt.y;
        bar[11].u = 1.0f;
        bar[11].v = 0.75f;
        // Energy
        bar[12].p.x = vrt.x - width;
        bar[12].p.y = vrt.y;
        bar[12].u = 0.0f;
        bar[12].v = 0.75f;
        bar[13].p.x = vrt.x + width;
        bar[13].p.y = vrt.y;
        bar[13].u = 1.0f;
        bar[13].v = 0.75f;
        bar[14].p.x = vrt.x - width;
        bar[14].p.y = vrt.y + height;
        bar[14].u = 0.0f;
        bar[14].v = 1.0f;
        bar[15] = bar[14];
        bar[16] = bar[13];
        bar[17].p.x = vrt.x + width;
        bar[17].p.y = vrt.y + height;
        bar[17].u = 1.0f;
        bar[17].v = 1.0f;
        // Common fields
        for (int32_t n = 0; n < sizeof(bar) / sizeof(bar[0]); n++)
        {
            bar[n].p.z = vrt.z;
            bar[n].rhw = vrt.rhw;
            bar[n].c = color;
        }
        // Adjusting the bars
        CorrectBar(selements[i]->hp, 0.03f, 0.97f, bar + 6);
        CorrectBar(selements[i]->energy, 0.03f, 0.97f, bar + 12);
        rs->TextureSet(0, enemyBarsTexture);
        rs->DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, 6, bar, sizeof(bar[0]),
                            "LocationModelBlend");
    }
}

void Location::CorrectBar(float v, float start, float end, BarVertex *vrt)
{
    end = start + (end - start) * v;
    const float dx = vrt[1].p.x - vrt[0].p.x;
    const float du = vrt[1].u - vrt[0].u;
    const float startX = vrt[0].p.x + dx * start;
    const float startU = vrt[0].u + du * start;
    const float endX = vrt[0].p.x + dx * end;
    const float endU = vrt[0].u + du * end;
    vrt[0].p.x = startX;
    vrt[0].u = startU;
    vrt[1].p.x = endX;
    vrt[1].u = endU;
    vrt[2].p.x = startX;
    vrt[2].u = startU;
    vrt[3].p.x = startX;
    vrt[3].u = startU;
    vrt[4].p.x = endX;
    vrt[4].u = endU;
    vrt[5].p.x = endX;
    vrt[5].u = endU;
}

bool Location::IsSwimming() const
{
    return bSwimming;
}

void Location::LoadCaustic() const
{
    bCausticEnable = false;

    ATTRIBUTES *pC = AttributesPointer->GetAttributeClass("Caustic");
    if (!pC)
        return;

    fCausticDelta = 0.0f;
    fCausticFrame = 0.0f;

    fCausticScale = pC->GetAttributeAsFloat("scale");
    fFogDensity = pC->GetAttributeAsFloat("fogdensity");
    fCausticDistance = pC->GetAttributeAsFloat("distance");
    v4CausticColor = storm::math::colorFromARGB(pC->GetAttributeAsDword("color"));
    fCausticSpeed = pC->GetAttributeAsFloat("speed");

    char tex[256];
    for (int32_t i = 0; i < 32; i++)
    {
        sprintf_s(tex, "weather\\caustic\\caustic%.2d.tga", i);
        iCausticTex[i] = rs->TextureCreate(tex);
    }
}
