#include "weather.h"
#include "weather_library.h"
#include "astronomy.h"
#include "core.h"
#include "lightning.h"
#include "rain.h"
#include "sky.h"
#include "sun_glow.h"
#include "math_inlines.h"
#include "storm/render/effects.hpp"
#include "v_data.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

CREATE_CLASS(WEATHER)

CREATE_CLASS(RAIN)

CREATE_CLASS(SUNGLOW)

CREATE_CLASS(LIGHTNING)

CREATE_CLASS(SKY)

CREATE_CLASS(Astronomy)

CREATE_SCRIPTLIBRIARY(WEATHER_LIBRARY)

WEATHER::WEATHER()
{
}

WEATHER::~WEATHER()
{
    CleanUP();
}

void WEATHER::SetDevice()
{
    pRS = static_cast<VRenderer *>(core.GetService("renderer"));
    Assert(pRS);

}

bool WEATHER::Init()
{
    SetDevice();
    SetBeginData();
    data_ = storm::weather::GameEnvironment();
    if (data_)
        sky_ = core.CreateEntity("Sky");
    storm::render::SetEffectsSunPenumbra(data_ && data_->sun_shadows
                                             ? std::optional(data_->sun_shadows->WidestPenumbra())
                                             : std::nullopt);
    // Here, behind the location's loading screen: the sky makes its own layers for a game without cloud files.
    LoadClouds();
    return true;
}

namespace
{
// The seed of the cloud layers the sky makes for a game without its own (fx::CloudLayers::seed): the game's date
// (Environment.date), so one day keeps its sky in every place and a loaded save shows the sky it was saved under.
uint32_t DateSeed()
{
    auto *environment = static_cast<VDATA *>(core.GetScriptVariable("Environment"));
    ATTRIBUTES *root = environment ? environment->GetAClass() : nullptr;
    ATTRIBUTES *date = root ? root->FindAClass(root, "date") : nullptr;
    if (!date || !date->GetAttribute("year") || !date->GetAttribute("month") || !date->GetAttribute("day"))
    {
        spdlog::error("WEATHER: the scripts' Environment.date has no year, month and day: the generated clouds are "
                      "the same every day");
        return 0;
    }
    return (date->GetAttributeAsDword("year") * 12u + date->GetAttributeAsDword("month")) * 31u +
           date->GetAttributeAsDword("day");
}
} // namespace

void WEATHER::LoadClouds()
{
    const storm::scene_data::TexturedClouds *clouds =
        data_ && data_->atmosphere && data_->atmosphere->textured_clouds && data_->atmosphere->textured_clouds->enabled
            ? &*data_->atmosphere->textured_clouds
            : nullptr;
    if (!clouds || std::ranges::all_of(clouds->layer_files, [](const auto &files) { return files.empty(); }))
    {
        storm::render::SetSkyClouds({.seed = DateSeed()});
        return;
    }
    // The atmosphere lists the upper, base and rain layers' files; the sky takes base, upper, rain. Of several files
    // for a layer the first: which one Caribbean Legend draws when is not known.
    std::array<std::filesystem::path, 3> paths;
    constexpr std::array<size_t, 3> kSkyLayer = {1, 0, 2};
    for (size_t i = 0; i < clouds->layer_files.size(); ++i)
        if (!clouds->layer_files[i].empty())
            paths[kSkyLayer[i]] = std::filesystem::path(
                fio->ConvertPathResource(("resource\\textures\\weather\\cloud\\" + clouds->layer_files[i].front()).c_str()));
    storm::render::SetSkyCloudFiles(paths);
}

void WEATHER::SetBeginData()
{
    fFloats[whf_time_counter] = 0.f;
    fFloats[whf_time_speed] = 0.f;
    fUpdateFrequence = 0.f;
}

void WEATHER::Realize(uint32_t Delta_Time)
{
}

void WEATHER::Execute(uint32_t Delta_Time)
{
    const float seconds = static_cast<float>(core.GetDeltaTime()) * 0.001f;
    flash_now_ = flash_.Advance(seconds, fFloats[whf_time_counter]);
    gust_now_ = gusts_.Advance(seconds, state_.rain > 0.0f);
    for (size_t i = 0; i < cloud_turn_.size(); ++i)
        cloud_turn_[i] =
            std::remainder(cloud_turn_[i] + glm::radians(state_.cloud_spin[i]) * seconds, glm::two_pi<float>());
    if (fFloats[whf_time_speed] != 0.f)
    {
        const auto fOldTimer = fFloats[whf_time_counter];
        fFloats[whf_time_counter] += core.GetDeltaTime() * fFloats[whf_time_speed];
        // change of day
        if (fFloats[whf_time_counter] > 24.f)
            fFloats[whf_time_counter] -= 24.f;

        if (static_cast<int32_t>(fFloats[whf_time_counter] * fUpdateFrequence) !=
            static_cast<int32_t>(fOldTimer * fUpdateFrequence))
        {
            core.Event("WeatherTimeUpdate", "f", fFloats[whf_time_counter]);
        }
        // updating date in scripts
    }
    if (data_)
    {
        UpdateEnvironment();
        RaiseHourEvents();
        PlaceSky();
    }
    else
    {
        PushLegacyEnvironment();
    }
}

void WEATHER::Flash(float seconds, storm::environment::LightningFlash::Source source)
{
    // One or two pulses, at random, as Caribbean Legend flashes.
    flash_.Start(seconds, 1 + (std::rand() & 1), source);
}

// The scripts' attributes as the scene environment.
void WEATHER::PushLegacyEnvironment()
{
    storm::environment::LegacyInputs in;
    in.hour = fFloats[whf_time_counter];
    in.light_elevation = light_elevation_;
    in.light_azimuth = light_azimuth_;
    // The sun glow knows whether the hour's light is the moon, and the sizes of its sun and moon sprites at their
    // distance.
    if (const auto *glow = core.GetEntityPointerSafe(core.GetEntityId("sunglow")); glow && glow->AttributesPointer)
    {
        ATTRIBUTES *a = glow->AttributesPointer;
        in.moon = a->GetAttributeAsDword("Moon", 0) != 0;
        if (ATTRIBUTES *g = a->FindAClass(a, "Glow"))
            if (const float dist = g->GetAttributeAsFloat("Dist", 0.0f); dist > 0.0f)
            {
                in.sun_size = g->GetAttributeAsFloat("SunSize", 0.0f) / dist;
                in.moon_size = g->GetAttributeAsFloat("MoonSize", 0.0f) / dist;
            }
    }
    GetColor(whc_sun_color, &in.sun_color);
    GetColor(whc_sun_ambient, &in.ambient);
    GetColor(whc_fog_color, &in.fog_color);
    in.fog = iLongs[whi_fog_enable] != 0;
    in.fog_density = fFloats[whf_fog_density];
    if (const auto rain_id = core.GetEntityId("rain"))
        if (const auto *rain = static_cast<RAIN *>(core.GetEntityPointer(rain_id)))
            in.rain_drops = static_cast<float>(rain->NumDrops());
    if (const auto *sky = static_cast<const SKY *>(core.GetEntityPointerSafe(core.GetEntityId("sky"))))
        in.sky = sky->Cover(in.hour).value_or(storm::environment::LegacySky{});
    in.wind_angle = fFloats[whf_wind_angle];
    in.wind_speed = fFloats[whf_wind_speed];
    state_ = storm::environment::EvaluateLegacy(in);
    // The scripts make WEATHER anew for every place: the drying goes on from the last place outdoors.
    static storm::environment::LegacyWetness wetness;
    state_.wetness = wetness.Update(state_.rain, in.hour);
    ApplyEnvironment();
}

void WEATHER::CleanUP()
{
    StopSounds();
    // The renderer keeps the cloud files' cubes it owns for the next place (made anew, the sky's layers would be
    // generated in between).
    storm::environment::SetPointLightHours(nullptr, 0.0f);
    if (sky_ != invalid_entity)
        core.EraseEntity(sky_);
    pRS->SetRenderState(D3DRS_FOGENABLE, false);
    pRS->LightEnable(0, false);
}


void WEATHER::SetDeviceStates(bool fog, uint32_t fog_color, float fog_density, uint32_t ambient,
                              const glm::vec3 &to_sun, const glm::vec3 &sun_color)
{
    pRS->SetRenderState(D3DRS_FOGENABLE, fog);
    pRS->SetRenderState(D3DRS_FOGCOLOR, fog_color);
    pRS->SetRenderState(D3DRS_FOGDENSITY, *reinterpret_cast<const uint32_t *>(&fog_density));
    pRS->SetRenderState(D3DRS_AMBIENT, ambient);

    D3DLIGHT9 sun{};
    sun.Type = D3DLIGHT_DIRECTIONAL;
    sun.Diffuse = {sun_color.x, sun_color.y, sun_color.z, 1.0f};
    sun.Specular = sun.Diffuse;
    sun.Direction = {-to_sun.x, -to_sun.y, -to_sun.z};
    sun.Range = 100000;
    sun.Attenuation0 = 1;
    sun.Theta = 1;
    sun.Phi = 1;
    pRS->SetLight(0, &sun);
    pRS->LightEnable(0, true);

    pRS->SetRenderState(D3DRS_LIGHTING, false);
}

int32_t WEATHER::GetInt(uint32_t dwCode)
{
    return iLongs[dwCode];
}

uint32_t WEATHER::GetColor(uint32_t dwCode, glm::vec3 *vOut)
{
    vOut->x = static_cast<float>((dwColors[dwCode] >> 0x10) & 0xFF) / 255.0f;
    vOut->y = static_cast<float>((dwColors[dwCode] >> 0x8) & 0xFF) / 255.0f;
    vOut->z = static_cast<float>((dwColors[dwCode]) & 0xFF) / 255.0f;
    return dwColors[dwCode];
}

uint32_t WEATHER::GetColor(uint32_t dwCode)
{
    return dwColors[dwCode];
}

float WEATHER::GetFloat(uint32_t dwCode)
{
    return fFloats[dwCode];
}

void WEATHER::GetVector(uint32_t dwCode, glm::vec3 *vOut)
{
    *vOut = vVectors[dwCode];
}

uint32_t WEATHER::AttributeChanged(ATTRIBUTES *pAttribute)
{
    auto *const pParent = pAttribute->GetParent(); // if (*pAttribute == "Hour")
    if (*pParent == "fog")
    {
        if (*pAttribute == "Enable")
        {
            iLongs[whi_fog_enable] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (*pAttribute == "Start")
        {
            fFloats[whf_fog_start] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Density")
        {
            fFloats[whf_fog_density] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Color")
        {
            dwColors[whc_fog_color] = pAttribute->GetAttributeAsDword();
            return 0;
        }
    }
    if (*pParent == "wind")
    {
        if (*pAttribute == "Angle")
        {
            fFloats[whf_wind_angle] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "Speed")
        {
            fFloats[whf_wind_speed] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        return 0;
    }
    if (*pParent == "sun")
    {
        if (*pAttribute == "Color")
        {
            dwColors[whc_sun_color] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (*pAttribute == "Ambient")
        {
            dwColors[whc_sun_ambient] = pAttribute->GetAttributeAsDword();
            return 0;
        }
        if (*pAttribute == "HeightAngle")
        {
            light_elevation_ = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "AzimuthAngle")
        {
            light_azimuth_ = pAttribute->GetAttributeAsFloat();
            return 0;
        }
    }
    if (*pParent == "time")
    {
        if (*pAttribute == "time")
        {
            fFloats[whf_time_counter] = pAttribute->GetAttributeAsFloat();
            return 0;
        }
        if (*pAttribute == "speed")
        {
            fFloats[whf_time_speed] = pAttribute->GetAttributeAsFloat();
            if (fFloats[whf_time_speed] != 0.f)
                fFloats[whf_time_speed] = 0.001f / fFloats[whf_time_speed];
            return 0;
        }
        if (*pAttribute == "updatefrequence")
        {
            fUpdateFrequence = pAttribute->GetAttributeAsFloat();
            return 0;
        }
    }
    if (*pAttribute == "Location")
    {
        location_ = to_string(pAttribute->GetThisAttr());
        return 0;
    }
    if (*pAttribute == "isDone")
    {
        if (data_)
            UpdateEnvironment();
        else
            PushLegacyEnvironment();
    }
    return 0;
}
