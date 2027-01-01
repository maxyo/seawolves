#include "effects.hpp"
#include "storm/effects/lit_effects.hpp"

#include "effect_messages.hpp"

#include "core.h"
#include "message.h"
#include "preload.hpp"
#include "renderer.h"
#include "shared/layers.h"
#include "shared/messages.h"
#include "storm_glm.h"
#include "storm/environment/point_lights.hpp"
#include "v_data.h"
#include "v_file_service.h"

#include <spdlog/spdlog.h>

#include <chrono>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace efk = storm::render::effekseer;

namespace storm::effects
{
namespace
{
// At sea: the place the scripts give the game's own particles (Program/particles.c).
constexpr priority_t kSeaRealizePriority = 65536;

std::optional<std::vector<uint8_t>> ReadGameFile(const std::string &path)
{
    char *data = nullptr;
    uint32_t size = 0;
    if (!fio->LoadFile(path.c_str(), &data, &size))
        return std::nullopt;
    const std::unique_ptr<char[]> owned(data);
    return std::vector<uint8_t>(data, data + size);
}

void SetFloat(MESSAGE &message, float value)
{
    VDATA *variable = message.ScriptVariablePointer();
    if (!variable)
        throw std::runtime_error("Effects: a message wants a float variable it was not given");
    variable->Set(value);
}

uint64_t Handle(efk::InstanceId instance)
{
    return static_cast<uint64_t>(static_cast<int64_t>(instance)); // the scripts' INVALID_EFF_HANDLE is -1
}

std::unordered_map<std::string, preload::Cost> g_costs; // of each effect built so far

// Before the first time: its textures' size is not known, and it takes some milliseconds.
preload::Cost CostOf(const std::string &path)
{
    const auto known = g_costs.find(path);
    return known == g_costs.end() ? preload::Cost{0, 10} : known->second;
}

// The effect, built if it was not; once built it stays (effekseer.hpp LoadEffect). 0: it cannot be read, logged.
efk::EffectId Ready(const std::string &path)
{
    if (const efk::EffectId built = efk::FindEffect(path))
        return built;
    const auto started = std::chrono::steady_clock::now();
    const uint64_t held = efk::GetStats().texture_bytes;
    const efk::EffectId effect = efk::LoadEffect(path);
    const std::chrono::duration<float, std::milli> took = std::chrono::steady_clock::now() - started;
    if (effect)
    {
        const preload::Cost cost{efk::GetStats().texture_bytes - held, took.count()};
        g_costs[path] = cost;
        preload::Read(preload::Kind::Effect, path, cost);
    }
    return effect;
}

std::set<std::string> g_idle; // prepared, not played since

efk::EffectId ToPlay(const std::string &path)
{
    g_idle.erase(path);
    preload::Used(preload::Kind::Effect, path);
    return Ready(path);
}

class Ahead final : public preload::Provider
{
  public:
    Ahead()
    {
        preload::Register(preload::Kind::Effect, this);
    }
    std::vector<Found> Find(std::string_view prefix) override
    {
        std::vector<Found> found;
        for (const EffectEntry *entry : Table().EffekseerWithPrefix(prefix))
            found.push_back({entry->EffectPath(), CostOf(entry->EffectPath())});
        return found;
    }
    bool Prepare(const std::string &path) override
    {
        if (efk::FindEffect(path))
            return true;
        g_idle.insert(path);
        return Ready(path) != 0;
    }
    void Release() override
    {
        for (const std::string &path : g_idle)
            if (const efk::EffectId effect = efk::FindEffect(path)) // the scripts may have unloaded it
                efk::UnloadEffect(effect);
        g_idle.clear();
    }
} g_ahead;
} // namespace

const EffectTable &Table()
{
    static const EffectTable table = [] {
        const std::optional<std::vector<uint8_t>> json = ReadGameFile(std::string(kEffectTableFile));
        if (!json)
        {
            spdlog::error("Effects: {} cannot be read: no effect id is known", kEffectTableFile);
            return EffectTable{};
        }
        EffectTable parsed =
            ParseEffectTable(std::string_view(reinterpret_cast<const char *>(json->data()), json->size()));
        for (const std::string &error : parsed.errors)
            spdlog::error("Effects: {}: {}", kEffectTableFile, error);
        spdlog::info("Effects: {} effect ids", parsed.entries.size());
        return parsed;
    }();
    return table;
}

float EffectFrames(uint32_t real_ms, float time_scale)
{
    if (!(time_scale > 0.0f))
        return 0.0f;
    return std::min(std::min(static_cast<float>(real_ms), 100.0f) * 0.1f * time_scale, 25.0f);
}

namespace
{
// The effects played while the particles entity captures what a location creates (Program/locations/particles.c
// CreateParticles: chimneys, fires, torches); it has them stopped when the day turns to night or back and the
// scripts make them again (MSG_EFFECT_SET_CAPTURE, MSG_EFFECT_STOP_CAPTURED).
struct Capture
{
    bool on = false;
    std::vector<efk::InstanceId> played;
};
Capture g_capture;

efk::InstanceId Noted(efk::InstanceId instance)
{
    if (instance != efk::kNoInstance && g_capture.on)
        g_capture.played.push_back(instance);
    return instance;
}
} // namespace

efk::InstanceId PlayEntry(const EffectEntry &entry, const efk::Vec3 &position, const efk::Vec3 &angles,
                          const efk::Vec3 &scale, int32_t start_frame)
{
    const efk::EffectId effect = ToPlay(entry.EffectPath());
    if (effect == 0)
        return efk::kNoInstance; // logged by the loader
    const efk::InstanceId instance = efk::Play(effect, position, angles, scale, start_frame);
    efk::SetSpeed(instance, entry.speed);
    return Noted(instance);
}
} // namespace storm::effects

Effects::~Effects()
{
    efk::StopAll();
}

bool Effects::Init()
{
    renderer_ = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!renderer_)
        throw std::runtime_error("Effects: no renderer service");
    efk::SetFileReader(storm::effects::ReadGameFile);
    const storm::effects::SmokeLighting &smoke = storm::effects::Table().smoke_lighting;
    efk::SetNightAmbient(smoke.night_ambient_scale, smoke.files);
    // The scripts create the entity without layers. The land and sea pairs are never active together.
    core.AddToLayer(EXECUTE, GetId(), 0);
    core.AddToLayer(SEA_EXECUTE, GetId(), 0);
    // On land with the particle systems, after every model: an interior's shell draws at level 65538 and would
    // cover a flame drawn before it.
    core.AddToLayer(REALIZE, GetId(), PARTICLES_REALIZE_PRIORITY);
    core.AddToLayer(SEA_REALIZE, GetId(), storm::effects::kSeaRealizePriority);
    return true;
}

namespace storm::effects
{
namespace
{
struct LightGroupTie
{
    std::string group;
    bool lit = true;
};
std::unordered_map<efk::InstanceId, LightGroupTie> g_ties;

void ShowLit(efk::InstanceId instance, bool lit)
{
    efk::SetShown(instance, lit);
    efk::SetPaused(instance, !lit);
}

// Once a frame: the tied effects follow their groups; a finished effect's tie goes.
void FollowLightGroups()
{
    for (auto it = g_ties.begin(); it != g_ties.end();)
    {
        if (!efk::Exists(it->first))
        {
            it = g_ties.erase(it);
            continue;
        }
        if (const bool lit = environment::PointLightGroupLit(it->second.group); lit != it->second.lit)
        {
            it->second.lit = lit;
            ShowLit(it->first, lit);
        }
        ++it;
    }
}
} // namespace

void SetCapture(bool on)
{
    // A new capture forgets the last one's effects without stopping them.
    if (on)
        g_capture.played.clear();
    g_capture.on = on;
}

void StopCaptured()
{
    for (const efk::InstanceId instance : g_capture.played)
        if (efk::Exists(instance))
        {
            g_ties.erase(instance);
            efk::Stop(instance);
        }
    g_capture.played.clear();
}

void TieToLightGroup(efk::InstanceId instance, std::string group)
{
    if (!efk::Exists(instance))
    {
        spdlog::error("SetEffectPointLightGroup: effect {} is not playing", instance);
        return;
    }
    if (group.empty())
    {
        g_ties.erase(instance);
        ShowLit(instance, true);
        return;
    }
    const bool lit = environment::PointLightGroupLit(group);
    g_ties[instance] = {std::move(group), lit};
    ShowLit(instance, lit);
}

efk::InstanceId PlayLitEffect(std::string_view id, const efk::Vec3 &position, std::string group)
{
    const EffectEntry *entry = Table().Find(id);
    if (!entry || entry->kind != EffectEntry::Kind::Effekseer)
    {
        spdlog::error("Effects: '{}': {}", id,
                      entry ? "a particle system, not an Effekseer effect" : "no such id in effects.json");
        return efk::kNoInstance;
    }
    const efk::InstanceId instance = PlayEntry(*entry, position);
    if (instance != efk::kNoInstance)
        TieToLightGroup(instance, std::move(group));
    return instance;
}
} // namespace storm::effects

void Effects::ProcessStage(Stage stage, uint32_t delta)
{
    if (stage == Stage::execute)
    {
        storm::effects::FollowLightGroups();
        efk::Update(storm::effects::EffectFrames(core.GetRDeltaTime(), core.GetTimeScale()),
                    static_cast<float>(delta) * 0.001f);
    }
    else if (stage == Stage::realize)
    {
        glm::mat4 view, projection;
        renderer_->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
        renderer_->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(projection));
        efk::Draw(&view[0][0], &projection[0][0]);
    }
}

uint64_t Effects::ProcessMessage(MESSAGE &message)
{
    using storm::effects::Placement;
    using storm::effects::Table;
    const int32_t code = message.Long();
    switch (code)
    {
    case MSG_EFFECT_PLAY: {
        const std::string id = message.String();
        const std::optional<Placement> placement = storm::effects::ReadPlacement(message);
        if (!placement)
        {
            spdlog::error("Effects: MSG_EFFECT_PLAY '{}': format {} is not lsfff[fff[fff[l]]]", id,
                          message.GetFormat());
            return storm::effects::Handle(efk::kNoInstance);
        }
        const storm::effects::EffectEntry *entry = Table().Find(id);
        if (!entry || entry->kind != storm::effects::EffectEntry::Kind::Effekseer)
        {
            spdlog::error("Effects: MSG_EFFECT_PLAY '{}': {}", id,
                          entry ? "a particle system, not an Effekseer effect" : "no such id in effects.json");
            return storm::effects::Handle(efk::kNoInstance);
        }
        return storm::effects::Handle(storm::effects::PlayEntry(*entry, placement->position, placement->angles,
                                                                placement->scale, placement->start_frame));
    }
    case MSG_EFFECT_PLAY_FILE: {
        const std::string path = message.String();
        const std::optional<Placement> placement = storm::effects::ReadPlacement(message);
        if (!placement)
        {
            spdlog::error("Effects: MSG_EFFECT_PLAY_FILE '{}': format {} is not lsfff[fff[fff[l]]]", path,
                          message.GetFormat());
            return storm::effects::Handle(efk::kNoInstance);
        }
        const efk::EffectId effect = storm::effects::ToPlay(path);
        return storm::effects::Handle(storm::effects::Noted(
            effect ? efk::Play(effect, placement->position, placement->angles, placement->scale, placement->start_frame)
                   : efk::kNoInstance));
    }
    case MSG_EFFECT_SET_CAPTURE:
        storm::effects::SetCapture(message.Long() != 0);
        return 0;
    case MSG_EFFECT_STOP_CAPTURED:
        storm::effects::StopCaptured();
        return 0;
    case MSG_EFFECT_DELETE:
        efk::Stop(message.Long());
        return 0;
    case MSG_EFFECT_DELETE_ALL:
        efk::StopAll();
        return 0;
    case MSG_EFFECT_STOP_ROOT:
        efk::StopRoot(message.Long());
        return 0;
    case MSG_EFFECT_SET_PARAMETER: {
        const int32_t instance = message.Long();
        const int32_t index = message.Long();
        efk::SetDynamicInput(instance, index, message.Float());
        return 0;
    }
    case MSG_EFFECT_GET_PARAMETER: {
        const int32_t instance = message.Long();
        const int32_t index = message.Long();
        storm::effects::SetFloat(message, efk::GetDynamicInput(instance, index));
        return 0;
    }
    case MSG_EFFECT_SEND_TRIGGER: {
        const int32_t instance = message.Long();
        efk::SendTrigger(instance, message.Long());
        return 0;
    }
    case MSG_EFFECT_IS_PLAYING:
        return efk::Exists(message.Long()) ? 1 : 0;
    case MSG_EFFECT_PAUSE: {
        const int32_t instance = message.Long();
        efk::SetPaused(instance, message.Long() != 0);
        return 0;
    }
    case MSG_EFFECT_PAUSE_ALL:
        efk::SetPausedAll(message.Long() != 0);
        return 0;
    case MSG_EFFECT_UPDATE_POS: {
        const int32_t instance = message.Long();
        efk::SetLocation(instance, storm::effects::ReadVec3(message));
        return 0;
    }
    case MSG_EFFECT_ADD_SHIFT: {
        const int32_t instance = message.Long();
        efk::AddLocation(instance, storm::effects::ReadVec3(message));
        return 0;
    }
    case MSG_EFFECT_GET_POS: {
        const efk::Vec3 position = efk::GetLocation(message.Long());
        storm::effects::SetFloat(message, position.x);
        storm::effects::SetFloat(message, position.y);
        storm::effects::SetFloat(message, position.z);
        return 0;
    }
    case MSG_EFFECT_UPDATE_ROT: {
        const int32_t instance = message.Long();
        efk::SetRotation(instance, storm::effects::ReadVec3(message));
        return 0;
    }
    case MSG_EFFECT_SET_TARGET_POS: {
        const int32_t instance = message.Long();
        efk::SetTargetLocation(instance, storm::effects::ReadVec3(message));
        return 0;
    }
    case MSG_EFFECT_SET_SCALE: {
        const int32_t instance = message.Long();
        efk::SetScale(instance, storm::effects::ReadVec3(message));
        return 0;
    }
    case MSG_EFFECT_SET_SPEED: {
        const int32_t instance = message.Long();
        efk::SetSpeed(instance, message.Float());
        return 0;
    }
    case MSG_EFFECT_GET_SPEED:
        storm::effects::SetFloat(message, efk::GetSpeed(message.Long()));
        return 0;
    case MSG_EFFECT_SET_COLOR: {
        const int32_t instance = message.Long();
        const auto argb = static_cast<uint32_t>(message.Long());
        efk::SetColor(instance, static_cast<uint8_t>(argb >> 16), static_cast<uint8_t>(argb >> 8),
                      static_cast<uint8_t>(argb), static_cast<uint8_t>(argb >> 24));
        return 0;
    }
    default:
        spdlog::error("Effects: message {} is not handled", code);
        return 0;
    }
}
