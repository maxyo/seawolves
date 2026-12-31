// Resource/INI/FFTSettings.json: the cascades of the game's own FFT sea.
#include "json_reader.hpp"

#include <algorithm>

namespace storm::scene_data
{
namespace
{
using detail::Json;
using detail::Reader;

void ReadCascade(Reader &reader, const Json &object, const std::string &path, FftCascadeSettings &out)
{
    reader.Require(object, path, {"size", "speed", "intensity", "spatialScale", "choppiness"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        float *field = key == "size"           ? &out.size
                       : key == "speed"        ? &out.speed
                       : key == "intensity"    ? &out.intensity
                       : key == "spatialScale" ? &out.spatial_scale
                       : key == "choppiness"   ? &out.choppiness
                                               : nullptr;
        if (!field)
            return false;
        if (reader.Float(value, child, *field) && *field < 0.0f)
            reader.Error(child, "must not be negative");
        return true;
    });
    if (out.size <= 0.0f || out.spatial_scale <= 0.0f)
        reader.Error(path, "size and spatialScale must be above 0");
}
// A period's water look keys, by name (FftSeaSettings::water: all of them in every period, or none).
struct LookKey
{
    const char *name;
    float FftSeaAppearance::*field;
};
constexpr LookKey kLookKeys[] = {
    {"water_brightness", &FftSeaAppearance::water_brightness},
    {"reflection_intensity", &FftSeaAppearance::reflection_intensity},
    {"reflection_clarity", &FftSeaAppearance::reflection_clarity},
    {"reflection_distortion", &FftSeaAppearance::reflection_distortion},
    {"reflection_sky_brightness", &FftSeaAppearance::reflection_sky_brightness},
    {"reflection_fresnel_power", &FftSeaAppearance::reflection_fresnel_power},
    {"reflection_facing_strength", &FftSeaAppearance::reflection_facing_strength},
    {"reflection_grazing_limit", &FftSeaAppearance::reflection_grazing_limit},
    {"reflection_brightness_limit", &FftSeaAppearance::reflection_brightness_limit},
    {"reflection_object_strength", &FftSeaAppearance::reflection_object_strength},
    {"sun_glare_intensity", &FftSeaAppearance::sun_glare_intensity},
    {"sun_glare_sharpness", &FftSeaAppearance::sun_glare_sharpness},
    {"sun_glare_brightness_limit", &FftSeaAppearance::sun_glare_brightness_limit},
    {"moon_glare_intensity", &FftSeaAppearance::moon_glare_intensity},
    {"moon_glare_sharpness", &FftSeaAppearance::moon_glare_sharpness},
    {"moon_glare_brightness_limit", &FftSeaAppearance::moon_glare_brightness_limit},
};
constexpr size_t kLookKeyCount = std::size(kLookKeys) + 2; // and deep_color, shallow_color

// The ship foam's keys of a period, by name.
constexpr LookKey kShipFoamKeys[] = {
    {"ship_foam_brightness", &FftSeaAppearance::ship_foam_brightness},
    {"ship_foam_fresh_roughness", &FftSeaAppearance::ship_foam_fresh_roughness},
    {"ship_foam_old_roughness", &FftSeaAppearance::ship_foam_old_roughness},
    {"ship_foam_opacity", &FftSeaAppearance::ship_foam_opacity},
};
constexpr size_t kShipFoamKeyCount = std::size(kShipFoamKeys) + 2; // and the fresh and old colours

// Returns how many of the period's water look keys it holds; `ship_keys` counts its ship foam keys, `gains` its
// water_turbid_gain.
size_t ReadAppearance(Reader &reader, const Json &object, const std::string &path, FftSeaAppearance &out,
                      size_t &ship_keys, size_t &gains)
{
    size_t look_keys = 0;
    reader.Require(object, path, {"foam_color", "foam_brightness", "foam_roughness", "sea_foam_opacity"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "foam_color")
            return reader.Color(value, child, out.foam_color), true;
        if (key == "shore_foam_color")
            return reader.Color(value, child, out.shore_foam_color), true;
        if (key == "shore_foam_brightness")
            return reader.Float(value, child, out.shore_foam_brightness), true;
        if (key == "ship_foam_fresh_color" || key == "ship_foam_old_color")
        {
            ship_keys += reader.Color(
                value, child, key == "ship_foam_fresh_color" ? out.ship_foam_fresh_color : out.ship_foam_old_color);
            return true;
        }
        if (key == "water_turbid_gain")
        {
            gains += reader.Float(value, child, out.scattered_light);
            out.scattered_light *= 0.5f;
            return true;
        }
        for (const LookKey &k : kShipFoamKeys)
            if (key == k.name)
            {
                ship_keys += reader.Float(value, child, out.*k.field);
                return true;
            }
        if (key == "deep_color" || key == "shallow_color")
        {
            look_keys += reader.Color(value, child, key == "deep_color" ? out.deep_color : out.shallow_color);
            return true;
        }
        for (const LookKey &k : kLookKeys)
            if (key == k.name)
            {
                look_keys += reader.Float(value, child, out.*k.field);
                return true;
            }
        float *field = key == "foam_brightness"    ? &out.foam_brightness
                       : key == "foam_roughness"   ? &out.foam_roughness
                       : key == "sea_foam_opacity" ? &out.sea_foam_opacity
                                                   : nullptr;
        return field ? (reader.Float(value, child, *field), true) : false;
    });
    for (Rgb *color : {&out.deep_color, &out.shallow_color})
        for (float &channel : *color)
            channel *= out.scattered_light;
    return look_keys;
}

// fft_lagoon's keys, by name; the others (the sand's) are reported as not used.
struct ShallowKey
{
    const char *name;
    float FftShallowWater::*field;
};
constexpr ShallowKey kShallowKeys[] = {
    {"limit", &FftShallowWater::limit},
    {"red", &FftShallowWater::half_red},
    {"green", &FftShallowWater::half_green},
    {"blue", &FftShallowWater::half_blue},
    {"bend", &FftShallowWater::bend},
    {"scatter", &FftShallowWater::scatter},
    {"tintAmount", &FftShallowWater::tint_amount},
    {"sun", &FftShallowWater::sun},
    {"sky", &FftShallowWater::sky},
    {"caustics", &FftShallowWater::caustics},
    {"down", &FftShallowWater::down},
};

// The place's shallows (fft_lagoon); none when it is switched off.
std::optional<FftShallowWater> ReadShallowWater(Reader &reader, const Json &object, const std::string &path)
{
    FftShallowWater out;
    bool enabled = false;
    reader.Require(object, path,
                   {"enabled", "limit", "red", "green", "blue", "bend", "scatter", "tintAmount", "tint", "sun", "sky",
                    "caustics", "down"});
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "enabled")
            return reader.Bool(value, child, enabled), true;
        if (key == "tint")
            return reader.Color(value, child, out.tint), true;
        for (const ShallowKey &k : kShallowKeys)
            if (key == k.name)
                return reader.Float(value, child, out.*k.field), true;
        return false;
    });
    if (!enabled)
        return std::nullopt;
    if (!(out.limit > 0.0f && out.half_red > 0.0f && out.half_green > 0.0f && out.half_blue > 0.0f && out.bend >= 0.0f))
    {
        reader.Error(path, "its depth limit and half distances must be above 0, its bend not below 0");
        return std::nullopt;
    }
    return out;
}

// The water's keys at the top level of the file, by name.
struct WaterKey
{
    const char *name;
    float FftWaterSettings::*field;
};
constexpr WaterKey kWaterKeys[] = {
    {"fft_deep_opacity", &FftWaterSettings::deep_opacity},
    {"fft_shallow_opacity", &FftWaterSettings::shallow_opacity},
    {"fft_depth_opacity", &FftWaterSettings::depth_opacity},
    {"fft_power_opacity", &FftWaterSettings::power_opacity},
    {"fft_absorbtion", &FftWaterSettings::absorption},
    {"fft_shore_fade", &FftWaterSettings::shore_fade},
    {"fft_color_depth", &FftWaterSettings::color_depth},
    {"fft_color_depth_fade", &FftWaterSettings::color_depth_fade},
    {"fft_horizon_sea_strength", &FftWaterSettings::horizon_strength},
    {"fft_horizon_sea_start", &FftWaterSettings::horizon_start},
    {"fft_horizon_sea_end", &FftWaterSettings::horizon_end},
};

// The whitecap keys at the top level of the file, by name.
struct WhitecapKey
{
    const char *name;
    float FftWhitecapSettings::*field;
};
constexpr WhitecapKey kWhitecapKeys[] = {
    {"fft_sea_foam_threshold", &FftWhitecapSettings::threshold},
    {"fft_sea_foam_softness", &FftWhitecapSettings::softness},
    {"fft_sea_foam_strength", &FftWhitecapSettings::strength},
    {"fft_sea_foam_source", &FftWhitecapSettings::source},
    {"fft_sea_foam_generation", &FftWhitecapSettings::generation},
    {"fft_sea_foam_decay", &FftWhitecapSettings::decay},
    {"fft_foam_pattern_world_size", &FftWhitecapSettings::pattern_world_size},
    {"fft_foam_cutoff", &FftWhitecapSettings::cutoff},
    {"fft_foam_softness", &FftWhitecapSettings::draw_softness},
    {"fft_foam_fade_start", &FftWhitecapSettings::fade_start},
    {"fft_foam_fade_end", &FftWhitecapSettings::fade_end},
};

// The shore foam's keys at the top level of the file (and in a surf map's shoreFoam), by name.
struct ShoreFoamKey
{
    const char *name;
    float FftShoreFoam::*field;
};
constexpr ShoreFoamKey kShoreFoamKeys[] = {
    {"fft_shore_foam_intensity", &FftShoreFoam::intensity},
    {"fft_shore_foam_cutoff", &FftShoreFoam::cutoff},
    {"fft_shore_foam_softness", &FftShoreFoam::softness},
    {"fft_shore_foam_noise_scale", &FftShoreFoam::noise_scale},
    {"fft_shore_foam_pattern_world_size", &FftShoreFoam::pattern_world_size},
    {"fft_shore_foam_lifetime", &FftShoreFoam::lifetime},
    {"fft_shore_foam_drift", &FftShoreFoam::drift},
    {"fft_shore_foam_distortion", &FftShoreFoam::distortion},
    {"fft_shore_foam_near_depth", &FftShoreFoam::near_depth},
    {"fft_shore_foam_far_depth", &FftShoreFoam::far_depth},
    {"fft_shore_foam_near_fade", &FftShoreFoam::near_fade},
    {"fft_shore_foam_far_fade", &FftShoreFoam::far_fade},
    {"fft_shore_foam_phase_offset", &FftShoreFoam::phase_offset},
    {"fft_shore_foam_front_offset", &FftShoreFoam::front_offset},
    {"fft_shore_foam_front_edge_fade", &FftShoreFoam::front_edge_fade},
    {"fft_shore_foam_normal_strength", &FftShoreFoam::normal_strength},
    {"fft_shore_foam_front_intensity", &FftShoreFoam::front_intensity},
    {"fft_shore_foam_front_width", &FftShoreFoam::front_width},
    {"fft_shore_foam_front_size", &FftShoreFoam::front_size},
    {"fft_shore_foam_front_speed", &FftShoreFoam::front_speed},
    {"fft_shore_foam_mask_size", &FftShoreFoam::mask_size},
    {"fft_shore_foam_mask_speed", &FftShoreFoam::mask_speed},
    {"fft_shore_foam_mask_minimum", &FftShoreFoam::mask_minimum},
    {"fft_shore_foam_mask_maximum", &FftShoreFoam::mask_maximum},
};

struct CausticsKey
{
    const char *name;
    float FftCaustics::*field;
};
constexpr CausticsKey kCausticsKeys[] = {
    {"fft_caustics_intensity", &FftCaustics::intensity}, {"fft_caustics_world_size", &FftCaustics::world_size},
    {"fft_caustics_speed", &FftCaustics::speed},         {"fft_caustics_depth_fade", &FftCaustics::depth_fade},
    {"fft_caustics_cutoff", &FftCaustics::cutoff},       {"fft_caustics_softness", &FftCaustics::softness},
};

template <typename T> struct WetnessKey
{
    const char *name;
    float T::*field;
};
constexpr WetnessKey<FftShoreWetness> kShoreWetnessKeys[] = {
    {"fft_shore_wetness_speed", &FftShoreWetness::speed},
    {"fft_shore_wetness_drying", &FftShoreWetness::drying},
    {"fft_shore_wetness_film_drying", &FftShoreWetness::film_drying},
    {"fft_shore_wetness_darkening", &FftShoreWetness::darkening},
    {"fft_shore_wetness_roughness", &FftShoreWetness::roughness},
    {"fft_shore_wetness_edge", &FftShoreWetness::edge},
};
constexpr WetnessKey<FftCharactersWetness> kCharactersWetnessKeys[] = {
    {"characters_wetness_speed", &FftCharactersWetness::speed},
    {"characters_wetness_drying", &FftCharactersWetness::drying},
    {"characters_wetness_darkening", &FftCharactersWetness::darkening},
    {"characters_wetness_roughness", &FftCharactersWetness::roughness},
    {"characters_wetness_edge", &FftCharactersWetness::edge},
};

constexpr WetnessKey<FftShoreSwash> kShoreSwashKeys[] = {
    {"fft_swash_opacity", &FftShoreSwash::opacity},
    {"fft_swash_lifetime", &FftShoreSwash::lifetime},
    {"swash_draw_distance", &FftShoreSwash::draw_distance},
    {"parcel_size", &FftShoreSwash::parcel_size},
    {"parcel_push", &FftShoreSwash::parcel_push},
    {"parcel_return", &FftShoreSwash::parcel_return},
    {"parcel_lifetime", &FftShoreSwash::parcel_lifetime},
    {"parcel_density", &FftShoreSwash::parcel_density},
    {"parcel_opacity", &FftShoreSwash::parcel_opacity},
    {"parcel_normal_smoothing", &FftShoreSwash::parcel_normal_smoothing},
    {"parcel_roughness", &FftShoreSwash::parcel_roughness},
    {"water_foam_amount", &FftShoreSwash::water_foam_amount},
    {"water_foam_scale", &FftShoreSwash::water_foam_scale},
    {"water_foam_normal", &FftShoreSwash::water_foam_normal},
    {"contact_width", &FftShoreSwash::contact_width},
};

struct IslandKey
{
    const char *name;
    float FftIslandWaves::*field;
};
constexpr IslandKey kIslandKeys[] = {
    {"fft_island_waves_near_strength", &FftIslandWaves::near_strength},
    {"fft_island_waves_inner_distance", &FftIslandWaves::inner_distance},
    {"fft_island_waves_outer_distance", &FftIslandWaves::outer_distance},
    {"fft_island_waves_curve", &FftIslandWaves::curve},
};
// fft_ship_wake's keys, by name: an arm's speed range, its two shapes' fields, the wake's own.
struct WakeShapeKey
{
    const char *name;
    float FftWakeShape::*field;
};
constexpr WakeShapeKey kWakeShapeKeys[] = {
    {"height", &FftWakeShape::height},
    {"width", &FftWakeShape::width},
    {"length", &FftWakeShape::length},
    {"angle", &FftWakeShape::angle},
    {"decay", &FftWakeShape::decay},
    {"hullFollow", &FftWakeShape::hull_follow},
    {"tailWidth", &FftWakeShape::tail_width},
    {"offset", &FftWakeShape::offset},
    {"hullLength", &FftWakeShape::hull_length},
};
struct WakeArmKey
{
    const char *name;
    float FftWakeArm::*field;
};
constexpr WakeArmKey kWakeArmKeys[] = {
    {"minimumSpeed", &FftWakeArm::minimum_speed}, {"slowSpeed", &FftWakeArm::slow_speed},
    {"fastSpeed", &FftWakeArm::fast_speed},       {"offset", &FftWakeArm::offset},
    {"thickness", &FftWakeArm::thickness},
};
struct ShipWakeKey
{
    const char *name;
    float FftShipWake::*field;
};
constexpr ShipWakeKey kShipWakeKeys[] = {
    {"bowBendStartSpeed", &FftShipWake::bow_bend_start_speed},
    {"bowBendEndSpeed", &FftShipWake::bow_bend_end_speed},
    {"bowBendPower", &FftShipWake::bow_bend_power},
    {"bowTipOffset", &FftShipWake::bow_tip_offset},
    {"bowHullReach", &FftShipWake::bow_hull_reach},
    {"bowFlareStart", &FftShipWake::bow_flare_start},
    {"bowFlareSmoothing", &FftShipWake::bow_flare_smoothing},
    {"sternSeparation", &FftShipWake::stern_separation},
    {"keelCrest", &FftShipWake::keel_crest},
    {"keelTrough", &FftShipWake::keel_trough},
    {"keelCrestLength", &FftShipWake::keel_crest_length},
    {"keelTroughLength", &FftShipWake::keel_trough_length},
    {"minimumWorldSize", &FftShipWake::minimum_world_size},
};
// The crest and contact foam's keys at the top level, by name (fft_ship_foam_enabled false: the strength is 0).
constexpr ShipWakeKey kShipCrestFoamKeys[] = {
    {"fft_ship_foam_strength", &FftShipWake::foam_strength},
    {"fft_ship_foam_bow_strength", &FftShipWake::bow_foam_strength},
    {"fft_ship_foam_bow_width", &FftShipWake::bow_foam_width},
    {"fft_ship_foam_bow_decay", &FftShipWake::bow_foam_decay},
    {"fft_ship_foam_stern_strength", &FftShipWake::stern_foam_strength},
    {"fft_ship_foam_stern_width", &FftShipWake::stern_foam_width},
    {"fft_ship_foam_stern_decay", &FftShipWake::stern_foam_decay},
    {"fft_ship_foam_keel_strength", &FftShipWake::keel_foam_strength},
    {"fft_ship_foam_contact_strength", &FftShipWake::contact_strength},
    {"fft_ship_foam_radius", &FftShipWake::foam_radius},
    {"fft_ship_foam_crest_threshold", &FftShipWake::crest_threshold},
};
// The wake's keys at the top level that every ship foam model has.
constexpr ShipWakeKey kShipWakeTopKeys[] = {
    {"fft_object_foam_texture_scale", &FftShipWake::object_foam_texture_scale},
    {"fft_ship_wave_height", &FftShipWake::wave_height},
};

// Returns how many of the keys an arm needs it holds (its speeds, enabled and both shapes' fields).
size_t ReadWakeArm(Reader &reader, const Json &object, const std::string &path, FftWakeArm &out)
{
    size_t keys = 0;
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "enabled")
            return keys += reader.Bool(value, child, out.enabled), true;
        for (const WakeArmKey &k : kWakeArmKeys)
            if (key == k.name)
                return keys += reader.Float(value, child, out.*k.field), true;
        if (key != "slow" && key != "fast")
            return false;
        FftWakeShape &shape = key == "slow" ? out.slow : out.fast;
        reader.Object(value, child, [&](const std::string &name, const Json &field, const std::string &at) {
            for (const WakeShapeKey &k : kWakeShapeKeys)
                if (name == k.name)
                    return keys += reader.Float(field, at, shape.*k.field), true;
            return false;
        });
        return true;
    });
    return keys;
}
constexpr size_t kWakeArmKeyCount = 1 + std::size(kWakeArmKeys) + 2 * std::size(kWakeShapeKeys);

// fft_ship_foam's keys, by name (FftShipFoamPatches); the others (its debug view, contact, detail pattern and relief
// keys) are reported as not used.
struct ShipFoamPatchKey
{
    const char *name;
    float FftShipFoamPatches::*field;
};
constexpr ShipFoamPatchKey kShipFoamPatchKeys[] = {
    {"strength", &FftShipFoamPatches::strength},
    {"bowStrength", &FftShipFoamPatches::bow_strength},
    {"bowWidth", &FftShipFoamPatches::bow_width},
    {"bowTrailPosition", &FftShipFoamPatches::bow_trail_position},
    {"minimumSpeed", &FftShipFoamPatches::minimum_speed},
    {"fullSpeed", &FftShipFoamPatches::full_speed},
    {"slowLength", &FftShipFoamPatches::slow_length},
    {"fastLength", &FftShipFoamPatches::fast_length},
    {"lifetime", &FftShipFoamPatches::lifetime},
    {"sternStrength", &FftShipFoamPatches::stern_strength},
    {"sternWidth", &FftShipFoamPatches::stern_width},
    {"sternOffset", &FftShipFoamPatches::stern_offset},
    {"spread", &FftShipFoamPatches::spread},
    {"decay", &FftShipFoamPatches::decay},
    {"coreStrength", &FftShipFoamPatches::core_strength},
    {"edgeStrength", &FftShipFoamPatches::edge_strength},
    {"eddySize", &FftShipFoamPatches::eddy_size},
    {"breakup", &FftShipFoamPatches::breakup},
    {"animationSpeed", &FftShipFoamPatches::animation_speed},
    {"animationDuration", &FftShipFoamPatches::animation_duration},
    {"emissionRate", &FftShipFoamPatches::emission_rate},
    {"drift", &FftShipFoamPatches::drift},
    {"advection", &FftShipFoamPatches::advection},
    {"flowDrag", &FftShipFoamPatches::flow_drag},
    {"bowSpread", &FftShipFoamPatches::bow_spread},
    {"stretch", &FftShipFoamPatches::stretch},
    {"subsurface", &FftShipFoamPatches::subsurface},
    {"nearDistance", &FftShipFoamPatches::near_distance},
    {"farDistance", &FftShipFoamPatches::far_distance},
    {"detailWorldSize", &FftShipFoamPatches::detail_world_size},
    {"detailNearDistance", &FftShipFoamPatches::detail_near_distance},
    {"detailFarDistance", &FftShipFoamPatches::detail_far_distance},
};
struct ShipFoamPatchCount
{
    const char *name;
    int FftShipFoamPatches::*field;
};
constexpr ShipFoamPatchCount kShipFoamPatchCounts[] = {
    {"maximumPatches", &FftShipFoamPatches::maximum_patches},
    {"maximumShips", &FftShipFoamPatches::maximum_ships},
};

// Returns how many of fft_ship_foam's keys it holds (its switch `enabled` apart, into `enabled`).
size_t ReadShipFoamPatches(Reader &reader, const Json &object, const std::string &path, FftShipFoamPatches &out,
                           bool &enabled)
{
    size_t keys = 0;
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "enabled")
            return reader.Bool(value, child, enabled), true;
        for (const ShipFoamPatchKey &k : kShipFoamPatchKeys)
            if (key == k.name)
                return keys += reader.Float(value, child, out.*k.field), true;
        for (const ShipFoamPatchCount &k : kShipFoamPatchCounts)
            if (key == k.name)
                return keys += reader.Int(value, child, out.*k.field), true;
        return false;
    });
    return keys;
}

// Returns how many of fft_ship_wake's keys it holds (its arms' counted by ReadWakeArm).
size_t ReadShipWake(Reader &reader, const Json &object, const std::string &path, FftShipWake &out)
{
    size_t keys = 0;
    reader.Object(object, path, [&](const std::string &key, const Json &value, const std::string &child) {
        if (key == "bow" || key == "stern" || key == "keel")
        {
            FftWakeArm &arm = key == "bow" ? out.bow : key == "stern" ? out.stern : out.keel;
            keys += ReadWakeArm(reader, value, child, arm);
            return true;
        }
        for (const ShipWakeKey &k : kShipWakeKeys)
            if (key == k.name)
                return keys += reader.Float(value, child, out.*k.field), true;
        return false;
    });
    return keys;
}
constexpr size_t kShipWakeKeyCount = 3 * kWakeArmKeyCount + std::size(kShipWakeKeys);
} // namespace

FftSeaSettings ParseFftSeaSettings(std::string_view json, Report &report)
{
    Reader reader(report);
    FftSeaSettings out;
    Json root;
    if (!reader.Parse(json, root))
        return out;
    reader.Require(root, "$", {"simulation", "fft_wind_speed", "appearance"});
    bool whitecaps = false;
    FftWhitecapSettings caps;
    size_t cap_keys = 0;
    FftWaterSettings water;
    bool refracts = false, planar = false, enhanced = false;
    size_t water_keys = 0, zone_keys = 0, look_keys = 0, gains = 0;
    FftShoreFoam shore_foam;
    size_t shore_foam_keys = 0;
    bool caustics_on = false;
    FftCaustics caustics;
    size_t caustics_keys = 0;
    bool island_waves = false;
    FftIslandWaves island;
    size_t island_keys = 0;
    bool shore_wet_on = false, characters_wet_on = false;
    FftShoreWetness shore_wet;
    FftCharactersWetness characters_wet;
    size_t shore_wet_keys = 0, characters_wet_keys = 0, swash_keys = 0;
    FftShoreSwash swash;
    bool ship_waves_on = false, ship_foam_on = false;
    // the ship foam as patches (the object fft_ship_foam, in place of the crest foam's top-level keys)
    bool ship_patches = false, ship_patches_on = false;
    FftShipFoamPatches patches;
    size_t patch_keys = 0;
    FftShipWake ship_wake;
    size_t ship_wake_keys = 0, ship_crest_keys = 0, ship_top_keys = 0, ship_look_keys = 0;
    reader.Object(root, "$", [&](const std::string &key, const Json &value, const std::string &path) {
        if (key == "fft_sea_foam_enabled")
            return reader.Bool(value, path, whitecaps), true;
        if (key == "fft_ship_waves_enabled")
            return reader.Bool(value, path, ship_waves_on), true;
        if (key == "fft_ship_foam_enabled")
            return reader.Bool(value, path, ship_foam_on), true;
        if (key == "fft_ship_wake")
            return ship_wake_keys += ReadShipWake(reader, value, path, ship_wake), true;
        if (key == "fft_ship_foam")
            return ship_patches = true, patch_keys = ReadShipFoamPatches(reader, value, path, patches, ship_patches_on),
                   true;
        for (const ShipWakeKey &k : kShipCrestFoamKeys)
            if (key == k.name)
                return ship_crest_keys += reader.Float(value, path, ship_wake.*k.field), true;
        for (const ShipWakeKey &k : kShipWakeTopKeys)
            if (key == k.name)
                return ship_top_keys += reader.Float(value, path, ship_wake.*k.field), true;
        if (key == "fft_island_waves_enabled")
            return reader.Bool(value, path, island_waves), true;
        if (key == "fft_caustics_enabled")
            return reader.Bool(value, path, caustics_on), true;
        if (key == "fft_caustics_shore_depth")
            return reader.Float(value, path, caustics.shore_depth), true;
        if (key == "fft_shore_wetness_enabled")
            return reader.Bool(value, path, shore_wet_on), true;
        if (key == "characters_wetness_enabled")
            return reader.Bool(value, path, characters_wet_on), true;
        if (key == "fft_swash_ground_enabled")
            return ++swash_keys, reader.Bool(value, path, swash.ground), true;
        for (const auto &k : kShoreSwashKeys)
            if (key == k.name)
                return swash_keys += reader.Float(value, path, swash.*k.field), true;
        for (const auto &k : kShoreWetnessKeys)
            if (key == k.name)
                return shore_wet_keys += reader.Float(value, path, shore_wet.*k.field), true;
        for (const auto &k : kCharactersWetnessKeys)
            if (key == k.name)
                return characters_wet_keys += reader.Float(value, path, characters_wet.*k.field), true;
        for (const CausticsKey &k : kCausticsKeys)
            if (key == k.name)
            {
                caustics_keys += reader.Float(value, path, caustics.*k.field);
                return true;
            }
        for (const ShoreFoamKey &k : kShoreFoamKeys)
            if (key == k.name)
            {
                shore_foam_keys += reader.Float(value, path, shore_foam.*k.field);
                return true;
            }
        for (const IslandKey &k : kIslandKeys)
            if (key == k.name)
            {
                island_keys += reader.Float(value, path, island.*k.field);
                return true;
            }
        if (key == "fft_lagoon")
            return water.shallow = ReadShallowWater(reader, value, path), true;
        if (key == "fft_refraction_enabled")
            return reader.Bool(value, path, refracts), true;
        if (key == "fft_reflection_planar")
            return reader.Bool(value, path, planar), true;
        if (key == "fft_reflection_enhanced")
            return reader.Bool(value, path, enhanced), true;
        if (key == "fft_refraction_strength")
            return reader.Float(value, path, water.refraction), true;
        if (key == "fft_shallow_color_radius" || key == "fft_shallow_color_fade")
        {
            float &field = key == "fft_shallow_color_radius" ? water.shallow_radius : water.shallow_fade;
            if (reader.Float(value, path, field) && field < 0.0f)
                reader.Error(path, "must not be negative");
            return ++zone_keys, true;
        }
        if (key == "fft_shore_fft_full_depth")
        {
            if (reader.Float(value, path, out.shore_full_depth) && out.shore_full_depth <= 0.0f)
                reader.Error(path, "must be above 0");
            return true;
        }
        for (const WhitecapKey &k : kWhitecapKeys)
            if (key == k.name)
            {
                if (reader.Float(value, path, caps.*k.field))
                    cap_keys++;
                return true;
            }
        for (const WaterKey &k : kWaterKeys)
            if (key == k.name)
            {
                water_keys += reader.Float(value, path, water.*k.field);
                return true;
            }
        if (key == "appearance")
        {
            reader.Require(value, path, {"dawn", "day", "sunset", "night"});
            reader.Object(value, path, [&](const std::string &name, const Json &object, const std::string &child) {
                for (size_t p = 0; p < kPeriods; p++)
                    if (name == kPeriodNames[p])
                    {
                        look_keys += ReadAppearance(reader, object, child, out.appearance[p], ship_look_keys, gains);
                        return true;
                    }
                return false;
            });
            return true;
        }
        if (key == "script_wave_heights")
            return reader.Bool(value, path, out.script_wave_heights), true;
        if (key == "script_storm_whitecaps")
        {
            FftScriptStormWhitecaps storm;
            reader.Require(value, path, {"from_height", "to_height", "threshold", "strength"});
            reader.Object(value, path, [&](const std::string &name, const Json &field, const std::string &child) {
                float FftScriptStormWhitecaps::*member = name == "from_height" ? &FftScriptStormWhitecaps::from_height
                                                         : name == "to_height" ? &FftScriptStormWhitecaps::to_height
                                                         : name == "threshold" ? &FftScriptStormWhitecaps::threshold
                                                         : name == "strength"  ? &FftScriptStormWhitecaps::strength
                                                                               : nullptr;
                return member ? (reader.Float(field, child, storm.*member), true) : false;
            });
            if (storm.to_height <= storm.from_height)
                reader.Error(path, "to_height must be above from_height");
            out.script_storm_whitecaps = storm;
            return true;
        }
        if (key == "water_follows_light")
            return reader.Bool(value, path, out.water_follows_light), true;
        if (key == "fft_wind_speed")
        {
            if (reader.Float(value, path, out.wind_speed) && out.wind_speed <= 0.0f)
                reader.Error(path, "must be above 0");
            return true;
        }
        if (key != "simulation")
            return false;
        reader.Require(value, path, {"micro", "main", "macro"});
        reader.Object(value, path, [&](const std::string &name, const Json &object, const std::string &child) {
            if (name == "micro" || name == "main" || name == "macro")
            {
                ReadCascade(reader, object, child, name == "micro" ? out.micro : name == "main" ? out.main : out.macro);
                return true;
            }
            if (name == "mainWarpStrength")
                return reader.Float(object, child, out.main_warp_strength), true;
            if (name == "mainWarpWorldSize")
                return reader.Float(object, child, out.main_warp_world_size), true;
            return false;
        });
        return true;
    });
    if (whitecaps)
    {
        if (cap_keys == std::size(kWhitecapKeys))
            out.whitecaps = caps;
        else
            reader.Error("$", "fft_sea_foam_enabled without all of the whitecaps' keys");
    }
    if (ship_patches && (ship_foam_on || ship_crest_keys > 0))
        reader.Error("$", "fft_ship_foam with the crest foam's fft_ship_foam_* keys: one ship foam model");
    else if (ship_waves_on || ship_foam_on || ship_patches_on)
    {
        if (ship_wake_keys == kShipWakeKeyCount && ship_top_keys == std::size(kShipWakeTopKeys) &&
            (ship_patches || ship_crest_keys == std::size(kShipCrestFoamKeys)) &&
            ship_look_keys == kPeriods * kShipFoamKeyCount)
        {
            if (!ship_waves_on)
                ship_wake.wave_height = 0.0f;
            if (!ship_foam_on) // the patch model has neither crest nor contact foam
            {
                ship_wake.foam_strength = 0.0f;
                ship_wake.contact_strength = 0.0f;
            }
            out.ship_wake = ship_wake;
            if (ship_patches_on)
            {
                if (patch_keys != std::size(kShipFoamPatchKeys) + std::size(kShipFoamPatchCounts))
                    reader.Error("$.fft_ship_foam", "enabled without all of the patches' keys");
                else if (!(patches.near_distance < patches.far_distance && patches.minimum_speed < patches.full_speed &&
                           patches.maximum_patches > 0 && patches.maximum_ships > 0 && patches.lifetime > 0.0f &&
                           patches.eddy_size > 0.0f && patches.emission_rate > 0.0f &&
                           patches.animation_duration > 0.0f && patches.detail_world_size > 0.0f &&
                           patches.detail_near_distance < patches.detail_far_distance))
                    reader.Error("$.fft_ship_foam", "the near distance not below the far one, the minimum speed not "
                                                    "below the full one, no patches or ships, or a lifetime, eddy "
                                                    "size, emission rate, animation duration or detail square not "
                                                    "above 0, or the detail's near distance not below its far one");
                else
                    out.ship_foam_patches = patches;
            }
        }
        else
            reader.Error("$", "fft_ship_waves_enabled, fft_ship_foam_enabled or fft_ship_foam's enabled without all "
                              "of fft_ship_wake's, the ship foam's and the periods' ship_foam_* keys");
    }
    if (island_waves)
    {
        if (island_keys == std::size(kIslandKeys) && island.outer_distance > island.inner_distance)
            out.island_waves = island;
        else
            reader.Error("$", "fft_island_waves_enabled without all of its keys, or the outer distance not beyond the "
                              "inner");
    }
    if (caustics_on)
    {
        if (caustics_keys == std::size(kCausticsKeys) && caustics.world_size > 0.0f && caustics.depth_fade > 0.0f &&
            caustics.shore_depth > 0.0f)
            out.caustics = caustics;
        else
            reader.Error("$", "fft_caustics_enabled without all of its keys, or a pattern size, depth fade or shore "
                              "depth not above 0");
    }
    // Both rise at a speed, dry over a time and soften by an edge, all above 0.
    if (shore_wet_on)
    {
        if (shore_wet_keys == std::size(kShoreWetnessKeys) && shore_wet.speed > 0.0f && shore_wet.drying > 0.0f &&
            shore_wet.film_drying > 0.0f && shore_wet.edge > 0.0f)
            out.shore_wetness = shore_wet;
        else
            reader.Error(
                "$", "fft_shore_wetness_enabled without all of its keys, or a speed, drying time or edge not above 0");
    }
    // The swash runs over the shore's wetness (the same water and ground), its foam lives and its pattern repeats
    // over spans above 0.
    if (swash_keys == std::size(kShoreSwashKeys) + 1 && out.shore_wetness && swash.lifetime > 0.0f &&
        swash.draw_distance > 0.0f && swash.water_foam_scale > 0.0f && swash.parcel_size > 0.0f &&
        swash.parcel_lifetime > 0.0f)
        out.shore_swash = swash;
    else if (swash_keys > 0)
        reader.Error("$", "the swash's keys (fft_swash_*, swash_draw_distance, parcel_*, water_foam_*, contact_width) "
                          "not all present, without the shore's wetness, or a lifetime, draw distance, foam scale, "
                          "parcel size or parcel lifetime not above 0");
    if (characters_wet_on)
    {
        if (characters_wet_keys == std::size(kCharactersWetnessKeys) && characters_wet.speed > 0.0f &&
            characters_wet.drying > 0.0f && characters_wet.edge > 0.0f)
            out.characters_wetness = characters_wet;
        else
            reader.Error(
                "$", "characters_wetness_enabled without all of its keys, or a speed, drying time or edge not above 0");
    }
    if (shore_foam_keys == std::size(kShoreFoamKeys))
        out.shore_foam = shore_foam;
    else if (shore_foam_keys > 0)
        reader.Error("$", "the shore foam needs all of its fft_shore_foam_* keys");
    water.shallow_zone = zone_keys == 2;
    if (zone_keys == 1)
        reader.Error("$", "fft_shallow_color_radius and fft_shallow_color_fade need each other");
    water.clear = gains == kPeriods;
    water.near_objects = planar && enhanced;
    if (!water.clear || !refracts)
        water.refraction = 0.0f;
    if ((gains > 0 || water.shallow) && !water.clear)
        reader.Error("$", "water_turbid_gain in every period or in none, and fft_lagoon only with it");
    if (water_keys == std::size(kWaterKeys) && look_keys == kPeriods * kLookKeyCount)
        out.water = water;
    else
        reader.Error("$", "the water's look needs all of its keys at the top level and in every period");
    return out;
}

FftSeaAppearance BlendFftAppearance(const std::array<FftSeaAppearance, kPeriods> &appearance,
                                    const std::array<float, kPeriods> &shares)
{
    FftSeaAppearance out;
    float scattered_light = 0.0f;
    for (size_t p = 0; p < kPeriods; p++)
    {
        const FftSeaAppearance &look = appearance[p];
        const float w = shares[p];
        for (size_t i = 0; i < 3; i++)
        {
            out.foam_color[i] += w * look.foam_color[i];
            out.deep_color[i] += w * look.deep_color[i];
            out.shallow_color[i] += w * look.shallow_color[i];
            out.shore_foam_color[i] += w * look.shore_foam_color[i];
            out.ship_foam_fresh_color[i] += w * look.ship_foam_fresh_color[i];
            out.ship_foam_old_color[i] += w * look.ship_foam_old_color[i];
        }
        scattered_light += w * look.scattered_light;
        out.foam_brightness += w * look.foam_brightness;
        out.shore_foam_brightness += w * look.shore_foam_brightness;
        out.foam_roughness += w * look.foam_roughness;
        out.sea_foam_opacity += w * look.sea_foam_opacity;
        for (const LookKey &k : kLookKeys)
            out.*k.field += w * look.*k.field;
        for (const LookKey &k : kShipFoamKeys)
            out.*k.field += w * look.*k.field;
    }
    out.scattered_light = scattered_light;
    return out;
}
std::optional<FftShoreFoam> PlaceShoreFoam(const FftSeaSettings &settings, const SurfProfile &profile,
                                           std::vector<std::string> &unknown)
{
    if (!settings.shore_foam || settings.shore_swash)
        return settings.shore_foam;
    FftShoreFoam foam = *settings.shore_foam;
    for (const auto &[name, value] : profile.shore_foam)
    {
        const auto k = std::find_if(std::begin(kShoreFoamKeys), std::end(kShoreFoamKeys),
                                    [&](const ShoreFoamKey &key) { return name == key.name; });
        if (k == std::end(kShoreFoamKeys))
            unknown.push_back(name);
        else
            foam.*k->field = value;
    }
    foam.intensity *= profile.foam;
    foam.front_intensity *= profile.foam;
    return foam;
}
} // namespace storm::scene_data
