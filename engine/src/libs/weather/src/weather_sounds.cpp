#include "weather_sounds.hpp"

#include <algorithm>

namespace storm::weather
{
namespace
{
// Caribbean Legend's engine maps the wind of 7..18 m/s onto WindSpeed 0..1 and starts thunder above this rain.
constexpr float kWindFloor = 7.0f, kWindSpan = 11.0f, kThunderRain = 0.76f;
} // namespace

WeatherSounds DecideWeatherSounds(SoundPlace wind, SoundPlace rain, float wind_speed, float rain_now)
{
    WeatherSounds out;
    if (wind != SoundPlace::None)
        out.wind = SoundLoop{wind == SoundPlace::Sea ? "Weather/WTR_WindSea" : "Weather/WTR_WindLand",
                             wind == SoundPlace::Inside ? 1.0f : 0.0f, "WindSpeed",
                             std::clamp((wind_speed - kWindFloor) / kWindSpan, 0.0f, 1.0f)};
    if (rain != SoundPlace::None && rain_now > 0)
    {
        out.rain =
            SoundLoop{rain == SoundPlace::Sea ? "Weather/WTR_RainSea" : "Weather/WTR_RainLand",
                      rain == SoundPlace::Inside ? 1.0f : 0.0f, "RainIntensity", std::clamp(rain_now, 0.0f, 1.0f)};
        out.thunder = rain_now > kThunderRain;
    }
    return out;
}
} // namespace storm::weather
