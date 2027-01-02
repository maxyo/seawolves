// WEATHER's scene environment, evaluated from the environment data (scene_environment's README): the scripts give the
// place, the clock and the weather, the data the light, sky and fog.
#include "weather.h"

#include "core.h"
#include "game_profile.hpp"
#include "shared/layers.h"
#include "storm/render/effects.hpp"
#include "sun_glow.h"
#include "v_data.h"
#include "v_sound_service.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

namespace
{
using storm::environment::State;

// The lighting preset of a location that no preset lists (Caribbean Legend takes it by this name).
constexpr std::string_view kUnlistedPlacePreset = "BasePresets";

// What the scripts define under `name`; reported once when they do not.
std::optional<int32_t> Define(const char *name, const std::function<void(const std::string &)> &report)
{
    const std::optional<int32_t> value = core.GetScriptIntegerDefine(name);
    if (!value)
        report(std::string("the scripts define no ") + name);
    return value;
}

// A linear colour as the device's packed gamma-encoded 0xRRGGBB.
uint32_t Packed(const glm::vec3 &linear)
{
    const glm::vec3 g = glm::sqrt(glm::clamp(linear, 0.0f, 1.0f));
    const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(v * 255.0f)); };
    return 0xFF000000u | byte(g.x) << 16 | byte(g.y) << 8 | byte(g.z);
}

// Hours 0..23 of `array` (a script array of references to string arrays) into `rows` from `first`.
bool ReadRows(VDATA *array, size_t first, size_t count, std::array<std::array<std::string, 16>, 25> &rows)
{
    if (!array || !array->IsArray())
        return false;
    for (size_t h = 0; h < count; ++h)
    {
        auto *element = reinterpret_cast<VDATA *>(array->GetArrayElement(static_cast<uint32_t>(h)));
        auto *row = element ? reinterpret_cast<VDATA *>(element->GetVarPointer()) : nullptr;
        if (!row || !row->IsArray())
            return false;
        const uint32_t size = std::min<uint32_t>(row->GetElementsNum(), 16);
        for (uint32_t i = 0; i < size; ++i)
        {
            const char *text = nullptr;
            rows[first + h][i] = row->Get(text, i) && text ? text : "";
        }
    }
    return true;
}
} // namespace

void WEATHER::ReportOnce(const std::string &problem)
{
    if (reported_.insert(problem).second)
        spdlog::error("weather: {}", problem);
}

uint64_t WEATHER::ProcessMessage(MESSAGE &message)
{
    const int32_t code = message.Long();
    if (storm::collidingIdMeaning(storm::gameProfile(), storm::CollidingIdDomain::Message, code) ==
        storm::CollidingIdMeaning::WhrUpdateState)
        ReadWeatherState();
    return 0;
}

bool WEATHER::ReadPipeline()
{
    const auto report = [this](const std::string &problem) { ReportOnce(problem); };
    auto *pipeline = static_cast<VDATA *>(core.GetScriptVariable("WeatherPipeline"));
    if (!pipeline)
    {
        ReportOnce("the scripts have no WeatherPipeline: every stage is processed by default");
        pipeline_ = {};
        return false;
    }
    const auto stage = [&](const char *name) -> std::optional<int32_t> {
        const std::optional<int32_t> index = Define(name, report);
        int32_t value = 0;
        if (!index || !pipeline->Get(value, static_cast<uint32_t>(*index)))
            return std::nullopt;
        return value;
    };
    const std::optional<int32_t> noop = Define("WHR_PROC_NOOP", report), inside = Define("WHR_PROC_INSIDE", report),
                                 sea = Define("WHR_PROC_SEA", report), fix = Define("WHR_PROC_FIX_HOUR", report);
    const auto proc = [&](const char *name) {
        const std::optional<int32_t> value = stage(name);
        using Proc = Pipeline::Proc;
        if (!value)
            return Proc::Default;
        return *value == noop     ? Proc::Noop
               : *value == inside ? Proc::Inside
               : *value == sea    ? Proc::Sea
               : *value == fix    ? Proc::FixHour
                                  : Proc::Default;
    };
    pipeline_.lum_pos = proc("WHR_SEC_LUM_POS");
    pipeline_.wind = proc("WHR_SEC_WIND");
    pipeline_.rain_render = proc("WHR_SEC_RAIN_RENDER");
    pipeline_.lighting = proc("WHR_SEC_LIGHTING");
    pipeline_.fixed_hour = static_cast<float>(stage("WHR_SEC_PARAM").value_or(0));
    // The scripts set it with the pipeline. A jail or a cave has no wind and no rain (Noop) but is indoors.
    int32_t inside_place = 0;
    auto *flag = static_cast<VDATA *>(core.GetScriptVariable("bWhrInside"));
    if (!flag || !flag->Get(inside_place))
        ReportOnce("the scripts have no bWhrInside: every place takes the outdoor camera");
    pipeline_.inside = inside_place != 0;
    return true;
}

void WEATHER::ReadWeatherState()
{
    const auto report = [this](const std::string &problem) { ReportOnce(problem); };
    ReadPipeline();
    std::array<std::array<std::string, 16>, 25> rows;
    const bool read = ReadRows(static_cast<VDATA *>(core.GetScriptVariable("WeatherState")), 0, 24, rows) &&
                      ReadRows(static_cast<VDATA *>(core.GetScriptVariable("WeatherStateNext")), 24, 1, rows);
    const auto field = [&](const char *name) { return Define(name, report).value_or(-1); };
    const storm::environment::WeatherFields fields{field("WS_CLOUD_DENSITY"),  field("WS_PRESET_NAME"),
                                                   field("WS_RAIN_INTENSITY"), field("WS_RAIN_ENABLE"),
                                                   field("WS_STORM_ENABLE"),   field("WS_TORNADO_ENABLE"),
                                                   field("WS_RAINBOW_ENABLE"), field("WS_LIGHTNING_ENABLE")};
    const auto in_row = [](int index) { return index >= 0 && index < 16; };
    if (!read || !in_row(fields.cloud_density) || !in_row(fields.preset) || !in_row(fields.rain_intensity) ||
        !in_row(fields.rain) || !in_row(fields.storm) || !in_row(fields.tornado) || !in_row(fields.rainbow) ||
        !in_row(fields.lightning))
    {
        ReportOnce("the scripts' WeatherState / WeatherStateNext cannot be read: no weather of the day");
        day_.reset();
    }
    else
    {
        float pre_rain = 0.0f;
        if (auto *value = static_cast<VDATA *>(core.GetScriptVariable("fWhrPreRain")))
            value->Get(pre_rain);
        day_ = storm::environment::ParseWeatherDay(rows, fields, pre_rain, report);
    }
    BuildTable();
}

void WEATHER::ReadLock()
{
    ATTRIBUTES *lock = AttributesPointer ? AttributesPointer->FindAClass(AttributesPointer, "Lock") : nullptr;
    const char *hour = lock ? static_cast<const char *>(lock->GetAttribute("Hour")) : nullptr;
    const char *look = lock ? static_cast<const char *>(lock->GetAttribute("Look")) : nullptr;
    lock_hour_ = hour && *hour ? std::optional(lock->GetAttributeAsFloat("Hour")) : std::nullopt;
    lock_look_ = look ? look : "";
    storm_ = AttributesPointer && AttributesPointer->GetAttributeAsDword("Storm", 0) != 0;
    table_stale_ = true;
}

storm::environment::RainNow WEATHER::RainFallingNow()
{
    storm::environment::RainNow now;
    float drops = 0.0f;
    if (const auto rain_id = core.GetEntityId("rain"))
        if (const auto *rain = static_cast<RAIN *>(core.GetEntityPointer(rain_id)))
            drops = static_cast<float>(rain->NumDrops());
    // The scripts' day rains fall with 2000..5000 drops: a full rain at 5000. A storm is the scripts' weather's own
    // (Weather.Storm), full whether or not its rain falls (the players' option turns the rain off).
    now.storm = storm_ ? 1.0f : 0.0f;
    now.rain = std::max(std::min(drops / 5000.0f, 1.0f), now.storm);
    const bool sea = pipeline_.lighting == Pipeline::Proc::Sea;
    const auto light = [&](const std::string &name) {
        const storm::environment::Hours *hours = sea ? data_->Rain(name + "_sea") : nullptr;
        if (!hours)
            hours = data_->Rain(name);
        if (!hours)
            ReportOnce("no rain preset " + name);
        return hours;
    };
    if (now.rain > 0.0f)
        now.rain_light = light("rain");
    if (now.storm > 0.0f)
        now.storm_light = light("storm");
    return now;
}

std::string WEATHER::PlaceId() const
{
    // The loaded location's id (a clone's the id of the location it copies: clonedLocationMeta.locationId), else the
    // place the scripts gave (the main menu's location is not the hero's).
    if (const auto id = core.GetEntityId("location"))
        if (const auto *location = core.GetEntityPointerSafe(id); location && location->AttributesPointer)
        {
            ATTRIBUTES *a = location->AttributesPointer;
            if (ATTRIBUTES *meta = a->FindAClass(a, "clonedLocationMeta"))
                if (const char *source = meta->GetAttribute("locationId"); source && *source)
                    return source;
            if (const char *name = a->GetAttribute("id"); name && *name)
                return name;
        }
    return location_;
}

void WEATHER::BuildTable()
{
    using Proc = Pipeline::Proc;
    table_.reset();
    table_stale_ = false;
    place_ = nullptr;
    built_place_ = PlaceId();
    if (pipeline_.lighting == Proc::Noop)
        return;
    const bool sea = pipeline_.lighting == Proc::Sea;
    // The preset a locked weather names, else at sea the sea's, else the one that lists the place, else (as Caribbean
    // Legend) BasePresets.
    if (!lock_look_.empty() && !(place_ = data_->Named(lock_look_)))
        ReportOnce("no lighting preset is named " + lock_look_ + " (the scripts' locked weather)");
    if (!place_)
        place_ = sea ? data_->Named("Sea") : data_->ForLocation(built_place_);
    if (!place_ && !sea)
        place_ = data_->Named(kUnlistedPlacePreset);
    if (!place_)
    {
        ReportOnce(sea ? std::string("no lighting preset is named Sea")
                       : "no lighting preset lists location '" + built_place_ + "' and none is named " +
                             std::string(kUnlistedPlacePreset) + ": its light is the time of day's");
        return;
    }
    const bool rain = pipeline_.rain_render != Proc::Noop && pipeline_.rain_render != Proc::Inside;
    table_ = storm::environment::BuildHourTable(
        place_->hours, day_ ? &*day_ : nullptr, sea, rain, [this](const std::string &name) {
            const storm::environment::Hours *hours = data_->Rain(name);
            // A rain without a sea variant lights the sea with its own preset: the game's data is made so (Caribbean
            // Legend ships rain_1..3_sea and no rain_4_sea), not a fault.
            if (!hours && name.ends_with("_sea"))
            {
                if (reported_.insert(name).second)
                    spdlog::info("weather: rain preset {} has no sea variant: its own preset lights the sea",
                                 name.substr(0, name.size() - 4));
            }
            else if (!hours)
                ReportOnce("no rain preset " + name);
            return hours;
        });
}

std::optional<storm::scene_data::Fog> WEATHER::HourFog() const
{
    if (!table_)
        return std::nullopt;
    const int hour = static_cast<int>(fFloats[whf_time_counter]) % 24;
    return table_->hours[static_cast<size_t>(std::max(hour, 0))].fog;
}

void WEATHER::UpdateEnvironment()
{
    using Proc = Pipeline::Proc;
    if (!scripts_pipeline_)
    {
        // Scripts without a WeatherPipeline: the sea where no location is loaded; a locked weather's hour.
        const Proc lighting = core.GetEntityId("location") ? Proc::Default : Proc::Sea;
        table_stale_ = table_stale_ || lighting != pipeline_.lighting;
        pipeline_.lighting = lighting;
        pipeline_.lum_pos = lock_hour_ ? Proc::FixHour : Proc::Default;
        pipeline_.fixed_hour = lock_hour_.value_or(0.0f);
    }
    if (table_stale_ || (pipeline_.lighting != Proc::Sea && PlaceId() != built_place_))
        BuildTable();
    const float clock = fFloats[whf_time_counter];
    // The open sea has an atmosphere of its own where the game's data gives one, not a shore or a deck that is a
    // location; the main menu by the game (EnvironmentData::menu_open_sea).
    const bool menu = static_cast<bool>(core.GetEntityId("InterfaceBackScene"));
    const bool open_sea =
        data_->open_sea && (menu ? data_->menu_open_sea : core.GetEntityId("sea") && !core.GetEntityId("location"));
    const auto &atmosphere = open_sea ? data_->open_sea : data_->atmosphere;
    storm::environment::Inputs in{open_sea && data_->open_sea->time_of_day ? *data_->open_sea->time_of_day
                                                                           : data_->time_of_day};
    in.atmosphere = atmosphere ? &*atmosphere : nullptr;
    if (open_sea && !menu)
        in.sun_arc = storm::environment::kOpenSeaSun;
    in.camera = data_->camera ? &*data_->camera : nullptr;
    in.shading = data_->shading;
    in.table = table_ ? &*table_ : nullptr;
    in.weather = day_ ? &*day_ : nullptr;
    const storm::environment::RainNow rain = scripts_rows_ ? storm::environment::RainNow{} : RainFallingNow();
    in.rain_now = scripts_rows_ ? nullptr : &rain;
    in.hour = pipeline_.lum_pos == Proc::FixHour ? pipeline_.fixed_hour : clock;
    if (menu && data_->menu)
    {
        in.hour = data_->menu->hour;
        in.sun_arc = {data_->menu->sun_height, data_->menu->sun_azimuth};
    }
    // Indoors by the scripts' word is a type of place (its wind, rain and camera), and quests give it to open decks:
    // where one walks under the open sky the sky lights it as any deck. The game's engine draws its sky everywhere:
    // the windows and gun ports of an interior show it, and the sea below them mirrors it.
    in.sky = (pipeline_.wind != Proc::Inside && pipeline_.rain_render != Proc::Inside) ||
             storm::render::LocationIsOutdoors();
    in.sky_behind = true;
    in.inside = pipeline_.inside;
    in.sea = pipeline_.lighting == Proc::Sea;
    in.wind_speed = fFloats[whf_wind_speed];
    in.wind_dir = {std::sin(fFloats[whf_wind_angle]), std::cos(fFloats[whf_wind_angle])};
    if (const auto id = core.GetEntityId("sunglow"))
        if (const auto *glow = static_cast<SUNGLOW *>(core.GetEntityPointer(id)))
            in.disc_sizes = glow->DiscSizes();
    in.ambient_light = !place_ || place_->ambient_light;
    state_ = storm::environment::Evaluate(in);
    if (!scripts_rows_)
    {
        // The scripts make WEATHER anew for every place: the drying goes on from the last place outdoors.
        static storm::environment::RainWetness wetness;
        state_.wetness = wetness.Update(state_.rain, state_.hour);
    }
    state_.wind_dir = {std::sin(fFloats[whf_wind_angle]), std::cos(fFloats[whf_wind_angle])};
    state_.wind_speed = fFloats[whf_wind_speed];
    ApplyEnvironment();
    UpdateSounds();
}

void WEATHER::UpdateSounds()
{
    auto *sound = static_cast<VSoundService *>(core.GetService("SoundService"));
    if (!sound)
        return;
    using Proc = Pipeline::Proc;
    using storm::weather::SoundPlace;
    const bool sea = pipeline_.lighting == Proc::Sea;
    const auto place = [sea](Proc proc) {
        return proc == Proc::Noop     ? SoundPlace::None
               : proc == Proc::Inside ? SoundPlace::Inside
               : sea                  ? SoundPlace::Sea
                                      : SoundPlace::Land;
    };
    const auto wanted = storm::weather::DecideWeatherSounds(place(pipeline_.wind), place(pipeline_.rain_render),
                                                            state_.wind_speed, state_.rain);
    // Starts, swaps or stops a loop; sets its parameters every frame. Only events the game's banks hold play: the
    // games without them keep the sounds their scripts start.
    const auto follow = [&](SoundLoopState &loop, const std::optional<storm::weather::SoundLoop> &want) {
        const std::string event = want && sound->HasEvent(want->event.c_str()) ? want->event : std::string();
        if (event != loop.event)
        {
            if (loop.id)
                sound->EventStop(loop.id, 1000);
            loop = {event, event.empty() ? 0u : sound->EventPlay(event.c_str(), nullptr, 1000, 1.0f)};
        }
        if (loop.id && want)
        {
            sound->EventSetParameter(loop.id, "Inside", want->inside);
            sound->EventSetParameter(loop.id, want->parameter.c_str(), want->value);
        }
    };
    follow(wind_sound_, wanted.wind);
    follow(rain_sound_, wanted.rain);
    follow(thunder_sound_, wanted.thunder
                               ? std::optional<storm::weather::SoundLoop>(storm::weather::SoundLoop{
                                     "Weather/WTR_Thunder", wanted.rain->inside, "RainIntensity", wanted.rain->value})
                               : std::nullopt);
}

void WEATHER::StopSounds()
{
    auto *sound = static_cast<VSoundService *>(core.GetService("SoundService"));
    for (SoundLoopState *loop : {&wind_sound_, &rain_sound_, &thunder_sound_})
    {
        if (sound && loop->id)
            sound->EventStop(loop->id, 500);
        *loop = {};
    }
}

void WEATHER::ApplyEnvironment()
{
    state_.cloud_turn = cloud_turn_;
    for (size_t i = 0; i < cloud_shift_.size(); ++i)
        state_.cloud_shift[i] = glm::vec2(cloud_shift_[i]);
    state_.cloud_shade_shift = cloud_shade_shift_;
    storm::environment::ApplyFlash(state_, flash_now_);
    state_.wind_gust = gust_now_;
    storm::render::SetSceneEnvironment(state_);
    storm::environment::SetPointLightHours(place_ ? &place_->point_light_hours : nullptr, state_.hour);
    // The sun glow and the others that ask WEATHER where the light stands.
    vVectors[whv_sun_pos] = state_.light_dir * 5000.0f;
    fFloats[whf_sun_height_angle] = std::asin(std::clamp(state_.light_dir.y, -1.0f, 1.0f));
    fFloats[whf_sun_azimuth_angle] = std::atan2(-state_.light_dir.z, state_.light_dir.x);

    // The fog colour through the exposure, its colours stopping at 1 (the material programs fog with it too).
    glm::vec3 fog = storm::environment::DisplayLight(
        state_.fog_from_horizon ? storm::render::SkyHorizon()
                                : storm::environment::DisplayLight(state_.fog_color, state_.exposure) +
                                      storm::render::SkyMean() * state_.fog_sky_tint,
        1.0f);
    fog = glm::mix(fog, glm::vec3(glm::dot(fog, glm::vec3(0.2126f, 0.7152f, 0.0722f))), state_.fog_grey);
    // A fog that thins with height reaches the device at the eye's density (the renderer's aerial fog lays it out).
    float density = state_.fog_density;
    if (state_.fog_layer > 0.0f)
    {
        glm::vec3 eye, angles;
        float fov;
        pRS->GetCamera(eye, angles, fov);
        density *= std::exp(-std::max(eye.y - state_.fog_base, 0.0f) / state_.fog_layer);
    }
    // The lights of the fixed-function device in scene units, their colours stopping at 1: its draws into the scene
    // picture get the exposure where they are written (the renderer's fx_scene_out.sh). The scripts' weather has an
    // exposure of 1.
    SetDeviceStates(density > 0.0f, Packed(fog), density,
                    Packed(storm::environment::DisplayLight(storm::render::SceneAmbient(), 1.0f)), state_.light_dir,
                    glm::sqrt(storm::environment::DisplayLight(state_.light_color, 1.0f)));
}

void WEATHER::RaiseHourEvents()
{
    // The scripts start and stop lightning and tornadoes when the hour's weather changes.
    if (const int hour = static_cast<int>(state_.hour); hour != event_hour_ && day_)
    {
        event_hour_ = hour;
        if (state_.lightning != lightning_)
            core.Event("Whr_Lightning", "l", static_cast<int32_t>(state_.lightning));
        if (state_.tornado != tornado_)
            core.Event("Whr_Tornado", "l", static_cast<int32_t>(state_.tornado));
        lightning_ = state_.lightning;
        tornado_ = state_.tornado;
    }
}

void WEATHER::PlaceSky()
{
    // Before the scene's own draws, where the scripts of other games place theirs; the sea's reflection draws it first.
    constexpr priority_t kSkyRealize = 3, kSkyReflection = 1;
    if (sky_ == invalid_entity)
        return;
    const auto contains = [](layer_index_t layer, entid_t id) {
        const auto &ids = core.GetEntityIds(layer);
        return std::ranges::find(ids, id) != ids.end();
    };
    for (const layer_index_t layer : {layer_index_t{REALIZE}, layer_index_t{SEA_REALIZE}})
    {
        const bool weather = contains(layer, GetId()), sky = contains(layer, sky_);
        if (weather && !sky)
            core.AddToLayer(layer, sky_, kSkyRealize);
        else if (!weather && sky)
            core.RemoveFromLayer(layer, sky_);
    }
    if (!contains(layer_index_t{SEA_REFLECTION}, sky_))
        core.AddToLayer(layer_index_t{SEA_REFLECTION}, sky_, kSkyReflection);
}
