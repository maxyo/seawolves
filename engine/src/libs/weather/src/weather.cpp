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

std::array<glm::dvec2, 3> WEATHER::cloud_shift_{};
glm::dvec2 WEATHER::cloud_shade_shift_{};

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
    data_ = &storm::weather::GameEnvironment();
    scripts_pipeline_ = core.GetScriptVariable("WeatherPipeline") != nullptr;
    scripts_rows_ = core.GetScriptVariable("WeatherState") != nullptr;
    sky_ = core.CreateEntity("Sky");
    if (auto *sky = static_cast<SKY *>(core.GetEntityPointer(sky_)))
        sky->Draw();
    storm::render::SetEffectsSunPenumbra(data_->sun_shadows ? std::optional(data_->sun_shadows->WidestPenumbra())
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
        storm::environment::CloudFiles(data_->atmosphere ? &*data_->atmosphere : nullptr);
    if (!clouds)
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
    for (size_t i = 0; i < cloud_shift_.size(); ++i)
        cloud_shift_[i] += glm::dvec2(state_.cloud_drift[i]) * static_cast<double>(seconds);
    cloud_shade_shift_ += glm::dvec2(state_.cloud_shade_drift) * static_cast<double>(seconds);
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
    UpdateEnvironment();
    RaiseHourEvents();
    PlaceSky();
}

void WEATHER::Flash(float seconds, storm::environment::LightningFlash::Source source)
{
    // One or two pulses, at random, as Caribbean Legend flashes.
    flash_.Start(seconds, 1 + (std::rand() & 1), source);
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
    auto *const pParent = pAttribute->GetParent();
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
        ReadLock();
        UpdateEnvironment();
    }
    return 0;
}
