// SPDX-License-Identifier: GPL-3.0-only
// The sweep's weather calls for a game that makes its weather from the hour itself (Whr_IsStorm): setting the time is
// all a scene needs.

void SceneSweep_DropOpeningWeather()
{
}

void SceneSweep_Weather(int hour)
{
}

bool SceneSweep_Storm()
{
	return Whr_IsStorm();
}

// weather=<kind>: the day's weather in the game's own state rows (WeatherState, WeatherStateNext), the same every run:
// clear (no clouds), cloudy (the densest dry day the scripts draw, RCD_0) or rain (their second rain type all day, at
// the middle of its cloud density and their intensity for it). No random lightning or tornado.
void SceneSweep_WeatherRow(ref rWS, int hour, float density, float rain, int type)
{
	rWS[hour][WS_CLOUD_DENSITY] = density;
	rWS[hour][WS_RAIN_INTENSITY] = rain;
	rWS[hour][WS_RAIN_ENABLE] = (type != 0);
	rWS[hour][WS_STORM_ENABLE] = false;
	rWS[hour][WS_TORNADO_ENABLE] = false;
	rWS[hour][WS_LIGHTNING_ENABLE] = false;
}

void SceneSweep_SetWeather(string kind)
{
	float density = 0.0;
	float rain = 0.0;
	int type = 0;
	if(kind == "cloudy") density = RCD_0;
	if(kind == "rain")
	{
		density = (RCD_1 + RCD_2) * 0.5;
		rain = density * 0.2;
		type = RAIN_TYPE_2;
	}
	for(int i = 0; i < 24; i++) SceneSweep_WeatherRow(&WeatherState, i, density, rain, type);
	SceneSweep_WeatherRow(&WeatherStateNext, 0, density, rain, type);
	fWhrPreRain = rain;
	Whr_SyncParams();
}
