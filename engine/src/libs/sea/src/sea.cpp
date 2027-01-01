#include "loading_transaction.hpp"
#include "sea.h"
#include "default_sea.hpp"
#include "ocean_height_field.hpp"
#include "ocean_shore.hpp"
#include "scene_shore.hpp"
#include "sea_lid.hpp"
#include "sea_surface_gpu.hpp"
#include "storm/render/sea_surface_check.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <execution>
#include <thread>

#include "core.h"
#include "environment_view.hpp"
#include "math_inlines.h"
#include "sea_script_protocol.hpp"
#include "shared/sea_ai/script_defines.h"
#include "storm/render/d3d_interop.hpp"
#include "storm/render/perf_stats.hpp"
#include "storm/scene_data/scene_data.hpp"
#include "v_file_service.h"

#include <fmt/format.h>
#include <numbers>
#include <spdlog/spdlog.h>

CREATE_CLASS(SEA)

// The sea's vertex constant registers (vs_port_sea2.sc); the others are sea_surface_gpu.hpp's.
constexpr uint32_t kVsFog = 0; // x the fog's exp2 factor per clip-space depth, yz the whitecaps' fade (metres)

SEA *SEA::pSea = nullptr;

SEA::SEA()
{
    aBlocks.reserve(128);
    aSeaTrash.reserve(512);
    aTrashRects.reserve(512);
    aSeaLights.reserve(512);
    aLightsRects.reserve(512);

    dwMaxDim = 65536 * 2;
    dwMinDim = 128;

    fMaxSeaHeight = 20.0f;
    fMaxSeaDistance = 1600.0f;
    fGridStep = 0.06f;
    fLodScale = 0.4f;

    iFoamTexture = -1;

    iSeaLightTexture = -1;
    fLastLightTime = 0.0f;

    fLastTrashTime = 0.0f;
    iSeaTrashTexture = -1;
    bUnderSea = false;
    bUnderSeaStarted = false;
    bUnderSeaEnable = false;
    bStarted = false;

    fFogSeaDensity = 0.0f;
    fFogStartDistance = 0.0f;
    vFogColor = glm::vec3(0.0f);
    bFogEnable = false;

    iVSeaBuffer = -1;
    iISeaBuffer = -1;

    bTempFullMode = false;

    pSea = this;

    bStop = false;

    vWorldOffset = glm::vec3(0.f);

}

SEA::~SEA()
{
    if (dwFramesCut)
        spdlog::warn("sea: in {} frames the farthest blocks did not fit the vertex buffer, at most {} blocks at once",
                     dwFramesCut, dwMostBlocksCut);
    ReleaseTargets();
    rs->TextureRelease(fieldTexture_);
    for (int32_t &texture : slopeTextures_)
        rs->TextureRelease(texture);
    rs->TextureRelease(checkTexture_);
    rs->TextureRelease(shoreTexture_);

    rs->TextureRelease(iSeaTrashTexture);
    rs->TextureRelease(iSeaLightTexture);

    if (iVSeaBuffer >= 0)
        rs->ReleaseVertexBuffer(iVSeaBuffer);
    iVSeaBuffer = -1;
    if (iISeaBuffer >= 0)
        rs->ReleaseIndexBuffer(iISeaBuffer);
    iISeaBuffer = -1;

    if (iFoamTexture >= 0)
        rs->TextureRelease(iFoamTexture);
    iFoamTexture = -1;
    if (foamPattern_ >= 0)
        rs->TextureRelease(foamPattern_);
    foamPattern_ = -1;
    if (foamLace_ >= 0)
        rs->TextureRelease(foamLace_);
    foamLace_ = -1;
    if (causticsPattern_ >= 0)
        rs->TextureRelease(causticsPattern_);
    causticsPattern_ = -1;
    for (int32_t *texture : {&shipFoamAtlas_, &shipFoamBreakup_})
    {
        if (*texture >= 0)
            rs->TextureRelease(*texture);
        *texture = -1;
    }
    shipFoam_.Clear();

    delete[] pIndices;
    pIndices = nullptr;
    delete[] pVSea;
    pVSea = nullptr;
}

void SEA::SFLB_CreateBuffers()
{
    iVSeaBuffer = rs->CreateVertexBuffer(0, NUM_VERTEXS * sizeof(SeaVertex), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC);
    iISeaBuffer = rs->CreateIndexBuffer(NUM_INDICES * 3 * sizeof(uint16_t), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC);

    pIndices = new uint32_t[NUM_VERTEXS * 3];
    pVSea = new SeaVertex[NUM_VERTEXS];
}

void SEA::CreateVertexDeclaration()
{
    if (vertexDecl_)
        return;

    const D3DVERTEXELEMENT9 VertexElements[] = {
        {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 12, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0},
        {0, 24, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        D3DDECL_END()};

    vertexDecl_ = rs->CreateVertexDeclaration(VertexElements);
}

bool SEA::Init()
{
    rs = static_cast<VRenderer *>(core.GetService("renderer"));
    CreateVertexDeclaration();
    settings_ = LoadSettings();
    const auto cascade = [](const storm::scene_data::FftCascadeSettings &c) {
        return storm::sea::ocean::FftCascade{c.size, c.speed, c.intensity, c.spatial_scale, c.choppiness};
    };
    keys_.fft = storm::sea::ocean::FftSea{{cascade(settings_.macro), cascade(settings_.main), cascade(settings_.micro)},
                                          settings_.wind_speed,
                                          settings_.main_warp_strength,
                                          settings_.main_warp_world_size,
                                          std::nullopt,
                                          settings_.script_wave_heights,
                                          std::nullopt};
    if (const auto &storm = settings_.script_storm_whitecaps)
        keys_.fft.script_storm_whitecaps =
            storm::sea::ocean::StormWhitecaps{storm->from_height, storm->to_height, storm->threshold, storm->strength};
    if (const auto &caps = settings_.whitecaps)
        keys_.fft.whitecaps = storm::sea::ocean::Whitecaps{caps->threshold, caps->softness,   caps->strength, caps->source,
                                                           caps->generation, caps->decay, caps->cutoff};
    // The whitecaps and the surf foam's front draw the foam pattern's red channel; the surf's lace and the ships'
    // crest foam the lace's; the caustics their pattern's.
    foamPattern_ = PatternTexture("weather\\sea\\foam_pattern.dds", storm::sea::SeaPattern::Foam);
    foamLace_ = PatternTexture("weather\\sea\\foam_pattern2.dds", storm::sea::SeaPattern::Lace);
    if (settings_.caustics)
        causticsPattern_ = PatternTexture("weather\\sea\\Water_Caustics.dds", storm::sea::SeaPattern::Caustics);
    if (settings_.ship_foam_patches)
    {
        // the patches' shapes and the noise that breaks them up: the game's own (no stand-in: without them the
        // patches are not drawn, said once here)
        for (auto [texture, name] : {std::pair{&shipFoamAtlas_, "weather\\sea\\ship_foam_outer_eddies_8x8.dds"},
                                     std::pair{&shipFoamBreakup_, "weather\\sea\\ship_foam_breakup_tile.dds"}})
            if (!rs->TextureFilePath(name) || (*texture = rs->TextureCreate(name)) < 0)
                spdlog::error("sea: the ships' foam patches need the game's {}, which cannot be loaded: no patches",
                              name);
    }

    iFoamTexture = rs->TextureCreate("weather\\sea\\pena\\pena.tga");

    SFLB_CreateBuffers();

    CreateTargets();

    iSeaTrashTexture = rs->TextureCreate("seatrash.tga");
    iSeaLightTexture = rs->TextureCreate("sealight.tga");

    EditMode_Update();

    return true;
}

// The sea's settings: a game's own (Resource/INI/FFTSettings.json) or, for a game without them, the engine's
// (data/default_sea.json), read by the same parser.
storm::scene_data::FftSeaSettings SEA::LoadSettings()
{
    constexpr const char *kFile = "resource\\ini\\FFTSettings.json";
    std::string text;
    std::string_view json = storm::sea::kDefaultSeaSettings, source = "the engine's default sea settings";
    if (fio->_FileOrDirectoryExists(kFile))
    {
        char *data = nullptr;
        uint32_t size = 0;
        if (!fio->LoadFile(kFile, &data, &size))
            throw std::runtime_error(fmt::format("sea: {} could not be read", kFile));
        const std::unique_ptr<char[]> owned(data);
        text.assign(data, size);
        json = text;
        source = kFile;
    }
    storm::scene_data::Report report;
    const storm::scene_data::FftSeaSettings settings = storm::scene_data::ParseFftSeaSettings(json, report);
    if (!report.ok())
        throw std::runtime_error(fmt::format("sea: {}: {}", source, report.errors.front()));
    if (!report.unknown_keys.empty())
        spdlog::info("sea: {}: {} keys not used, the first {}", source, report.unknown_keys.size(),
                     report.unknown_keys.front());
    spdlog::info("sea: the waves come from {} (cascades of {}, {}, {} settings units{})", source, settings.macro.size,
                 settings.main.size, settings.micro.size,
                 settings.script_wave_heights ? ", heights of the scripts' Sea2 waves" : "");
    return settings;
}

// The game's pattern texture `name`, or the pattern made here when the game has none (logged).
int32_t SEA::PatternTexture(const char *name, storm::sea::SeaPattern kind)
{
    if (rs->TextureFilePath(name))
        return rs->TextureCreate(name);
    constexpr int kSize = 256;
    const std::vector<std::vector<uint8_t>> levels = storm::sea::MakeSeaPattern(kind, kSize);
    const int32_t texture = rs->TextureCreate(kSize, kSize, static_cast<int>(levels.size()), 0, D3DFMT_A8R8G8B8,
                                              D3DPOOL_MANAGED);
    if (texture < 0)
        throw std::runtime_error(fmt::format("sea: cannot create the pattern in place of {}", name));
    for (size_t level = 0; level < levels.size(); level++)
    {
        D3DLOCKED_RECT locked{};
        if (!rs->TextureLock(texture, static_cast<uint32_t>(level), locked, 0))
            throw std::runtime_error(fmt::format("sea: cannot fill the pattern in place of {}", name));
        const int side = kSize >> level;
        for (int y = 0; y < side; y++)
        {
            auto *row = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch);
            for (int x = 0; x < side; x++)
            {
                const uint32_t v = levels[level][static_cast<size_t>(y) * side + x];
                row[x] = 0xff000000u | v << 16 | v << 8 | v;
            }
        }
        rs->TextureUnlock(texture, static_cast<uint32_t>(level));
    }
    spdlog::info("sea: the game has no {}: a pattern of {} x {} is made in its place", name, kSize, kSize);
    return texture;
}

bool SEA::EditMode_Update()
{
    keys_.script = {8.0f, 1.0f, 200.0f, 0.3f};

    fGridStep = 0.07f;
    fLodScale = 0.5f;

    Realize(0);

    return true;
}

void SEA::AddWaveSource(const storm::render::EffectsWaveSource &source)
{
    waveSources_.push_back(source);
}

// A game's FFT ship wake: this frame's hulls as emitters around the player's ship (the focus without one), the
// nearest to it first, and the hour's fresh foam.
void SEA::ShipWake(storm::render::EffectsSeaFrame &frame)
{
    if (!settings_.ship_wake)
        return;
    const storm::scene_data::FftShipWake &wake = *settings_.ship_wake;
    shipWakeHulls_.clear();
    const storm::sea::ShipWakeHull *player = nullptr;
    size_t playerIndex = SIZE_MAX;
    for (const auto &s : waveSources_)
    {
        const float middle = 0.5f * (s.stem + s.stern);
        if (s.player)
            playerIndex = shipWakeHulls_.size();
        shipWakeHulls_.push_back({{s.position.x + s.forward[0] * middle, s.position.z + s.forward[1] * middle},
                                  {s.forward[0], s.forward[1]},
                                  s.stem - s.stern,
                                  2.0f * s.half_width,
                                  s.speed,
                                  {}});
        std::copy(s.station_half.begin(), s.station_half.end(), shipWakeHulls_.back().half_beam.begin());
    }
    if (playerIndex != SIZE_MAX)
        player = &shipWakeHulls_[playerIndex];
    const auto square = storm::sea::ShipWakeSquareOf(wake, player, {frame.focus.x, frame.focus.z});
    constexpr size_t kLimit = storm::render::EffectsShipWake::kMaxEmitters;
    const size_t meeting = storm::sea::ShipWakeEmitters(wake, shipWakeHulls_, square, kLimit, shipWakeEmitters_);
    if (meeting > kLimit && !shipWakeOverflowLogged_)
    {
        shipWakeOverflowLogged_ = true;
        spdlog::error("sea: {} ships make waves in the ship wake's square, it holds {}: the farthest have none (logged "
                      "once)",
                      meeting, kLimit);
    }
    const storm::scene_data::FftSeaAppearance look =
        storm::scene_data::BlendFftAppearance(settings_.appearance, storm::render::ScenePeriods());
    storm::render::EffectsShipWake out;
    out.centre = square.centre;
    out.size = square.size;
    out.wave_height = wake.wave_height;
    out.foam_strength = wake.foam_strength;
    out.crest_threshold = wake.crest_threshold;
    out.bow_foam = {std::max(wake.bow_foam_strength, 0.0f), std::max(wake.bow_foam_width, 0.001f),
                    std::max(wake.bow_foam_decay, 0.0f), std::max(wake.keel_foam_strength, 0.0f)};
    out.stern_foam = {std::max(wake.stern_foam_strength, 0.0f), std::max(wake.stern_foam_width, 0.001f),
                      std::max(wake.stern_foam_decay, 0.0f), 0.0f};
    for (int i = 0; i < 3; ++i)
        out.fresh_color[i] = look.ship_foam_fresh_color[i] * look.ship_foam_brightness;
    out.opacity = std::max(look.ship_foam_opacity, 0.0f);
    out.pattern_size = std::max(wake.object_foam_texture_scale, 0.001f);
    out.contact_radius = std::max(wake.foam_radius, 0.001f);
    out.emitters = shipWakeEmitters_;
    if (const auto &patches = settings_.ship_foam_patches)
    {
        shipFoamHulls_.clear();
        for (size_t i = 0; i < shipWakeHulls_.size(); ++i)
        {
            const storm::sea::ShipWakeHull &h = shipWakeHulls_[i];
            shipFoamHulls_.push_back({waveSources_[i].identity, h.middle, h.forward, h.length, h.beam, h.speed,
                                      h.half_beam, waveSources_[i].player});
        }
        const glm::dvec3 camera{frame.camera};
        shipFoam_.Update(*patches, shipFoamHulls_, camera, frame.dt);
        shipFoam_.Patches(*patches, square.centre, camera, shipFoamDrawn_);
        if (shipFoamAtlas_ >= 0 && shipFoamBreakup_ >= 0)
            out.foam = storm::render::EffectsShipFoam{
                shipFoamDrawn_,
                storm::render::BgfxTextureOf(rs->GetTextureFromID(shipFoamAtlas_), nullptr, nullptr),
                storm::render::BgfxTextureOf(rs->GetTextureFromID(shipFoamBreakup_), nullptr, nullptr),
                patches->breakup,
                patches->strength,
                {camera.x, camera.z},
                patches->detail_world_size,
                patches->detail_near_distance,
                patches->detail_far_distance,
                glm::vec3{look.ship_foam_old_color[0], look.ship_foam_old_color[1], look.ship_foam_old_color[2]} *
                    look.ship_foam_brightness,
                std::max(patches->subsurface, 0.0f)};
    }
    // No ship near and no foam left behind: nothing to draw.
    if (!out.emitters.empty() || (out.foam && !out.foam->patches.empty()))
        frame.ship_wake = out;
}


// The field WaveXZ below reads, for the coast foam's vertex shader (vs_port_coastfoam.sc): keep the two together.
bool SEA::HeightField(SeaHeightField &field)
{
    if (!driver_.Ready())
        return false;
    // A reader before the sea's own draw: the texture has to be this field's, in this field's layout.
    if (uploadPending_)
        UploadField();
    const storm::sea::ocean::Field &current = driver_.Current();
    storm::sea::ocean::DescribeField(current, field);
    field.texture = fieldTexture_;
    field.camera = vCamPos;
    field.reach = fMaxSeaDistance;
    if (MainSampled())
        sea_gpu::main_sampling_registers(0.0, 0.0, field.size,
                                         current.Layout()[storm::sea::ocean::kFftMainCascade].patch,
                                         keys_.fft.main_warp_strength, keys_.fft.main_warp_cell,
                                         field.main_sampling[0], field.main_sampling[1]);
    return true;
}

float SEA::WaveXZ(float x, float z, glm::vec3 *pNormal)
{
    if (pNormal)
        *pNormal = glm::vec3(0.0f, 1.0f, 0.0f);
    if (!driver_.Ready())
        return 0.0f;
    const storm::sea::ocean::Field &field = driver_.Current();
    if (Sqr(x - vCamPos.x) + Sqr(z - vCamPos.z) > fMaxSeaDistance * fMaxSeaDistance)
        return field.MeanLevel();
    return field.Height(x, z, field.Layout().size(), pNormal);
}

// The direction the waves travel (storm::sea::ocean::SeaInput::wind_direction: (cos, sin) in world x, z): downwind. The game's wind
// of angle a blows towards (sin a, cos a): its flags stream and its rain drifts that way (rigging flag.cpp,
// weather rain.cpp); so the waves' angle is pi / 2 - a.
// The weather's wind speed (m/s): what lets the FFT settings' waves stand (ocean_spectrum.hpp FftCascadeStrength).
float SEA::WindSpeed() const
{
    const entid_t weather = core.GetEntityId("weather");
    Entity *entity = weather ? core.GetEntityPointer(weather) : nullptr;
    ATTRIBUTES *root = entity ? entity->AttributesPointer : nullptr;
    ATTRIBUTES *speed = root ? root->FindAClass(root, "Wind.Speed") : nullptr;
    return speed ? speed->GetAttributeAsFloat() : keys_.wind_speed;
}

const storm::scene_data::FftShallowWater *SEA::Shallows() const
{
    const storm::sea::SceneShore &place = storm::sea::CurrentSceneShore();
    return settings_.water.shallow && place.location && place.surf ? &*settings_.water.shallow : nullptr;
}

float SEA::WindDirection() const
{
    const entid_t weather = core.GetEntityId("weather");
    Entity *entity = weather ? core.GetEntityPointer(weather) : nullptr;
    ATTRIBUTES *root = entity ? entity->AttributesPointer : nullptr;
    ATTRIBUTES *angle = root ? root->FindAClass(root, "Wind.Angle") : nullptr;
    if (!angle)
        return keys_.wind_direction;
    return std::numbers::pi_v<float> / 2.0f - angle->GetAttributeAsFloat();
}

// The next frame's field, after this frame's draw: the one the worker started Driver::kLatency frames before, at that
// frame's sea clock (waiting for it only when it has not finished; ocean_driver.hpp). The next frame's ships, cameras
// and draw all read it.
void SEA::AdvanceField(float dt)
{
    if (bStop)
        return;
    // A turn of the wind smaller than this keeps the spectrum: each change eases the whole sea over seconds.
    constexpr float kWindTurn = 0.1f;
    const float wind = WindDirection();
    if (std::abs(std::remainder(wind - keys_.wind_direction, 2.0f * std::numbers::pi_v<float>)) > kWindTurn)
        keys_.wind_direction = wind;
    // A change of the wind's speed smaller than this keeps the spectrum (m/s).
    constexpr float kWindStep = 0.5f;
    const float speed = WindSpeed();
    if (std::abs(speed - keys_.wind_speed) >= kWindStep)
        keys_.wind_speed = speed;
    keys_.in_location = storm::sea::CurrentSceneShore().Sheltered();
    UpdateShore();
    const storm::render::EffectsSea preset = storm::render::CurrentEffectsSea();
    if (keys_.fft.script_wave_heights && keys_.script.amp1 > 0.0f && keys_.script.scale1 <= 0.0f && !scaleMissing_)
    {
        spdlog::error("sea: the scripts' first wave (Sea.Sea2.Amp1 {}) has no scale (Sea.Sea2.Scale1): its long waves "
                      "keep the wind's length",
                      keys_.script.amp1);
        scaleMissing_ = true;
    }
    if (driver_.Frame(preset.cascades, preset.size, keys_, dt, storm::loading::active || !bStarted))
        uploadPending_ = true;
    const storm::sea::ocean::Field &field = driver_.Current();
    fMaxSeaHeight = 2.0f * std::max(std::abs(field.Lowest()), std::abs(field.Highest())) + 1.0f;
    fSeaAcross = field.Across();
}

void SEA::UpdateShore()
{
    const storm::sea::SceneShore &scene = storm::sea::CurrentSceneShore();
    if (scene.revision == shoreRevision_ && shoreTexture_ >= 0)
        return;
    shoreRevision_ = scene.revision;
    shore_.reset();
    shoreFoam_.reset();
    const bool calms = settings_.shore_full_depth > 0.0f || settings_.island_waves;
    const bool surf = calms && scene.surf, land = calms && scene.land && settings_.island_waves;
    // The sea floor colours the water (its shallow colour).
    const bool floor = scene.floor != nullptr;
    // The swash runs up the shore's ground.
    const bool ground = settings_.shore_swash && scene.ground;
    if (surf || land || floor || ground)
    {
        const auto start = std::chrono::steady_clock::now();
        shore_ = std::make_shared<const storm::sea::ocean::Shore>(
            surf ? scene.surf.get() : nullptr, land ? scene.land.get() : nullptr, floor ? scene.floor.get() : nullptr,
            settings_.shore_full_depth, settings_.island_waves, ground ? scene.ground.get() : nullptr);
        spdlog::info("sea: shore built in {:.1f} ms (surf {}, land {}, floor {}, ground {})",
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                     shore_->HasSurf(), shore_->HasLand(), shore_->HasFloor(),
                     shore_->HasGround() ? fmt::format("{:.0f} m", shore_->Ground().side) : std::string("none"));
        if (shore_->HasSurf())
        {
            std::vector<std::string> unknown;
            shoreFoam_ = storm::scene_data::PlaceShoreFoam(settings_, scene.surf->profile, unknown);
            for (const std::string &name : unknown)
                spdlog::error("sea: the surf map's shoreFoam key '{}' is no surf foam setting: left out", name);
        }
    }
    driver_.SetShore(shore_);
    TEXTURE_RELEASE(rs, shoreTexture_);
    const int width = shore_ ? storm::sea::ocean::Shore::kGrid : 1, rows = shore_ ? shore_->Rows() : 1;
    shoreTexture_ = rs->TextureCreate(width, rows, 1, 0, D3DFMT_A32B32G32R32F, D3DPOOL_MANAGED);
    D3DLOCKED_RECT locked{};
    if (shoreTexture_ < 0 || !rs->TextureLock(shoreTexture_, 0, locked, D3DLOCK_DISCARD))
        throw std::runtime_error("SEA: cannot create the shore's texture");
    const size_t row = static_cast<size_t>(width) * 4 * sizeof(float);
    for (int y = 0; y < rows; y++)
        if (shore_)
            memcpy(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
                   shore_->Texels().data() + static_cast<size_t>(y) * width * 4, row);
        else
            memset(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch, 0, row);
    rs->TextureUnlock(shoreTexture_, 0);
}

// The field drawn this frame to its textures, as the worker packed them in half floats: the samples (the vertex
// shader's) and each cascade's mean slopes with their levels (the pixel shader's, filtered).
void SEA::UploadField()
{
    uploadPending_ = false;
    const storm::sea::ocean::Field &field = driver_.Current();
    const auto cascades = static_cast<int>(field.Layout().size());
    const int n = field.Layout()[0].size;
    const int levels = storm::sea::ocean::SlopeLevels(n);
    if (n != textureSize_ || cascades != textureCascades_)
    {
        TEXTURE_RELEASE(rs, fieldTexture_);
        for (int32_t &texture : slopeTextures_)
            TEXTURE_RELEASE(rs, texture);
        fieldTexture_ = rs->TextureCreate(n, n * cascades, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED);
        if (fieldTexture_ < 0)
            throw std::runtime_error("SEA: cannot create the wave field's texture");
        for (int c = 0; c < cascades; c++)
        {
            slopeTextures_[c] = rs->TextureCreate(n, n, levels, 0, D3DFMT_G16R16F, D3DPOOL_MANAGED);
            if (slopeTextures_[c] < 0)
                throw std::runtime_error("SEA: cannot create the wave field's slope textures");
        }
        textureSize_ = n;
        textureCascades_ = cascades;
    }
    const size_t row = static_cast<size_t>(n);
    D3DLOCKED_RECT locked{};
    if (!rs->TextureLock(fieldTexture_, 0, locked, D3DLOCK_DISCARD))
        throw std::runtime_error("SEA: cannot fill the wave field's texture");
    for (int c = 0; c < cascades; c++)
        for (int y = 0; y < n; y++)
            memcpy(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(c * n + y) * locked.Pitch,
                   field.SampleHalves(c).data() + y * row, row * sizeof(uint64_t));
    rs->TextureUnlock(fieldTexture_, 0);
    uint64_t bytes = static_cast<uint64_t>(n) * n * cascades * sizeof(uint64_t);
    for (int c = 0; c < cascades; c++)
    {
        const std::vector<uint32_t> &moments = field.SlopeMoments(c);
        for (int level = 0; level < levels; level++)
        {
            const int side = n >> level;
            if (!rs->TextureLock(slopeTextures_[c], level, locked, D3DLOCK_DISCARD))
                throw std::runtime_error("SEA: cannot fill the wave field's slopes");
            const uint32_t *texels = moments.data() + storm::sea::ocean::SlopeLevelOffset(n, level);
            for (int y = 0; y < side; y++)
                memcpy(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(y) * locked.Pitch,
                       texels + static_cast<size_t>(y) * side, static_cast<size_t>(side) * sizeof(uint32_t));
            rs->TextureUnlock(slopeTextures_[c], level);
        }
        bytes += moments.size() * sizeof(uint32_t);
    }
    storm::render::NoteSeaField(driver_.WorkerMs(), driver_.WaitMs(), bytes);
}

// The grid points of the block this block owns (PrepareIndicesForBlock: [iIFirst, iILast]; the points on an edge
// shared with a block before it are that block's), metres from MeshOrigin, flat: the vertex shader displaces them.
void SEA::WriteBlockVertices(const SeaBlock &block, SeaVertex *pVertices) const
{
    const auto half = static_cast<int32_t>(TreeDim() / 2);
    const int32_t step = 1 << block.iLOD, size0 = block.iSize >> block.iLOD;
    const int32_t x0 = block.iTX * block.iSize - half, z0 = block.iTY * block.iSize - half;
    int32_t point = block.iIStart;
    for (int32_t y = 0; y <= size0; y++)
        for (int32_t x = 0; x <= size0; x++)
        {
            const auto vertex = static_cast<int32_t>(pIndices[point++]);
            if (vertex < block.iIFirst || vertex > block.iILast)
                continue;
            pVertices[vertex] = {glm::vec3(static_cast<float>(x0 + x * step) * fGridStep, 0.0f,
                                           static_cast<float>(z0 + y * step) * fGridStep),
                                 glm::vec3(0.0f), 0.0f, 0.0f};
        }
}

// The mesh's origin in the world (x, z): the middle of the block tree, so the grid's numbers stay within a quarter of
// the tree around the camera (PlaceTree).
glm::dvec2 SEA::MeshOrigin() const
{
    const double half = static_cast<double>(TreeDim() / 2) * fGridStep;
    return {vSeaCenterPos.x + half, vSeaCenterPos.z + half};
}

// GPU surface: the flat grid of this frame's blocks in the buffers, written only when the blocks, the tree's place or
// the grid step changed since the grid there was built; the vertex shader displaces it every frame (sea_surface.sh).
// True when it was written.
bool SEA::BuildMesh()
{
    bool same = bMeshBuilt && vMeshTree == vSeaCenterPos && fMeshGridStep == fGridStep &&
                aMeshBlocks.size() == aBlocks.size() * 4;
    for (size_t i = 0; same && i < aBlocks.size(); i++)
    {
        const SeaBlock &b = aBlocks[i];
        const int32_t *key = &aMeshBlocks[i * 4];
        same = key[0] == b.iTX && key[1] == b.iTY && key[2] == b.iSize && key[3] == b.iLOD;
    }
    if (same)
        return false;
    aMeshBlocks.clear();
    for (const SeaBlock &b : aBlocks)
        aMeshBlocks.insert(aMeshBlocks.end(), {b.iTX, b.iTY, b.iSize, b.iLOD});
    vMeshTree = vSeaCenterPos;
    fMeshGridStep = fGridStep;
    bMeshBuilt = true;

    iVStart = 0;
    iTStart = 0;
    iIStart = 0;
    memset(pIndices, 0xFF, NUM_VERTEXS * sizeof(pIndices[0]) * 3);
    auto *pVertices = static_cast<SeaVertex *>(rs->LockVertexBuffer(iVSeaBuffer, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK));
    pTriangles = static_cast<uint16_t *>(rs->LockIndexBuffer(iISeaBuffer, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK));
    if (!pVertices || !pTriangles)
        throw std::runtime_error("SEA: cannot lock the sea's vertex or index buffer");
    for (uint32_t i = 0; i < aBlocks.size(); i++)
        PrepareIndicesForBlock(i);
    for (const SeaBlock &b : aBlocks)
        WriteBlockVertices(b, pVertices);
    rs->UnLockVertexBuffer(iVSeaBuffer);
    rs->UnLockIndexBuffer(iISeaBuffer);
    return true;
}

// CPU surface (until the GPU surface self-check passed, or for good when it failed): every vertex of this frame's
// blocks displaced here as the vertex shader would (DisplaceBlock) and the buffers written again.
void SEA::BuildCpuMesh()
{
    bMeshBuilt = false; // the GPU surface builds its grid again
    iVStart = 0;
    iTStart = 0;
    iIStart = 0;
    memset(pIndices, 0xFF, NUM_VERTEXS * sizeof(pIndices[0]) * 3);

    auto *pVSea2 = static_cast<SeaVertex *>(rs->LockVertexBuffer(iVSeaBuffer, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK));
    pTriangles = static_cast<uint16_t *>(rs->LockIndexBuffer(iISeaBuffer, D3DLOCK_DISCARD | D3DLOCK_NOSYSLOCK));
    if (!pVSea2 || !pTriangles)
        throw std::runtime_error("SEA: cannot lock the sea's vertex or index buffer");

    for (uint32_t i = 0; i < aBlocks.size(); i++)
        PrepareIndicesForBlock(i);

    // Blocks write disjoint vertex ranges ([iIFirst, iILast], assigned above by PrepareIndicesForBlock) and only read
    // the field, so they are displaced concurrently. The vertex buffer upload below stays on this thread.
    meshWorkers_.run(aBlocks.size(), [this](size_t index) { DisplaceBlock(aBlocks[index]); });

    if (iVStart && iTStart)
        memcpy(pVSea2, pVSea, iVStart * sizeof(SeaVertex));

    rs->UnLockVertexBuffer(iVSeaBuffer);
    rs->UnLockIndexBuffer(iISeaBuffer);
}

// The block's points of the still water moved by the field (sea_surface.sh's seaSurface on the CPU): the drawn
// position and normal, the still point in (tu, tv) for the pixel shader's slopes.
void SEA::DisplaceBlock(const SeaBlock &block)
{
    WriteBlockVertices(block, pVSea);
    const storm::sea::ocean::Field &field = driver_.Current();
    const size_t cascades = field.Layout().size();
    const glm::dvec2 origin = MeshOrigin();
    const auto toVertex = glm::vec2(static_cast<float>(origin.x - vWorldOffset.x),
                                    static_cast<float>(origin.y - vWorldOffset.z));
    const glm::vec2 camera(static_cast<float>(vCamPos.x - origin.x), static_cast<float>(vCamPos.z - origin.y));
    const float reach = fMaxSeaDistance * fMaxSeaDistance, level = field.MeanLevel();
    for (int32_t v = block.iIFirst; v <= block.iILast; v++)
    {
        SeaVertex &vertex = pVSea[v];
        const glm::vec2 local(vertex.vPos.x, vertex.vPos.z);
        storm::sea::ocean::SurfacePoint point;
        if (glm::dot(local - camera, local - camera) <= reach)
            point = field.Point(static_cast<float>(origin.x + local.x), static_cast<float>(origin.y + local.y),
                                cascades);
        vertex.vPos = glm::vec3(local.x + point.offset.x + toVertex.x, level + point.offset.y,
                                local.y + point.offset.z + toVertex.y);
        vertex.vNormal = point.Normal();
        vertex.tu = local.x;
        vertex.tv = local.y;
    }
}

void SEA::SurfaceCheckFailed(const std::string &why)
{
    surface_ = Surface::Cpu;
    spdlog::error("sea: the GPU surface self-check failed on {}: {}. The sea's vertices stay displaced on the CPU "
                  "(more game-thread time a frame) instead of a wrong surface",
                  storm::render::SeaSurfaceCheckDevice(), why);
}

// The GPU surface self-check (sea_surface_check.hpp): the vertex shader's surface for points of a field of this sea's
// layout, read back and compared with Field::Point (WaveXZ's samples and formula), before the sea's vertices are
// displaced on the GPU.
void SEA::UpdateSurfaceCheck()
{
    if (surface_ != Surface::Checking || !driver_.Ready())
        return;
    // The check's own field, whatever the weather: a rough choppy sea of the layout in use (a texture read as zeros
    // or garbage cannot match), its own texture; a far origin.
    constexpr double kOriginX = 1234.5, kOriginZ = -678.25;
    constexpr uint32_t kPoints = storm::render::kSeaSurfaceCheckMaxPoints;
    float points[kPoints][2];
    // A bilinear sample's slope jumps at a sample cell's edge, and a float position there may fall in either cell
    // (float at the origin's kilometre is 0.1 mm: a hundredth of the finest cascade's cell of an FFT settings' sea):
    // every point sits in the middle of a cell of the finest cascade, where both sides agree.
    const std::vector<storm::sea::ocean::Cascade> &checkLayout = driver_.Current().Layout();
    const double finest = static_cast<double>(checkLayout.back().patch) / checkLayout.back().size;
    const auto middle = [&](double origin, float offset) {
        return static_cast<float>((std::floor((origin + offset) / finest) + 0.5) * finest - origin);
    };
    for (uint32_t i = 0; i < kPoints; i++)
    {
        // A spiral out to 90 m: every sample phase of the coarser cascades
        const float angle = static_cast<float>(i) * 2.39996f, radius = 1.37f * static_cast<float>(i) + 0.21f;
        points[i][0] = middle(kOriginX, radius * std::cos(angle));
        points[i][1] = middle(kOriginZ, radius * std::sin(angle));
    }
    if (surfaceCheck_ == 0)
    {
        const std::vector<storm::sea::ocean::Cascade> &layout = driver_.Current().Layout();
        const int n = layout[0].size, cascades = static_cast<int>(layout.size());
        checkField_ = std::make_unique<storm::sea::ocean::Field>(layout);
        checkField_->SetWaves(std::make_shared<const storm::sea::ocean::SeaWaves>(storm::sea::ocean::FoldSea(
            storm::sea::ocean::BuildSea({keys_.fft, {6.0f, 1.5f, 200.0f, 0.15f}, 18.0f, 0.7f}, layout), layout)));
        const bool sampled = MainSampled();
        if (sampled)
            checkField_->SetMainSampling(storm::sea::ocean::kFftMainCascade, keys_.fft.main_warp_strength, keys_.fft.main_warp_cell);
        checkField_->Update(17.25);
        TEXTURE_RELEASE(rs, checkTexture_);
        checkTexture_ = rs->TextureCreate(n, n * cascades, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED);
        D3DLOCKED_RECT locked{};
        if (checkTexture_ < 0 || !rs->TextureLock(checkTexture_, 0, locked, 0))
        {
            SurfaceCheckFailed("no texture for its field");
            return;
        }
        for (int c = 0; c < cascades; c++)
            for (int y = 0; y < n; y++)
                memcpy(static_cast<uint8_t *>(locked.pBits) + static_cast<size_t>(c * n + y) * locked.Pitch,
                       checkField_->SampleHalves(c).data() + static_cast<size_t>(y) * n, n * sizeof(uint64_t));
        rs->TextureUnlock(checkTexture_, 0);
        float registers[sea_gpu::kRegisters][4]{};
        for (int c = 0; c < sea_gpu::kMaxCascades; c++)
            if (c < cascades)
                sea_gpu::cascade_register(kOriginX, kOriginZ, n, layout[c].patch, c, registers[c]);
            else
                sea_gpu::absent_cascade(registers[c]);
        if (sampled)
            sea_gpu::main_sampling_registers(kOriginX, kOriginZ, n, layout[storm::sea::ocean::kFftMainCascade].patch,
                                             keys_.fft.main_warp_strength, keys_.fft.main_warp_cell, registers[5],
                                             registers[6]);
        registers[3][2] = checkField_->MeanLevel();
        registers[4][2] = 1.0e8f; // every point within reach (camera at the origin)
        std::string why;
        bool retry = false;
        surfaceCheck_ = storm::render::StartSeaSurfaceCheck(rs->GetTextureFromID(checkTexture_), &registers[0][0],
                                                            &points[0][0], kPoints, why, retry);
        surfaceCheckFrames_ = 0;
        if (!surfaceCheck_ && !retry)
            SurfaceCheckFailed("it cannot run: " + why);
        return;
    }
    std::vector<storm::render::SeaSurfaceSample> samples;
    switch (storm::render::PollSeaSurfaceCheck(surfaceCheck_, samples))
    {
    case storm::render::SeaSurfaceCheckState::Pending:
        if (++surfaceCheckFrames_ > kSurfaceCheckFrames)
            SurfaceCheckFailed(fmt::format("no result after {} frames", kSurfaceCheckFrames));
        return;
    case storm::render::SeaSurfaceCheckState::Lost:
        surfaceCheck_ = 0;
        if (++surfaceCheckLosses_ > kSurfaceCheckLosses)
            SurfaceCheckFailed(fmt::format("its result was lost {} times", surfaceCheckLosses_));
        return;
    case storm::render::SeaSurfaceCheckState::Done:
        break;
    }
    surfaceCheck_ = 0;
    // Within float rounding of the two (world positions on the CPU, wrapped sample coordinates on the GPU) and a half
    // float target's precision: a centimetre in a surface metres high, normals to 1/500.
    float worstHeight = 0.0f, worstNormal = 0.0f, worstShift = 0.0f;
    uint32_t wrong = 0;
    std::string example;
    const size_t cascades = checkField_->Layout().size();
    for (uint32_t i = 0; i < kPoints; i++)
    {
        const auto x = static_cast<float>(kOriginX + points[i][0]), z = static_cast<float>(kOriginZ + points[i][1]);
        const storm::sea::ocean::SurfacePoint point = checkField_->Point(x, z, cascades);
        const glm::vec3 normal = point.Normal();
        const float height = point.offset.y + checkField_->MeanLevel();
        const storm::render::SeaSurfaceSample &gpu = samples[i];
        const float dh = std::fabs(gpu.height - height);
        const float dx = std::fabs(gpu.dx - point.offset.x);
        const float dn = std::max(std::fabs(gpu.nx - normal.x), std::fabs(gpu.nz - normal.z));
        const bool bad = !(dh <= 0.004f + 0.002f * std::fabs(height)) || !(dx <= 0.004f + 0.002f * std::fabs(point.offset.x)) ||
                         !(dn <= 0.002f);
        worstHeight = std::max(worstHeight, std::isfinite(dh) ? dh : INFINITY);
        worstShift = std::max(worstShift, std::isfinite(dx) ? dx : INFINITY);
        worstNormal = std::max(worstNormal, std::isfinite(dn) ? dn : INFINITY);
        if (bad && wrong++ == 0)
            example = fmt::format("point {} ({:.2f}, {:.2f}): GPU height {:.4f} shift {:.4f} normal ({:.4f}, {:.4f}), CPU "
                                  "height {:.4f} shift {:.4f} normal ({:.4f}, {:.4f})",
                                  i, points[i][0], points[i][1], gpu.height, gpu.dx, gpu.nx, gpu.nz, height,
                                  point.offset.x, normal.x, normal.z);
    }
    checkField_.reset();
    TEXTURE_RELEASE(rs, checkTexture_);
    if (wrong)
    {
        SurfaceCheckFailed(fmt::format("{} of {} points differ from the CPU's surface (largest difference: height {:.4f} "
                                       "m, shift {:.4f} m, normal {:.4f}); first {}",
                                       wrong, kPoints, worstHeight, worstShift, worstNormal, example));
        return;
    }
    surface_ = Surface::Gpu;
    spdlog::info("sea: the GPU surface self-check passed on {}: {} points match the CPU's surface (largest difference: "
                 "height {:.5f} m, shift {:.5f} m, normal {:.5f}); the sea's vertices are displaced on the GPU",
                 storm::render::SeaSurfaceCheckDevice(), kPoints, worstHeight, worstShift, worstNormal);
}

void SEA::Realize(uint32_t dwDeltaTime)
{

    if (!storm::loading::active && core.Controls->GetDebugAsyncKeyState(VK_SHIFT) < 0 && core.Controls->GetDebugAsyncKeyState('S') < 0)
    {
        if (bTempFullMode)
        {
            bTempFullMode = false;
            fGridStep = fTempGridStep;
            fLodScale = fTempLodScale;
        }
        else
        {
            bTempFullMode = true;
            fTempGridStep = fGridStep;
            fTempLodScale = fLodScale;

            fGridStep = 0.07f;
            fLodScale = 0.5f;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (bStop)
        return;
    const storm::render::EnvironmentView view(*rs);

    float fDeltaTime = static_cast<float>(dwDeltaTime) * 0.001f;
    if (!driver_.Ready())
        AdvanceField(0.0f);
    if (uploadPending_)
        UploadField();

    uint64_t dwTotalRDTSC;
    RDTSC_B(dwTotalRDTSC);

    glm::mat4 mView, mIView;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(mView));
    mIView = mView;
    storm::math::invertRigid(mIView);

    vCamPos = storm::math::pos(mIView);
#ifdef OLD_WORLD_POS
    vWorldOffset = 0.0f;
#else
    vWorldOffset = vCamPos;
    vWorldOffset.y = 0.f;
#endif

    bUnderSea = false;

    if (vCamPos.y < 0.0f)
        bUnderSea = true;

    if (bStarted && vCamPos.y < WaveXZ(vCamPos.x, vCamPos.z))
        bUnderSea = true;

    if (!storm::loading::active && !bUnderSea)
        bUnderSeaStarted = false;

    {
        // EnvMap_Render draws only these faces this frame (cube_schedule.hpp), first those the view
        // reads in the reflection (its axes: the inverse view's first three columns, the third the look as below; its
        // half angles: the projection's scales).
        const auto now = std::chrono::steady_clock::now();
        storm::sea::CubeSchedule::Frame cube;
        cube.dt = cubeTime_ == std::chrono::steady_clock::time_point{}
                      ? 0.0f : std::chrono::duration<float>(now - cubeTime_).count();
        cubeTime_ = now;
        cube.eye = {vCamPos.x, vCamPos.y, vCamPos.z};
        const glm::mat4 projection = rs->GetProjection();
        const auto axis = [&](int i) { return std::array<float, 3>{mIView[i][0], mIView[i][1], mIView[i][2]}; };
        const auto read = storm::sea::CubeSchedule::ReadFaces(axis(0), axis(1), axis(2), 1.0f / projection[0][0],
                                                              1.0f / projection[1][1]);
        cube.read = read.faces;
        cube.direct = read.direct;
        // The hulls the cubes reflect (this frame's wave sources): a face is drawn again once its reflection of one
        // of them is off by more than the schedule allows.
        cubeObjects_.clear();
        for (const auto &source : waveSources_)
            cubeObjects_.push_back({source.identity,
                                    {source.position.x, source.position.y, source.position.z},
                                    std::max(source.half_length, source.half_width)});
        cube.objects = cubeObjects_.data();
        cube.object_count = cubeObjects_.size();
        cube.under_sea = bUnderSea;
        cube.loading = storm::loading::active;
        cube.sea_in_view = cubeSeaInView_;
        cubeFaces_ = cubeSchedule_.Due(cube);
    }
    EnvMap_Render();
    const std::optional<storm::render::EffectsSeaMirror> mirror = Mirror_Render();

    pFrustumPlanes = rs->GetPlanes();

    PlaceTree();

    aBlocks.clear();
    BuildTree(0, 0, 0);
    FitBlocksToBuffer();
    cubeSeaInView_ = !aBlocks.empty(); // the next frame's cube faces (CubeSchedule)

    UpdateSurfaceCheck();
    const bool bGpuSurface = surface_ == Surface::Gpu;
    if (bGpuSurface)
        BuildMesh();
    else
        BuildCpuMesh();

    if (iVStart && iTStart)
    {
        // The hulls' wakes (renderer: fx::SeaWakes): this frame's hulls and the sea's vertex origin.
        storm::render::EffectsSeaFrame waves;
        waves.vertex_origin = vWorldOffset;
        waves.camera = vCamPos;
        {
            // Where the view ray meets the water, at most 45 m out (row-vector view: its third column is the look).
            const glm::vec3 look = storm::math::normalizeOrZero(glm::vec3(mIView[2]));
            float reach = 45.0f;
            if (look.y < -0.01f)
                reach = std::min(reach, std::max(vCamPos.y, 0.0f) / -look.y);
            const glm::vec3 flat = storm::math::normalizeOrZero(glm::vec3(look.x, 0.0f, look.z)) *
                                   (reach * std::sqrt(std::max(0.0f, 1.0f - look.y * look.y)));
            waves.focus = waveFocus_.Update(waves.camera, look,
                {vCamPos.x + flat.x, 0.0f, vCamPos.z + flat.z}, waveSources_, fDeltaTime);
        }
        waves.dt = fDeltaTime;
        if (storm::render::CurrentEffectsSea().scene_behind)
        {
            glm::mat4 projection;
            rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(projection));
            waves.look = storm::math::normalizeOrZero(glm::vec3(mIView[2]));
            if (const auto lid = storm::sea::SeaLid(driver_.Current(), vCamPos, waves.look,
                                                    std::atan(1.0f / projection[0][0]) +
                                                        storm::render::EffectsSeaFrame::kLidTurn))
            {
                waves.lid = lid->plane;
                waves.crest = lid->crest;
            }
        }
        waves.sources = waveSources_;
        // The caustics under a location's water (that engine draws them only there).
        const storm::scene_data::FftShallowWater *shallows = Shallows();
        if ((settings_.caustics || shallows) && storm::sea::CurrentSceneShore().location)
        {
            const storm::scene_data::FftCaustics c = settings_.caustics.value_or(storm::scene_data::FftCaustics{});
            waves.caustics = storm::render::EffectsCaustics{
                c.intensity, c.world_size, c.speed, c.depth_fade, c.cutoff, c.softness, c.shore_depth,
                static_cast<float>(driver_.Current().MeanLevel()), driver_.Current().Time(),
                settings_.caustics ? storm::render::BgfxTextureOf(rs->GetTextureFromID(causticsPattern_), nullptr, nullptr)
                                   : uint16_t{UINT16_MAX}};
            if (shallows)
                waves.caustics->bed = storm::render::EffectsBedLight{
                    shallows->down / glm::vec3(shallows->half_red, shallows->half_green, shallows->half_blue),
                    shallows->limit, shallows->sun, shallows->sky, shallows->caustics};
        }
        // The shore's wetness in a location (its materials marked shore_wetness).
        if (settings_.shore_wetness && storm::sea::CurrentSceneShore().location)
        {
            const storm::scene_data::FftShoreWetness &w = *settings_.shore_wetness;
            waves.shore_wetness = storm::render::EffectsShoreWetness{static_cast<float>(driver_.Current().MeanLevel()),
                                                                     w.speed,     w.drying,    w.film_drying,
                                                                     w.darkening, w.roughness, w.edge};
            // The surface's height around the camera, for the history of where the water reached.
            waves.height = storm::render::EffectsSeaHeight{static_cast<float>(driver_.Current().MeanLevel())};
        }
        // The water running up the shore's ground and back, near the camera in a location: only where the water, at its
        // highest and lowest, meets the ground within the reach. The breakers run up to twice their height, and the
        // chart (fs_swash_chart.sc) takes the ground from kSwashAbove over the water to kSwashBelow under it (metres).
        constexpr float kSwashAbove = 1.0f, kSwashBelow = 0.72f;
        // From the shore the field was made with: a place that has just gone (a boarding) took its surf map with it.
        const float surf = shore_ ? 2.0f * shore_->SurfHeight() : 0.0f;
        if (settings_.shore_swash && settings_.shore_swash->draw_distance > 0.0f && shore_ &&
            storm::sea::CurrentSceneShore().location &&
            shore_->GroundWithin({vCamPos.x, vCamPos.z}, settings_.shore_swash->draw_distance,
                                 driver_.Current().Lowest() - surf - kSwashBelow,
                                 driver_.Current().Highest() + surf + kSwashAbove))
        {
            static_assert(storm::sea::ocean::Shore::GroundGrid::kNoGround == storm::render::EffectsSwash::kNoGround);
            const storm::scene_data::FftShoreSwash &w = *settings_.shore_swash;
            const storm::sea::ocean::Shore::GroundGrid &g = shore_->Ground();
            const storm::scene_data::FftSeaAppearance look =
                storm::scene_data::BlendFftAppearance(settings_.appearance, storm::render::ScenePeriods());
            waves.swash = storm::render::EffectsSwash{
                static_cast<float>(driver_.Current().MeanLevel()),
                w.opacity,
                w.lifetime,
                w.draw_distance,
                w.water_foam_amount,
                w.water_foam_scale,
                w.water_foam_normal,
                w.contact_width,
                glm::vec3{look.shore_foam_color[0], look.shore_foam_color[1], look.shore_foam_color[2]} *
                    look.shore_foam_brightness,
                std::shared_ptr<const std::vector<float>>(shore_, &g.heights),
                storm::sea::ocean::Shore::kGrid,
                g.origin.x,
                g.origin.y,
                g.side,
                shoreRevision_};
        }
        // The wading characters' wetness in a location.
        if (settings_.characters_wetness && storm::sea::CurrentSceneShore().location)
        {
            const storm::scene_data::FftCharactersWetness &w = *settings_.characters_wetness;
            waves.characters_wetness = storm::render::EffectsCharactersWetness{w.speed, w.drying, w.darkening,
                                                                               w.roughness, w.edge};
        }
        waves.foam_lace = storm::render::BgfxTextureOf(rs->GetTextureFromID(foamLace_), nullptr, nullptr);
        ShipWake(waves);
        waves.mirror = mirror;
        storm::render::SetEffectsSeaFrame(waves);

        glm::mat4 mWorldView, mWorldViewProj;

        glm::mat4 mView = rs->GetView();
        glm::mat4 mWorld;
        mWorld = glm::mat4(1.0f); // = rs->GetWorld();
        glm::mat4 mProjection = rs->GetProjection();

#ifndef OLD_WORLD_POS
        storm::math::moveInversePosition(mView, -vWorldOffset.x, 0.f, -vWorldOffset.z);
#endif

        mWorldView = mView * mWorld;
        mWorldViewProj = mProjection * mWorldView;

        mWorldViewProj = glm::transpose(mWorldViewProj);

        rs->SetVertexDeclaration(vertexDecl_);

        const storm::scene_data::FftWhitecapSettings *caps = settings_.whitecaps ? &*settings_.whitecaps : nullptr;
        const auto fog = glm::vec4(bFogEnable ? -fFogSeaDensity : 0.0f, caps ? caps->fade_start : 0.0f,
                                   caps ? caps->fade_end : 0.0f, 0.0f);
        rs->SetVertexShaderConstantF(kVsFog, (const float *)&fog, 1);
        const glm::dvec2 origin = MeshOrigin();
        const storm::sea::ocean::Field &field = driver_.Current();
        {
            // The surface's registers (sea_surface_gpu.hpp); c8.w: whether the shader displaces the grid (the CPU
            // surface wrote the vertices displaced). The field is bound either way (the port declares it).
            float surface[sea_gpu::kRegisters][4]{};
            for (int c = 0; c < sea_gpu::kMaxCascades; c++)
                if (c < textureCascades_)
                    sea_gpu::cascade_register(origin.x, origin.y, textureSize_, field.Layout()[c].patch, c, surface[c]);
                else
                    sea_gpu::absent_cascade(surface[c]);
            surface[3][0] = static_cast<float>(origin.x - vWorldOffset.x);
            surface[3][1] = static_cast<float>(origin.y - vWorldOffset.z);
            surface[3][2] = field.MeanLevel();
            surface[4][0] = static_cast<float>(vCamPos.x - origin.x);
            surface[4][1] = static_cast<float>(vCamPos.z - origin.y);
            surface[4][2] = fMaxSeaDistance * fMaxSeaDistance;
            surface[4][3] = bGpuSurface ? sea_gpu::kSurfaceGpu : sea_gpu::kSurfaceCpu;
            if (MainSampled() && textureCascades_ > static_cast<int>(storm::sea::ocean::kFftMainCascade))
                sea_gpu::main_sampling_registers(origin.x, origin.y, textureSize_,
                                                 field.Layout()[storm::sea::ocean::kFftMainCascade].patch, keys_.fft.main_warp_strength,
                                                 keys_.fft.main_warp_cell, surface[5], surface[6]);
            rs->SetVertexShaderConstantF(sea_gpu::kFirstRegister, &surface[0][0], sea_gpu::kRegisters);
            rs->TextureSet(D3DVERTEXTEXTURESAMPLER0, fieldTexture_);
            float shore[sea_gpu::kShoreRegisters][4]{};
            if (shore_)
                shore_->Registers(origin.x, origin.y, field.Time(), shore);
            rs->SetVertexShaderConstantF(sea_gpu::kShoreFirstRegister, &shore[0][0], sea_gpu::kShoreRegisters);
            rs->TextureSet(D3DVERTEXTEXTURESAMPLER1, shoreTexture_);
        }
        const auto camera = glm::vec4(vCamPos.x - vWorldOffset.x, vCamPos.y, vCamPos.z - vWorldOffset.z, 1.0f);
        rs->SetVertexShaderConstantF(sea_gpu::kSeaCameraRegister, (const float *)&camera, 1);
        rs->SetVertexShaderConstantF(sea_gpu::kSeaWvpRegister, (const float *)&mWorldViewProj, 4);

        {
            // The pixel shader's constants (fs_port_sea2.sc, u_psc): the whitecaps' drawing, per cascade the slope
            // coordinate of the mesh's origin wrapped in double like the vertex shader's, the water's look.
            float constants[30][4]{};
            double pattern = 0.0; // the foam pattern's repeats per metre
            // The hour's look: the periods' appearance blended by their shares of the hour.
            const storm::scene_data::FftSeaAppearance look =
                storm::scene_data::BlendFftAppearance(settings_.appearance, storm::render::ScenePeriods());
            if (caps)
            {
                pattern = 1.0 / std::max(caps->pattern_world_size, 0.001f);
                constants[0][0] = look.sea_foam_opacity;
                constants[0][1] = caps->cutoff;
                constants[0][2] = std::max(caps->draw_softness, 0.001f);
                constants[0][3] = static_cast<float>(pattern);
                for (int i = 0; i < 3; i++)
                    constants[4][i] = look.foam_brightness * look.foam_color[i];
                constants[4][3] = look.foam_roughness;
                constants[26][0] = driver_.CrestShown();
            }
            {
                const storm::scene_data::FftWaterSettings &water = settings_.water;
                const float rows[9][4] = {
                    {look.deep_color[0], look.deep_color[1], look.deep_color[2], look.water_brightness},
                    {0.0f, 0.0f, 0.0f, std::max(look.reflection_intensity, 0.0f)},
                    {look.reflection_clarity, look.reflection_distortion, look.reflection_sky_brightness,
                     look.reflection_fresnel_power},
                    {look.reflection_facing_strength, look.reflection_grazing_limit, look.reflection_brightness_limit,
                     water.horizon_strength},
                    {look.sun_glare_intensity, look.sun_glare_sharpness, look.sun_glare_brightness_limit,
                     water.horizon_end},
                    {look.moon_glare_intensity, look.moon_glare_sharpness, look.moon_glare_brightness_limit,
                     water.horizon_start},
                    {water.deep_opacity, water.shallow_opacity, water.depth_opacity, water.power_opacity},
                    {water.color_depth_fade, look.reflection_object_strength, water.absorption, water.shore_fade},
                    {look.shallow_color[0], look.shallow_color[1], look.shallow_color[2], water.color_depth},
                };
                memcpy(constants[8], rows, sizeof(rows));
                constants[5][0] = settings_.water_follows_light ? 1.0f : 0.0f;
                constants[5][1] = water.shallow_zone ? 1.0f : 0.0f;
                constants[5][2] = vWorldOffset.x;
                constants[5][3] = vWorldOffset.z;
                // The shallow colour's zone: a location's, and only with a depth the colour follows.
                if (storm::sea::CurrentSceneShore().location && water.color_depth > 0.0f &&
                    water.color_depth_fade > 0.0f)
                {
                    constants[26][1] = std::max(water.shallow_radius - water.shallow_fade, 0.0f);
                    constants[26][2] = water.shallow_radius;
                }
                constants[26][3] = water.clear ? 1.0f : 0.0f;
                constants[29][0] = water.refraction / 1080.0f;
                constants[29][1] = water.near_objects ? 1.0f : 0.0f;
                // The place's shallows: what each channel loses a metre, in halvings, the haze of the shallow opacity
                // added, and the colour they give back.
                if (const storm::scene_data::FftShallowWater *shallows = Shallows())
                {
                    const storm::scene_data::FftShallowWater &s = *shallows;
                    const float haze = 0.6f * water.shallow_opacity;
                    const std::array<float, 3> half{s.half_red, s.half_green, s.half_blue};
                    for (size_t i = 0; i < 3; i++)
                    {
                        constants[27][i] = 1.0f / half[i] + haze;
                        constants[28][i] =
                            s.scatter * std::lerp(look.shallow_color[i], s.tint[i] * look.scattered_light, s.tint_amount);
                    }
                    constants[27][3] = s.limit;
                    constants[28][3] = s.bend;
                }
            }
            // The reflection cube's capture point (EnvMap_Render: the camera mirrored in the still water) below the
            // still level, for the water look's reflected objects.
            constants[9][2] = vCamPos.y - driver_.Current().MeanLevel();
            constants[9][1] = MainSampled() && textureCascades_ > static_cast<int>(storm::sea::ocean::kFftMainCascade)
                                  ? 1.0f
                                  : 0.0f;
            for (int c = 0; c < sea_gpu::kMaxCascades; c++)
            {
                float *cascade = constants[1 + c];
                if (c >= textureCascades_)
                {
                    cascade[3] = -1.0f;
                    rs->TextureSet(sea_gpu::kSlopeStage + c, -1);
                    continue;
                }
                const double patch = field.Layout()[c].patch;
                cascade[0] = static_cast<float>(origin.x / patch - std::floor(origin.x / patch));
                cascade[1] = static_cast<float>(origin.y / patch - std::floor(origin.y / patch));
                cascade[2] = static_cast<float>(1.0 / patch);
                cascade[3] = 1.0f;
                rs->TextureSet(sea_gpu::kSlopeStage + c, slopeTextures_[c]);
                rs->SetSamplerState(sea_gpu::kSlopeStage + c, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
            }
            constants[7][2] = static_cast<float>(origin.x * pattern - std::floor(origin.x * pattern));
            constants[7][3] = static_cast<float>(origin.y * pattern - std::floor(origin.y * pattern));
            const bool shoreFoam = shoreFoam_.has_value();
            if (shoreFoam)
            {
                // The surf foam (fs_port_sea2.sc seaSurfFoam): its settings, the surf's profile, the clock's turns of
                // the surf's phase (in double: the shader adds the turn to the vertex's phase), its colour.
                const storm::scene_data::FftShoreFoam &f = *shoreFoam_;
                float surfRegisters[sea_gpu::kShoreRegisters][4]{};
                shore_->Registers(origin.x, origin.y, field.Time(), surfRegisters);
                const float *profile = surfRegisters[1]; // height, spacing, speed, steepness
                const double cycles = field.Time() * profile[2] / std::max(profile[1], 0.001f);
                const float rows[9][4] = {
                    {f.intensity, f.cutoff, f.softness, f.noise_scale},
                    {f.pattern_world_size, f.lifetime, f.drift, f.distortion},
                    {f.near_depth, f.far_depth, f.near_fade, f.far_fade},
                    {f.phase_offset, f.front_offset, f.front_edge_fade, f.normal_strength},
                    {f.front_intensity, f.front_width, f.front_size, f.front_speed},
                    {f.mask_size, f.mask_speed, f.mask_minimum, f.mask_maximum},
                    {profile[0], profile[1], profile[2], static_cast<float>(field.Time())},
                    {look.shore_foam_color[0] * look.shore_foam_brightness,
                     look.shore_foam_color[1] * look.shore_foam_brightness,
                     look.shore_foam_color[2] * look.shore_foam_brightness,
                     static_cast<float>(2.0 * std::numbers::pi * (cycles - std::floor(cycles)))},
                    {static_cast<float>(std::fmod(std::floor(cycles), 4096.0)),
                     static_cast<float>(surfRegisters[0][0] + origin.x),
                     static_cast<float>(surfRegisters[0][1] + origin.y), 1.0f},
                };
                memcpy(constants[17], rows, sizeof(rows));
            }
            rs->SetPixelShaderConstantF(0, &constants[0][0], 30);

            // The program samples stages 0..6: none holds what another draw left there. Stage 0: the whitecaps' and
            // the surf foam front's pattern.
            rs->TextureSet(0, foamPattern_);
            // The foam texture: the hulls' wakes.
            rs->TextureSet(1, iFoamTexture);
            // Stage 2 holds nothing: its unit is the ship wake's (the renderer binds it), which a texture another
            // draw left there would replace.
            rs->TextureSet(2, -1);
            rs->TextureSet(3, envMap);
            rs->DrawIndexedPrimitiveNoVShader(D3DPT_TRIANGLELIST, iVSeaBuffer, sizeof(SeaVertex), iISeaBuffer, 0,
                                              iVStart, 0, iTStart, "Sea2");
            for (int c = 0; c < textureCascades_; c++)
                rs->TextureSet(sea_gpu::kSlopeStage + c, -1);
            rs->TextureSet(0, -1);
            rs->TextureSet(1, -1);
        }
        rs->TextureSet(D3DVERTEXTEXTURESAMPLER0, -1); // a skinned draw's bone palette goes there
    }

    if (!storm::loading::active)
        waveSources_.clear(); // the Execute stage of the next frame adds them again
    RDTSC_E(dwTotalRDTSC);


    if (bUnderSea && bUnderSeaEnable)
    {
        glm::vec3 d(20.0f, 5.0f, 20.0f);
        glm::vec3 d2(54.0f, 10.0f, 54.0f);
        if (!storm::loading::active && !bUnderSeaStarted)
        {
            // doing a bunch of sea trash for the first time
            aSeaTrash.clear();
            for (int32_t i = 0; i < 1000; i++)
            {
                aSeaTrash.push_back(SeaTrash{});
                SeaTrash &st = aSeaTrash.back();
                st.vPos = vCamPos + glm::vec3(RRnd(-d.x, d.x), RRnd(-d.y, d.y), RRnd(-d.z, d.z));
                st.vSpeed = glm::vec3(0.1f, 0.0f, 0.0f);
                st.dwSubTexture = rand() % 4;
                st.fSize = RRnd(0.01f, 0.05f);
                st.fTime = static_cast<float>(i) * 0.02f;
            }

            // making a bunch of light poles for the first time
            aSeaLights.clear();
            for (int32_t i = 0; i < 50; i++)
            {
                aSeaLights.push_back(SeaLight{});
                SeaLight &sl = aSeaLights.back();
                sl.vPos = vCamPos + glm::vec3(RRnd(-d2.x, d2.x), RRnd(-d2.y, d2.y), RRnd(-d2.z, d2.z));
                sl.vSpeed = glm::vec3(0.1f, 0.0f, 0.0f);
                sl.dwSubTexture = rand() % 4;
                sl.fTime = static_cast<float>(i);
            }
        }

        // add 1 item of sea trash every second
        fLastTrashTime += fDeltaTime;
        while (!storm::loading::active && fLastTrashTime >= 0.03f)
        {
            fLastTrashTime -= 0.03f;

            aSeaTrash.push_back(SeaTrash{});
            SeaTrash &st = aSeaTrash.back();
            st.vPos = vCamPos + glm::vec3(RRnd(-d.x, d.x), RRnd(-d.y, d.y), RRnd(-d.z, d.z));
            st.vSpeed = glm::vec3(0.1f, 0.0f, 0.0f);
            st.dwSubTexture = rand() % 4;
            st.fTime = 20.0f;
            st.fSize = RRnd(0.01f, 0.05f);
        }

        // Remove the old sea trash
        for (int32_t i = 0; i < aSeaTrash.size(); i++)
        {
            aSeaTrash[i].fTime -= fDeltaTime;
            if (!storm::loading::active && aSeaTrash[i].fTime <= 0.0f)
            {
                aSeaTrash[i] = aSeaTrash.back();
                aSeaTrash.pop_back();
                i--;
                continue;
            }
            aSeaTrash[i].vPos += aSeaTrash[i].vSpeed * fDeltaTime;
        }
        // Render sea trash
        aTrashRects.clear();
        for (int32_t i = 0; i < aSeaTrash.size(); i++)
        {
            aTrashRects.push_back(RS_RECT{});
            RS_RECT &r = aTrashRects.back();

            float fAlpha = 1.0f;
            if (aSeaTrash[i].fTime >= 45.0f)
                fAlpha = 1.0f - (aSeaTrash[i].fTime - 45.0f) / 5.0f;
            if (aSeaTrash[i].fTime <= 5.0f)
                fAlpha = 1.0f - (5.0f - aSeaTrash[i].fTime) / 5.0f;

            r.vPos = aSeaTrash[i].vPos;
            r.fSize = aSeaTrash[i].fSize;
            r.fAngle = 0.0f;
            r.dwColor = ARGB(fAlpha * 255.0f, 255, 255, 255);
            r.dwSubTexture = aSeaTrash[i].dwSubTexture;
        }

        if (aTrashRects.size())
        {
            rs->TextureSet(0, iSeaTrashTexture);
            rs->DrawRects(&aTrashRects[0], aTrashRects.size(), "seatrash", 2, 2);
        }

        // Render schools of fish

        // draw light poles
        // add 1 light pole every second
        fLastLightTime += fDeltaTime;
        while (!storm::loading::active && fLastLightTime >= 1.0f)
        {
            fLastLightTime -= 1.0f;

            aSeaLights.push_back(SeaLight{});
            SeaLight &sl = aSeaLights.back();
            sl.vPos = vCamPos + glm::vec3(RRnd(-d2.x, d2.x), RRnd(-d2.y, d2.y), RRnd(-d2.z, d2.z));
            sl.vSpeed = glm::vec3(0.1f, 0.0f, 0.0f);
            sl.dwSubTexture = rand() % 4;
            sl.fTime = 50.0f;
        }

        // Remove the old light poles
        for (int32_t i = 0; i < aSeaLights.size(); i++)
        {
            aSeaLights[i].fTime -= fDeltaTime;
            if (!storm::loading::active && aSeaLights[i].fTime <= 0.0f)
            {
                aSeaLights[i] = aSeaLights.back();
                aSeaLights.pop_back();
                i--;
                continue;
            }
            aSeaLights[i].vPos += aSeaLights[i].vSpeed * fDeltaTime;
        }

        float fAlphaK = (vCamPos.y < 0.0f) ? Max(0.0f, 1.0f + vCamPos.y / 30.0f) : 1.0f;

        // draw light poles
        aLightsRects.clear();
        for (int32_t i = 0; i < aSeaLights.size(); i++)
        {
            aLightsRects.push_back(RS_RECT{});
            RS_RECT &r = aLightsRects.back();
            float fAlpha = 1.0f;
            if (aSeaLights[i].fTime >= 45.0f)
                fAlpha = 1.0f - (aSeaLights[i].fTime - 45.0f) / 5.0f;
            if (aSeaLights[i].fTime <= 5.0f)
                fAlpha = 1.0f - (5.0f - aSeaLights[i].fTime) / 5.0f;

            glm::vec3 v = aSeaLights[i].vPos;
            r.vPos = glm::vec3(v.x, WaveXZ(v.x, v.z) - 5.0f, v.z);
            r.fSize = 20.0f;
            r.fAngle = 0.0f;
            r.dwColor = ARGB(0.07f * fAlphaK * fAlpha * 255.0f, 227, 245, 153);
            r.dwSubTexture = aSeaLights[i].dwSubTexture;
        }

        if (aLightsRects.size())
        {
            rs->TextureSet(0, iSeaLightTexture);
            rs->DrawRects(&aLightsRects[0], aLightsRects.size(), "seatrash", 2, 2, 0.5f);
        }

        if (!storm::loading::active) bUnderSeaStarted = true;
    }

    bStarted = true;
}

float SEA::Trace(const glm::vec3 &vSrc, const glm::vec3 &vDst)
{
    const int32_t iNumTests = 5;
    float fRes = 2.0f;
    const float fDV = 1.0f / static_cast<float>(iNumTests - 1);

    if (vSrc.y > fMaxSeaHeight && vDst.y > fMaxSeaHeight)
        return 2.0f;

    for (int32_t i = 0; i < iNumTests; i++)
    {
        const glm::vec3 vTemp = vSrc + static_cast<float>(i) * fDV * (vDst - vSrc);
        const float fWaveY = WaveXZ(vTemp.x, vTemp.z, nullptr);

        if (fWaveY > vTemp.y)
            return static_cast<float>(i) * fDV;
    }

    return 2.0f;
}

float SEA::Cannon_Trace(int32_t iBallOwner, int32_t iCannonType, const glm::vec3 &vSrc, const glm::vec3 &vDst)
{
    const float fRes = Trace(vSrc, vDst);

    if (fRes <= 1.0f)
    {
        const glm::vec3 vTemp = vSrc + fRes * (vDst - vSrc);
        const float fTmpY = WaveXZ(vTemp.x, vTemp.z, nullptr);
        MESSAGE event;
        storm::sea_ai::ResetBallHit(event, storm::sea_ai::seaScriptProtocol(), iBallOwner,
                                    glm::vec3(vTemp.x, fTmpY, vTemp.z), iCannonType);
        core.Event(BALL_WATER_HIT, event);
    }

    return fRes;
}

uint32_t SEA::AttributeChanged(ATTRIBUTES *pAttribute)
{
    ATTRIBUTES *pParent = pAttribute->GetParent();
    ATTRIBUTES *pParent2 = (pParent) ? pParent->GetParent() : nullptr;

    if (*pParent == "isDone")
    {
        Realize(0);
    }

    // Sea.Sea2: the heights of its two waves and the first one's scale feed a sea whose settings follow the script
    // waves (ocean_spectrum.hpp ScriptWaves; the weather scripts set the scale just after the first height, before the
    // next frame reads them); the grid's keys shape the mesh. The rest described the old sea's height frames and look.
    if (*pParent == "Sea2")
    {
        if (*pAttribute == "Amp1")
            keys_.script.amp1 = pAttribute->GetAttributeAsFloat();
        else if (*pAttribute == "Amp2")
            keys_.script.amp2 = pAttribute->GetAttributeAsFloat();
        else if (*pAttribute == "Scale1")
            keys_.script.scale1 = pAttribute->GetAttributeAsFloat();
        else if (*pAttribute == "LodScale")
            fLodScale = pAttribute->GetAttributeAsFloat();
        else if (*pAttribute == "GridStep")
            fGridStep = pAttribute->GetAttributeAsFloat();
        return 0;
    }

    if (*pParent == "fog")
    {
        if (*pAttribute == "Enable")
        {
            bFogEnable = pAttribute->GetAttributeAsDword() != 0;
            return 0;
        }
        if (*pAttribute == "Start")
        {
            fFogStartDistance = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Color")
        {
            vFogColor = (1.0f / 255.0f) * COLOR2VECTOR(pAttribute->GetAttributeAsDword());
            return 0;
        }
        if (*pAttribute == "SeaDensity")
        {
            fFogSeaDensity = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        return 0;
    }

    if (*pAttribute == "Stop")
    {
        bStop = AttributesPointer->GetAttributeAsDword("Stop") != 0;
    }

    if (*pAttribute == "UnderWater")
    {
        bUnderSeaEnable = AttributesPointer->GetAttributeAsDword("UnderWater") != 0;
    }

    if (*pAttribute == "MaxSeaHeight")
    {
        keys_.script.max_sea_height = AttributesPointer->GetAttributeAsFloat("MaxSeaHeight", 50.0f);
    }

    if (*pAttribute == "MaxDim")        { dwMaxDim = pAttribute->GetAttributeAsDword(); return 0; }
    if (*pAttribute == "MinDim")        { dwMinDim = pAttribute->GetAttributeAsDword(); return 0; }

    if (*pAttribute == "MaxSeaDistance")
    {
        fMaxSeaDistance = AttributesPointer->GetAttributeAsFloat("MaxSeaDistance");
    }

    return 0;
}

void SEA::CreateTargets()
{
    envMap = rs->CubeTextureCreate(128, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R5G6B5, D3DPOOL_DEFAULT);
    zStencil = rs->DepthSurfaceCreate(128, 128, D3DFMT_D24S8);

}

void SEA::ReleaseTargets()
{
    Mirror_Release();
    mirrorFailed_ = false; // a new device: its target is tried again
    TEXTURE_RELEASE(rs, envMap);
    rs->DepthSurfaceRelease(zStencil);
    zStencil = {};
}

void SEA::LostRender()
{
    ReleaseTargets();
}

void SEA::RestoreRender()
{
    cubeSchedule_.RefreshAll(); // new cube targets hold nothing yet
    CreateTargets();
}
