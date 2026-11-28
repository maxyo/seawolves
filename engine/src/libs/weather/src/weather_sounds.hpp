#pragma once
// The weather's own sound loops for games whose sound banks hold them (wind, rain, thunder), as Caribbean Legend's
// engine plays them: which event, inside or not, and the parameter values of this frame.

#include <optional>
#include <string>

namespace storm::weather
{
// Where the weather is processed, as the scripts' pipeline says for the stage.
enum class SoundPlace
{
    None,   // the stage is off (WHR_PROC_NOOP)
    Sea,    // at sea
    Land,   // a land location in the open
    Inside, // a land location indoors (WHR_PROC_INSIDE)
};

struct SoundLoop
{
    std::string event;
    float inside = 0;
    std::string parameter; // the loop's level parameter
    float value = 0;
};

struct WeatherSounds
{
    std::optional<SoundLoop> wind, rain;
    bool thunder = false; // the thunder loop plays while the rain is heavy
};

// wind_speed: the weather's wind in m/s; rain: falling now, 0..1.
WeatherSounds DecideWeatherSounds(SoundPlace wind, SoundPlace rain, float wind_speed, float rain_now);
} // namespace storm::weather
