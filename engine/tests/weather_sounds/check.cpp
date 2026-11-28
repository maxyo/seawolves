// The weather's sound loops (src/libs/weather/src/weather_sounds.cpp): event, inside and level by place, wind and rain.
#include "weather_sounds.hpp"

#include <catch2/catch.hpp>

using namespace storm::weather;

TEST_CASE("wind and rain loops follow the place, the wind and the rain")
{
    const auto sea = DecideWeatherSounds(SoundPlace::Sea, SoundPlace::Sea, 12.5f, 0.0f);
    REQUIRE(sea.wind);
    CHECK((sea.wind->event == "Weather/WTR_WindSea" && sea.wind->inside == 0 && sea.wind->parameter == "WindSpeed"));
    CHECK(sea.wind->value == Approx(0.5f)); // (12.5 - 7) / 11
    CHECK((!sea.rain && !sea.thunder));       // no rain falling: no rain loop

    const auto calm = DecideWeatherSounds(SoundPlace::Land, SoundPlace::Land, 3.0f, 0.4f);
    CHECK((calm.wind->event == "Weather/WTR_WindLand" && calm.wind->value == 0));
    REQUIRE(calm.rain);
    CHECK((calm.rain->event == "Weather/WTR_RainLand" && calm.rain->parameter == "RainIntensity" &&
           calm.rain->value == Approx(0.4f) && !calm.thunder));

    const auto inside = DecideWeatherSounds(SoundPlace::Inside, SoundPlace::Inside, 30.0f, 0.9f);
    CHECK((inside.wind->event == "Weather/WTR_WindLand" && inside.wind->inside == 1 && inside.wind->value == 1));
    CHECK((inside.rain->inside == 1 && inside.thunder)); // heavy rain brings the thunder loop

    const auto off = DecideWeatherSounds(SoundPlace::None, SoundPlace::None, 20.0f, 1.0f);
    CHECK((!off.wind && !off.rain && !off.thunder));
}
