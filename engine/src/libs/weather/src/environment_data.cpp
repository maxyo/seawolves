#include "environment_data.hpp"

#include "core.h"
#include "default_environment.hpp"
#include "game_profile.hpp"
#include "string_compare.hpp"
#include "v_file_service.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>

namespace storm::weather
{
namespace
{
// Where the environment's files come from: the game's through the file service, or the engine's own (data/,
// compiled in). Paths are the game's ("resource\\ini\\time_of_day.json").
struct Files
{
    std::function<std::optional<std::string>(const std::string &path)> read;
    std::function<bool(const std::string &path)> exists;
    std::function<std::vector<std::string>(const std::string &folder)> json_in; // the *.json names in a folder
};

// A game's path under its resource folder; a path elsewhere as it is.
std::string InResource(const std::string &path)
{
    return path.starts_with("resource\\") ? path.substr(9) : path;
}

// The engine's own files by the game's path: "resource\\lighting\\Sea.json" is data/lighting/Sea.json.
Files EngineFiles()
{
    const auto own = [](const std::string &path) {
        std::string name = InResource(path);
        std::ranges::replace(name, '\\', '/');
        return name;
    };
    Files files;
    files.read = [own](const std::string &file) -> std::optional<std::string> {
        for (const auto &[name, text] : kDefaultEnvironment)
            if (name == own(file))
                return std::string(text);
        return std::nullopt;
    };
    files.exists = [files](const std::string &file) { return files.read(file).has_value(); };
    files.json_in = [own](const std::string &folder) {
        std::vector<std::string> names;
        const std::string prefix = own(folder) + "/";
        for (const auto &[name, text] : kDefaultEnvironment)
            if (name.starts_with(prefix) && name.find('/', prefix.size()) == std::string_view::npos)
                names.emplace_back(name.substr(prefix.size()));
        return names;
    };
    return files;
}

// The game's `text` of `file` with the engine's changes to it (data/games/<the game profile's key>/), where there are
// any: a game's folder is never written, so what the engine shows otherwise than the game's data says is laid here.
std::string Adjusted(const Files &engine, const std::string &file, std::string text)
{
    const std::optional<std::string> adjustment =
        engine.read(fmt::format("games\\{}\\{}", gameProfileFacts().key, InResource(file)));
    if (!adjustment)
        return text;
    scene_data::Report report;
    std::optional<std::string> adjusted = scene_data::AdjustGameData(text, *adjustment, report);
    for (const std::string &error : report.errors)
        spdlog::error("environment: the engine's changes to {}: {}", file, error);
    if (!adjusted)
    {
        spdlog::warn("environment: the engine's changes to {} are NOT applied: {}; the game's own numbers stay", file,
                     report.ok() ? "they are made for another build of the game" : "they are broken");
        return text;
    }
    spdlog::info("environment: {} is read with the engine's changes", file);
    return std::move(*adjusted);
}

Files GameFiles()
{
    Files files;
    files.read = [engine = EngineFiles()](const std::string &file) -> std::optional<std::string> {
        char *data = nullptr;
        uint32_t size = 0;
        if (!fio->LoadFile(file.c_str(), &data, &size))
            return std::nullopt;
        const std::unique_ptr<char[]> owned(data);
        return Adjusted(engine, file, std::string(data, size));
    };
    files.exists = [](const std::string &file) { return fio->_FileOrDirectoryExists(file.c_str()); };
    files.json_in = [](const std::string &folder) {
        return fio->_GetPathsOrFilenamesByMask(folder.c_str(), "*.json", false);
    };
    return files;
}

// Logs what a file's parse reported; false when it had errors (the file is not used).
bool Reported(const std::string &file, const scene_data::Report &report)
{
    for (const std::string &error : report.errors)
        spdlog::error("environment: {}: {}", file, error);
    if (!report.unknown_keys.empty())
        spdlog::info("environment: {}: {} keys not used, the first {}", file, report.unknown_keys.size(),
                     report.unknown_keys.front());
    return report.ok();
}

std::string Lower(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

void LoadPresets(const Files &files, EnvironmentData &data, const std::string &folder)
{
    for (const std::string &name : files.json_in(folder))
    {
        const std::string file = folder + "\\" + name;
        const std::optional<std::string> text = files.read(file);
        if (!text)
        {
            spdlog::error("environment: {} cannot be read", file);
            continue;
        }
        scene_data::Report report;
        const scene_data::LightingPreset preset = scene_data::ParseLightingPreset(*text, report);
        if (!Reported(file, report))
            continue;
        std::optional<environment::Hours> hours = environment::CompleteHours(preset);
        if (!hours)
        {
            spdlog::error("environment: {} has no hours", file);
            continue;
        }
        if (preset.weather_type == "rain")
        {
            data.rain.emplace(Lower(name.substr(0, name.size() - 5)), std::move(*hours));
            continue;
        }
        PlacePreset &place = data.places.emplace_back();
        place.name = preset.preset_name;
        place.locations = preset.location_ids;
        place.hours = std::move(*hours);
        place.point_light_hours = preset.point_light_hours;
        place.sun_azimuth = preset.sun_azimuth;
        place.sun_height = preset.sun_height;
        place.ambient_light = preset.ambient_light;
        std::vector<const scene_data::LightingHour *> given;
        for (const auto &hour : preset.hours)
            if (hour)
                given.push_back(&*hour);
        if (given.size() == 4)
            place.seasons = std::array{*given[0], *given[1], *given[2], *given[3]};
    }
}

constexpr const char *kTimeOfDay = "resource\\ini\\time_of_day.json";
constexpr const char *kAtmosphere = "resource\\ini\\atmosphere.json";

// The file `name` by `parse`; none, and an error that says `without`, when it cannot be read or used.
template <typename T>
std::optional<T> Read(const Files &files, const char *name, T (*parse)(std::string_view, scene_data::Report &),
                      const char *without)
{
    const std::optional<std::string> text = files.read(name);
    if (!text)
    {
        spdlog::error("environment: {} cannot be read: {}", name, without);
        return std::nullopt;
    }
    scene_data::Report report;
    T data = parse(*text, report);
    return Reported(name, report) ? std::optional<T>(std::move(data)) : std::nullopt;
}

// The formulas the game's own engine reads its environment data with, by its camera's shader source
// (CameraGradesLuminance). A game that ships none grades in ACEScc.
environment::ShadingModel FindShading(const Files &files)
{
    constexpr const char *kCameraSource = "resource\\shaders\\defines\\aces_tonemapping.h";
    environment::ShadingModel shading;
    if (!files.exists(kCameraSource))
        return shading;
    const std::optional<std::string> source = files.read(kCameraSource);
    if (!source || source->empty())
    {
        spdlog::error("environment: {} cannot be read: the camera grades in ACEScc", kCameraSource);
        return shading;
    }
    shading.camera_by_luminance = scene_data::CameraGradesLuminance(*source);
    // The engine that got that camera got its fill, ground and occlusion terms together with it: its data is made for
    // all of them.
    shading.fill_diffuse_sky_only = shading.occlusion_ambient_only = shading.camera_by_luminance;
    spdlog::info("environment: the game's camera grades {}",
                 shading.camera_by_luminance ? "the luminance" : "in ACEScc");
    return shading;
}

// The environment of `files`; nullptr when their time of day is not usable.
std::unique_ptr<EnvironmentData> Load(const Files &files)
{
    constexpr const char *kCamera = "resource\\ini\\aces.json";
    constexpr const char *kOpenSea = "resource\\ini\\atmosphere_sea.json";
    constexpr const char *kMenu = "resource\\ini\\main_menu_lighting.json";
    constexpr const char *kShadows = "resource\\ini\\shadows.json";
    const auto started = std::chrono::steady_clock::now();
    auto data = std::make_unique<EnvironmentData>();
    const std::optional<std::string> tod = files.read(kTimeOfDay);
    scene_data::Report report;
    data->time_of_day = scene_data::ParseTimeOfDay(tod.value_or(""), report);
    if (!tod || !Reported(kTimeOfDay, report))
        return nullptr;
    data->atmosphere =
        Read(files, kAtmosphere, scene_data::ParseAtmosphere, "no horizon haze, height fog or cloud look");
    if (files.exists(kOpenSea))
        data->open_sea = Read(files, kOpenSea, scene_data::ParseAtmosphere, "the open sea is lit as the land");
    if (files.exists(kMenu))
        data->menu = Read(files, kMenu, scene_data::ParseMenuLighting, "the main menu keeps the scripts' hour");
    data->shading = FindShading(files);
    // The engine with that camera also takes its menu for the open sea; the ones before it for land.
    data->menu_open_sea = data->shading.camera_by_luminance;
    // The camera grades where the time of day does not; a time of day that is not enabled has none.
    if (files.exists(kCamera))
        data->camera =
            Read(files, kCamera, scene_data::ParseToneMapping, "no camera grade where the time of day does not grade");
    if (files.exists(kShadows))
        data->sun_shadows =
            Read(files, kShadows, scene_data::ParseSunShadows, "the sun shadows keep the preset's edges");
    LoadPresets(files, *data, "resource\\lighting");
    LoadPresets(files, *data, "resource\\lighting\\worldmap"); // the world map's (the location WorldMap)
    LoadPresets(files, *data, "resource\\weather");
    spdlog::info(
        "environment: time of day, {} place presets, {} rain presets in {} ms", data->places.size(), data->rain.size(),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    return data;
}

// The sun shafts are the engine's look: a game whose atmosphere data gives none takes the engine's own.
void TakeEngineShafts(EnvironmentData &data)
{
    if (!data.atmosphere || !data.atmosphere->light_shafts)
    {
        const std::optional<std::string> text = EngineFiles().read(kAtmosphere);
        scene_data::Report report;
        scene_data::Atmosphere own = scene_data::ParseAtmosphere(text.value_or(""), report);
        // The engine's own files are checked by tests/scene_environment: unusable, the build is broken.
        if (!text || !Reported(kAtmosphere, report) || !own.light_shafts)
            throw std::runtime_error("the engine's own atmosphere data has no usable light_shafts");
        if (!data.atmosphere)
            data.atmosphere.emplace();
        data.atmosphere->light_shafts = own.light_shafts;
        spdlog::info("environment: the game's atmosphere gives no light_shafts: the engine's own");
    }
    if (data.open_sea && !data.open_sea->light_shafts)
        data.open_sea->light_shafts = data.atmosphere->light_shafts;
}

std::unique_ptr<EnvironmentData> Load()
{
    if (fio->_FileOrDirectoryExists(kTimeOfDay))
    {
        if (std::unique_ptr<EnvironmentData> data = Load(GameFiles()))
        {
            TakeEngineShafts(*data);
            return data;
        }
        spdlog::error("environment: the game's {} is not usable: the engine's own environment data lights it",
                      kTimeOfDay);
    }
    else
        spdlog::info("environment: the game has no {}: the engine's own environment data", kTimeOfDay);
    std::unique_ptr<EnvironmentData> data = Load(EngineFiles());
    // The engine's own files are checked by tests/scene_environment: unusable, the build is broken.
    if (!data)
        throw std::runtime_error("the engine's own environment data is not usable");
    return data;
}
} // namespace

const PlacePreset *EnvironmentData::ForLocation(std::string_view location) const
{
    for (const PlacePreset &place : places)
        if (std::ranges::any_of(place.locations, [&](const std::string &id) { return iEquals(id, location); }))
            return &place;
    return nullptr;
}

const PlacePreset *EnvironmentData::Named(std::string_view name) const
{
    const auto found = std::ranges::find_if(places, [&](const PlacePreset &place) { return place.name == name; });
    return found != places.end() ? &*found : nullptr;
}

const environment::Hours *EnvironmentData::Rain(std::string_view name) const
{
    const auto found = rain.find(Lower(name));
    return found != rain.end() ? &found->second : nullptr;
}

const EnvironmentData &GameEnvironment()
{
    // The game's files do not change while it runs.
    static const std::unique_ptr<EnvironmentData> data = Load();
    return *data;
}

} // namespace storm::weather
