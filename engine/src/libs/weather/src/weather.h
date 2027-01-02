#pragma once

#include "environment_data.hpp"
#include "storm/environment/evaluate.hpp"
#include "rain.h"
#include "sky.h"
#include "weather_base.h"
#include "typedef.h"
#include "weather_sounds.hpp"

#include <set>

class WEATHER : public WEATHER_BASE
{
  private:
    VRenderer *pRS = nullptr;

    // Zero until the scripts set them (Execute reads them every frame; not every script set gives every one)
    float fFloats[MAX_FLOAT_PARAMS]{};
    int32_t iLongs[MAX_LONG_PARAMS]{};
    uint32_t dwColors[MAX_COLOR_PARAMS]{};
    glm::vec3 vVectors[MAX_VECTORS_PARAMS]{};
    char *pStrings[MAX_STRINGS_PARAMS]{};

    // timer data
    float fUpdateFrequence;

    // How the place processes the weather: the scripts' WeatherPipeline where they give one (ReadPipeline), else the
    // place (the sea where no location is loaded) and a weather the scripts lock (ReadLock).
    struct Pipeline
    {
        enum class Proc
        {
            Noop,
            Default,
            Inside,
            Sea,
            FixHour
        };
        Proc lum_pos = Proc::Default, wind = Proc::Default, rain_render = Proc::Default, lighting = Proc::Default;
        float fixed_hour = 0.0f;
        bool inside = false; // the place is indoors by the scripts' own word (bWhrInside), whatever its wind and rain
    };
    const storm::weather::EnvironmentData *data_ = nullptr; // GameEnvironment()
    std::string location_;    // Weather.Location
    std::string built_place_; // the place the hour table was built for
    Pipeline pipeline_;
    // The scripts keep a WeatherPipeline / the weather rows of the day (WeatherState); without rows the rain is the
    // rain entity's as it falls (RainFallingNow).
    bool scripts_pipeline_ = false, scripts_rows_ = false;
    // A weather the scripts lock (Weather.Lock): the hour it stands for, or the preset of its name.
    std::optional<float> lock_hour_;
    std::string lock_look_;
    bool storm_ = false; // Weather.Storm: the scripts' weather is a storm
    bool table_stale_ = true; // the hour table is built again before the next evaluation
    std::optional<storm::environment::WeatherDay> day_;
    const storm::weather::PlacePreset *place_ = nullptr;
    std::optional<storm::environment::HourTable> table_;
    storm::environment::State state_;
    storm::environment::LightningFlash flash_;
    float flash_now_ = 1.0f; // the flash's multiplier this frame
    storm::environment::WindGusts gusts_;
    float gust_now_ = 1.0f; // the gusts' gain this frame
    std::array<float, 3> cloud_turn_{}; // radians the textured cloud layers have turned (upper, base, rain)
    // Metres the generated cloud layers have drifted (upper, base, rain) since the game started, not since this place:
    // the sky keeps its layers, and where it made them, from one place to the next (fx::Sky), so the count runs on
    // across places. Doubles: hours of play add up to hundreds of kilometres, where a float's step is a large share
    // of one frame's drift.
    static std::array<glm::dvec2, 3> cloud_shift_;
    static glm::dvec2 cloud_shade_shift_;
    entid_t sky_ = invalid_entity; // the sky WEATHER created, the one that draws
    int event_hour_ = -1;
    bool lightning_ = false, tornado_ = false;
    std::set<std::string> reported_; // problems with the data, each logged once
    // The weather's own sound loops (weather_sounds.hpp): the event playing and its sound event id.
    struct SoundLoopState
    {
        std::string event;
        uint32_t id = 0;
    };
    SoundLoopState wind_sound_, rain_sound_, thunder_sound_;
    void UpdateSounds();
    void StopSounds();

    void SetBeginData();
    // The atmosphere's cloud files (the first of each layer, as the game's engine) into the drawn sky.
    void LoadClouds();
    // Weather.Lock and Weather.Storm as the scripts left them when they finished the weather (isDone).
    void ReadLock();
    // The rain entity's rain as it falls now (a game without weather rows of the day).
    storm::environment::RainNow RainFallingNow();
    // state_ to the renderer, the device and those that ask WEATHER where the light stands.
    void ApplyEnvironment();
    // The fixed-function device's fog, ambient and sun (light 0); colours as the game's 0..1 gamma-encoded values.
    void SetDeviceStates(bool fog, uint32_t fog_color, float fog_density, uint32_t ambient, const glm::vec3 &to_sun,
                         const glm::vec3 &sun_color);
    void CleanUP();

    void ReportOnce(const std::string &problem);
    // MSG_WHR_UPDATE_STATE: the scripts' weather of the day and how this place processes it.
    void ReadWeatherState();
    bool ReadPipeline();
    std::string PlaceId() const;
    void BuildTable();
    // The frame's state to the renderer and the device; then, in play, the scripts' events of the hour.
    void UpdateEnvironment();
    void RaiseHourEvents();
    // The sky entity draws in the layers this weather realizes in, before everything else, and in the sea's reflection.
    void PlaceSky();

    // Weather_Base function
    int32_t GetInt(uint32_t dwCode) override;
    uint32_t GetColor(uint32_t, glm::vec3 *) override;
    uint32_t GetColor(uint32_t) override;
    float GetFloat(uint32_t) override;
    void GetVector(uint32_t, glm::vec3 *) override;

  public:
    WEATHER();
    ~WEATHER() override;

    void SetDevice();
    bool Init() override;
    void Execute(uint32_t Delta_Time);
    void Realize(uint32_t Delta_Time);
    uint32_t AttributeChanged(ATTRIBUTES *pAttribute) override;
    uint64_t ProcessMessage(MESSAGE &message) override;

    // The frame's scene environment.
    const storm::environment::State &Environment() const
    {
        return state_;
    }

    // A lightning's flash over `seconds`, raised by the rain's flash message or a bolt of the lightning entity.
    void Flash(float seconds, storm::environment::LightningFlash::Source source);

    // The fog of the current hour of the place's lighting presets (density per 100 m, linear colour); nullopt when
    // the hour has none.
    std::optional<storm::scene_data::Fog> HourFog() const;

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::execute:
            Execute(delta);
            break;
        case Stage::loading_prepare:
            // already configured weather; no clock or script update
            UpdateEnvironment();
            break;
        case Stage::realize:
            Realize(delta);
            break;
        }
    }
};
