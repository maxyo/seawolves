// The environment data (scene_environment's README): the time of day, the atmosphere and the lighting and rain presets
// of the game, or the engine's own for a game without them, read once per process.
#pragma once

#include "storm/environment/point_lights.hpp"
#include "storm/environment/evaluate.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace storm::weather
{

struct PlacePreset
{
    std::string name; // presetName
    std::vector<std::string> locations;
    environment::Hours hours;
    environment::LitHoursByGroup point_light_hours;
    // A preset of exactly four hours is Caribbean Legend's world map's: the game takes them, in their order, as the
    // light of the four seasons, not of hours (scene_data::LightingPreset::sun_azimuth).
    std::optional<std::array<scene_data::LightingHour, 4>> seasons;
    std::optional<float> sun_azimuth, sun_height;
    bool ambient_light = true; // scene_data::LightingPreset::ambient_light
};

struct EnvironmentData
{
    scene_data::TimeOfDay time_of_day;
    std::optional<scene_data::Atmosphere> atmosphere;
    std::optional<scene_data::Atmosphere> open_sea; // atmosphere_sea.json: the open sea's own, with its time of day
    std::optional<scene_data::MenuLighting> menu;   // main_menu_lighting.json
    bool menu_open_sea = false; // the main menu's sea is an open sea, lit by open_sea; false: by the land's data
    std::optional<scene_data::ToneMapping> camera;     // aces.json: the camera where the time of day does not grade
    std::optional<scene_data::SunShadows> sun_shadows; // shadows.json; none: the game has no file
    environment::ShadingModel shading;                 // the formulas the game's own engine reads this data with
    std::vector<PlacePreset> places;
    std::map<std::string, environment::Hours, std::less<>> rain; // by file name without .json, lower case

    // The place preset that lists `location` (any case); nullptr: none.
    const PlacePreset *ForLocation(std::string_view location) const;
    // The place preset of this presetName; nullptr: none.
    const PlacePreset *Named(std::string_view name) const;
    const environment::Hours *Rain(std::string_view name) const;
};

// The game's data, or the engine's own (data/) for a game without resource\ini\time_of_day.json.
const EnvironmentData &GameEnvironment();

} // namespace storm::weather
