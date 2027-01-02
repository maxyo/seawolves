// The scene data parsers (src/libs/scene_data) on JSON written here; "[corpus]": every model material file, lighting
// preset, tone mapping, time of day, grass cover, atmosphere, interior lighting and baked irradiance file of the
// installed game in $STORM_GAME_DIR (not run without one).
#include "storm/scene_data/scene_data.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include <catch2/catch.hpp>

using namespace storm::scene_data;

namespace
{
bool contains(const std::vector<std::string> &list, const std::string &value)
{
    return std::find(list.begin(), list.end(), value) != list.end();
}

std::string lower(std::string text)
{
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string read(const std::filesystem::path &path)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

TEST_CASE("the texts of a model and what a hull's paint makes of its board")
{
    Report report;
    const ModelSidecar board = ParseModelSidecar(R"({
        "decor_paint_atlas": "Resource\\Textures\\board_paint.dds",
        "text_locators": {
            "ship_name": {"align": "right", "color": 4278255360, "fit": false, "font": "board_font", "relief": "engraved",
                          "texture_width": 512, "width": 1.5, "pom": true, "pom_steps": 32, "roughness": 1.5,
                          "glow": 1},
            "motto": {"source": "Ship.Motto"}
        }})",
                                                 report);
    CHECK(board.decor_paint_atlas == "Resource\\Textures\\board_paint.dds");
    REQUIRE(board.text_locators.size() == 2);
    const TextLocator &name = board.text_locators.at("ship_name");
    CHECK(name.source == "Ship.Name"); // the game's own rule for that locator
    CHECK(board.text_locators.at("motto").source == "Ship.Motto");
    CHECK(name.font == "board_font");
    CHECK(name.align == TextLocator::Align::Right);
    CHECK(name.relief == TextLocator::Relief::Engraved);
    CHECK(name.color == 0xFF00FF00u);
    CHECK_FALSE(name.fit);
    CHECK(name.texture_width == 512);
    CHECK(name.texture_height == 256);
    CHECK(name.width == 1.5f);
    CHECK(name.parallax);
    CHECK(name.roughness == 1.0f); // out of range: reported, the default kept
    CHECK(report.errors.size() == 1);
    CHECK(report.unknown_keys == std::vector<std::string>{"$.text_locators.ship_name.glow"});

    Report paint;
    const auto decor = ParseHullDecor(R"({"colors": ["#000000"], "decor": {
        "board_01": "#594332",
        "board_02": {"color": "#0a0B0c", "text_locators": {"ship_name": {"color": 4294960053}}},
        "board_03": "brown"}})",
                                      paint);
    CHECK(decor.at("board_01").color == std::array<uint8_t, 3>{0x59, 0x43, 0x32});
    CHECK(decor.at("board_02").color == std::array<uint8_t, 3>{10, 11, 12});
    CHECK(decor.at("board_02").text_colors.at("ship_name") == 4294960053u);
    CHECK_FALSE(decor.at("board_03").color);
    CHECK(paint.errors.size() == 1);
}

TEST_CASE("model materials")
{
    const char *json = R"({
      "models": {
        "Crate": {"reflection": 1, "alpha": 0, "rma_texture": "Resource\\Textures\\Props\\Crate_RMA.dds",
                  "normal_texture": "Resource\\Textures\\Props\\Crate_nom.dds", "path_preset": "Props",
                  "metallic": 0.0, "roughness": 0.5, "sparkle": true},
        "Ground": {"layer_material": 1, "base_tiling": 4, "normal_strength": 1.5,
                   "mask_texture": "Resource\\Textures\\ground_mask.dds",
                   "r_albedo_texture": "a.dds", "r_normal_texture": "an.dds", "r_rma_texture": "ar.dds", "r_tiling": 8,
                   "g_albedo_texture": "b.dds", "g_tiling": 2.5, "b_rma_texture": "cr.dds", "x_tiling": 3}
      },
      "walkCutout": {"Radius": 1.0},
      "lod": {"profile": "SmallProps"}
    })";
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(json, report);
    REQUIRE(report.ok());
    CHECK(sidecar.lod_profile == "SmallProps");
    REQUIRE(sidecar.models.size() == 2);
    const ModelMaterial &crate = sidecar.models.at("Crate");
    CHECK((crate.reflection && !crate.alpha && crate.path_preset == "Props"));
    CHECK(crate.rma_texture == "Resource\\Textures\\Props\\Crate_RMA.dds");
    CHECK((crate.metallic == 0.0f && crate.roughness == 0.5f && !crate.emission));
    const ModelMaterial &ground = sidecar.models.at("Ground");
    CHECK((ground.layer_material && ground.base_tiling == 4 && ground.normal_strength == 1.5f));
    CHECK((ground.layers[0].albedo == "a.dds" && ground.layers[0].rma == "ar.dds" && ground.layers[0].tiling == 8));
    CHECK((ground.layers[1].tiling == 2.5f && ground.layers[2].rma == "cr.dds" && ground.layers[2].tiling == 1));
    CHECK(contains(report.unknown_keys, "$.models.Crate.sparkle"));
    CHECK(contains(report.unknown_keys, "$.models.Ground.x_tiling"));
    CHECK(contains(report.unknown_keys, "$.walkCutout"));

    Report wrong;
    const ModelSidecar typed = ParseModelSidecar(R"({"models": {"A": {"alpha": 2, "rma_texture": 5}}})", wrong);
    CHECK((wrong.errors.size() == 2 && typed.models.size() == 1 && !typed.models.at("A").alpha));
    Report broken;
    ParseModelSidecar("{\"models\": ", broken);
    CHECK(broken.errors.size() == 1);
}

TEST_CASE("model materials: an atlas colour texture and its region")
{
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(
        R"({"models": {"Tent": {"albedo_texture": "Props/Atlas.dds",
                                "uv_region": {"from": [0, 0, 1, 1], "to": [0.25, 0.5, 0.75, 1.0]}},
                       "Half": {"uv_region": {"from": [0.5, 0, 1, 0.5], "to": [0, 0, 1, 1]}}}})",
        report);
    REQUIRE(report.ok());
    const ModelMaterial &tent = sidecar.models.at("Tent");
    CHECK(tent.albedo_texture == "Props/Atlas.dds");
    REQUIRE(tent.albedo_uv);
    CHECK((*tent.albedo_uv == std::array<float, 4>{0.5f, 0.5f, 0.25f, 0.5f}));
    // (0.5, 0) .. (1, 0.5) onto the whole texture: u' = 2u - 1, v' = 2v.
    CHECK((*sidecar.models.at("Half").albedo_uv == std::array<float, 4>{2.0f, 2.0f, -1.0f, 0.0f}));

    for (const char *region :
         {R"({"from": [0, 0, 1, 1], "to": [0.5, 0, 0.5, 1]})", R"({"from": [0, 0, 1, 1], "to": [1, 0, 0, 1]})",
          R"({"from": [0, 0, 0, 1], "to": [0, 0, 1, 1]})", R"({"to": [0, 0, 1, 1]})"})
    {
        Report wrong;
        const ModelSidecar bad =
            ParseModelSidecar(std::string(R"({"models": {"A": {"uv_region": )") + region + "}}}", wrong);
        CHECK(wrong.errors.size() == 1);
        CHECK(!bad.models.at("A").albedo_uv);
    }
}

TEST_CASE("model materials: maps packed into the normal map")
{
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(
        R"({"models": {"wall": {"material_packing": "aa_nrm", "normal_texture": "w_NRM.dds"},
                       "sand": {"material_packing": "ah_nra", "normal_texture": "s.dds"}, "plain": {}}})",
        report);
    REQUIRE((report.ok() && report.unknown_keys.empty()));
    CHECK(sidecar.models.at("wall").packed_normal);
    CHECK((!sidecar.models.at("sand").packed_normal && !sidecar.models.at("plain").packed_normal));
    for (const char *wrong : {R"({"models": {"a": {"material_packing": "nrm", "normal_texture": "w.dds"}}})",
                              R"({"models": {"a": {"material_packing": "aa_nrm"}}})",
                              R"({"models": {"a": {"material_packing": "aa_nrm", "normal_texture": "w.dds",
                                                   "rma_texture": "r.dds"}}})"})
    {
        Report errors;
        CHECK(!ParseModelSidecar(wrong, errors).models.at("a").packed_normal);
        CHECK(errors.errors.size() == 1);
    }
}

TEST_CASE("model materials: the world map's sea")
{
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(
        R"({"models": {"sea": {"wdm_material": 1, "ocean_mask": "WorldMap/mask.dds", "small_normal_map": "s.dds",
                               "foam_noise_map": "f.dds", "cloud_texture": "c.dds"}, "land": {}}})",
        report);
    REQUIRE((report.ok() && report.unknown_keys.empty()));
    const ModelMaterial &sea = sidecar.models.at("sea");
    CHECK((sea.wdm_material && sea.ocean_mask == "WorldMap/mask.dds" && sea.small_normal_map == "s.dds"));
    CHECK((sea.foam_noise_map == "f.dds" && sea.cloud_texture == "c.dds" && sea.medium_normal_map.empty()));
    CHECK(!sidecar.models.at("land").wdm_material);
}

TEST_CASE("mesh LOD profiles")
{
    Report report;
    const MeshLodProfiles file = ParseMeshLodProfiles(R"({
      "profiles": {
        "Default": {"hysteresis": 0.1, "screen_size": [0.12, 0.06, 0.03], "transition_ms": 256.0},
        "Rising": {"screen_size": [0.1, 0.2]},
        "Empty": {"screen_size": []}
      },
      "schema_version": 1
    })",
                                                      report);
    const MeshLodProfile &profile = file.profiles.at("Default");
    CHECK((profile.screen_size == std::vector<float>{0.12f, 0.06f, 0.03f} && profile.hysteresis == 0.1f &&
           profile.transition_ms == 256.0f));
    // A list that does not fall, or holds no level, is refused with an error rather than half used.
    CHECK((file.profiles.size() == 1 && report.errors.size() == 2));

    Report none;
    const ModelSidecar sidecar = ParseModelSidecar(R"({"lod": null, "models": {}})", none);
    CHECK((none.ok() && none.unknown_keys.empty() && sidecar.lod_profile.empty()));
}

TEST_CASE("a strip of running water is known by its vertices")
{
    using namespace storm::scene_data;
    for (const float code : {-4101.0f, -4102.375f, -4103.0f, -50194.0f, -8193.0f})
        CHECK(RunningWaterStrip(code));
    for (const float code : {-2.126f, 0.3f, 3.5f, -4100.0f, -4104.0f, -8192.0f, -90000.0f})
        CHECK_FALSE(RunningWaterStrip(code));
    // A plain strip runs the way it descends, along v where it is level.
    const std::array<std::array<float, 2>, 3> uphill{{{-2.0f, 0.7f}, {1.0f, 2.4f}, {18.0f, 4.0f}}};
    const std::array<std::array<float, 2>, 3> downhill{{{-2.0f, 4.0f}, {1.0f, 2.4f}, {18.0f, 0.7f}}};
    const std::array<std::array<float, 2>, 2> level{{{0.0f, 1.8f}, {9.0f, 1.8f}}};
    CHECK(PlainStripFlow(uphill) < 0.0f);
    CHECK(PlainStripFlow(downhill) > 0.0f);
    CHECK(PlainStripFlow(level) > 0.0f);
}

TEST_CASE("model material textures and the keys the renderer does not draw")
{
    CHECK(MaterialTextureName("Resource\\Textures\\Props\\Box_RMA.dds") == "Props\\Box_RMA.dds");
    CHECK(MaterialTextureName("resource/textures/base_nom.tga.tx") == "base_nom.tga.tx");
    CHECK_FALSE(MaterialTextureName("Resource\\Models\\Box.gm"));
    CHECK_FALSE(MaterialTextureName("Resource\\Textures\\"));
    CHECK(MaterialTextureName("Props\\MarketFrame2_nom.dds") == "Props\\MarketFrame2_nom.dds");
    CHECK(MaterialTextureName("buildings/Residence3_1_rma.dds") == "buildings\\Residence3_1_rma.dds");
    CHECK_FALSE(MaterialTextureName(""));
    ModelMaterial material;
    material.rma_texture = "Resource\\Textures\\a_RMA.dds";
    material.alpha = true;
    CHECK(UndrawnMaterialKeys(material, false).empty());
    material.animation = "plant"; // drawn: the wind bends it
    CHECK(UndrawnMaterialKeys(material, false).empty());
    material.animation = "river"; // drawn on a strip that carries its flow, not on a textured fall
    CHECK(UndrawnMaterialKeys(material, true).empty());
    CHECK(UndrawnMaterialKeys(material, false) == std::vector<std::string>{"animation"});
    material.animation = "flag";
    material.layer_material = true;
    material.reflection = true;
    const std::vector<std::string> undrawn = UndrawnMaterialKeys(material, false);
    CHECK(undrawn.size() == 2);
    CHECK(contains(undrawn, "animation"));
    CHECK(contains(undrawn, "reflection"));
}

TEST_CASE("lighting presets")
{
    const char *json = R"({
      "schemaVersion": 2, "presetName": "Test", "weatherType": "rain", "sourcePresetName": "Base", "grass_preset": "grass1", "locationId": ["A_town", "B_port"], "ambient_light": false,
      "sun_azimuth": 120, "sun_height": 35.5,
      "good_rays": {"enabled": true, "density": 0.5, "intensity": 1, "length": 2, "quality": 3},
      "hours": {
        "0": {"ambient": {"color": [0.1, 0.2, 0.3], "intensity": 0.5},
              "sun": {"color": [1, 1, 1], "intensity": 0.01},
              "bloom": {"intensity": 2.0, "treshold": 1.0, "soft_treshold": 0.5},
              "emission": 1.0, "exposure": 1.5, "hdr_texture": "resource/lighting/Night.hdr",
              "shadow": {"ao": 0.8},
              "fog": {"color": [0.5, 0.5, 0.6], "density": 0.02},
              "point": {"torch": {"color": [1, 0.5, 0.2], "intensity": 3}, "candle": {"color": [1, 1, 0], "intensity": 1}},
              "sea": {"color": [0, 0.1, 0.2], "params": [1, 2, 3], "sky": {"color": [0.3, 0.3, 0.4]}}},
        "13": {"exposure": 2, "rain": 1, "ambient": {"color": [1, 2]}},
        "24": {}
      }
    })";
    Report report;
    const LightingPreset preset = ParseLightingPreset(json, report);
    CHECK(report.errors.size() == 2); // hour "24", a colour of two numbers
    CHECK(contains(report.unknown_keys, "$.hours.13.rain"));
    CHECK((preset.schema_version == 2 && preset.preset_name == "Test" && preset.location_ids.size() == 2));
    CHECK((preset.weather_type == "rain" && preset.source_preset_name == "Base"));
    CHECK_FALSE(preset.ambient_light);
    CHECK((preset.god_rays && preset.god_rays->quality == 3));
    CHECK((preset.sun_azimuth == 120.0f && preset.sun_height == 35.5f));
    CHECK((preset.hours[0] && preset.hours[13] && !preset.hours[1]));
    const LightingHour &night = *preset.hours[0];
    CHECK((night.ambient_color[2] == 0.3f && night.ambient_intensity == 0.5f && night.sun_intensity == 0.01f));
    CHECK((night.bloom_intensity == 2 && night.bloom_threshold == 1 && night.bloom_soft_threshold == 0.5f));
    CHECK((night.exposure == 1.5f && night.shadow_ao == 0.8f && night.hdr_texture == "resource/lighting/Night.hdr"));
    CHECK((night.fog && night.fog->density == 0.02f));
    CHECK((night.point_lights.size() == 2 && night.point_lights.at("torch").intensity == 3));
    CHECK((night.sea && night.sea->params[2] == 3 && night.sea->sky_color[2] == 0.4f && !night.sea->deep_color));
    CHECK((preset.hours[13]->exposure == 2 && !preset.hours[13]->fog));
}

TEST_CASE("point light groups lit by the hour")
{
    Report report;
    const LightingPreset preset =
        ParseLightingPreset(R"({"point_lights": {"Candle": [], "torchlight": [{"from": 0, "to": 24}],
        "lantern": [{"from": 19.3, "to": 6}], "lamp": [{"from": 8, "to": 10}, {"from": 20, "to": 22}]}})",
                            report);
    CHECK(report.errors.empty());
    const auto &lit = preset.point_light_hours;
    CHECK_FALSE(PointLightGroupLit(lit, "candle", 12.0f)); // listed without hours: never lit
    CHECK(PointLightGroupLit(lit, "TORCHLIGHT", 23.9f));
    CHECK(PointLightGroupLit(lit, "lantern", 2.0f)); // over midnight
    CHECK_FALSE(PointLightGroupLit(lit, "lantern", 19.2f));
    CHECK_FALSE(PointLightGroupLit(lit, "lantern", 12.0f));
    CHECK(PointLightGroupLit(lit, "lamp", 21.0f));
    CHECK_FALSE(PointLightGroupLit(lit, "lamp", 10.0f)); // the end hour is out
    CHECK(PointLightGroupLit(lit, "heater", 12.0f));     // a group the preset does not list
    Report wrong;
    ParseLightingPreset(R"({"point_lights": {"a": [{"from": 30, "to": 2}], "b": 5}})", wrong);
    CHECK(wrong.errors.size() == 2);
}

TEST_CASE("tone mapping")
{
    Report report;
    const ToneMapping tone = ParseToneMapping(
        R"({"type": "aces", "version": 1, "exposure_ev": -0.5, "contrast": 1.1, "lift": [0, 0, 0.1], "vignette": 1})",
        report);
    CHECK(report.ok());
    CHECK((tone.type == "aces" && tone.version == 1 && tone.exposure_ev == -0.5f && tone.contrast == 1.1f));
    CHECK((tone.lift[2] == 0.1f && tone.gain[0] == 1.0f));
    CHECK(contains(report.unknown_keys, "$.vignette"));
    // Which formulas the camera's data is for, by its shader's source.
    CHECK(!CameraGradesLuminance("float c = (log2(x) + 9.72) / 17.52;"));
    CHECK(CameraGradesLuminance("float d = log2(dot(c, w) / 0.18);"));
}

namespace
{
// A period of time_of_day.json with every key; `exposure` is its base_exposure.
std::string Period(const char *light, float exposure)
{
    return std::string(R"({"light_color": )") + light + R"(, "light_intensity": 2, "sky_day_radiance": [1, 2, 3],
        "sky_night_radiance": [0.01, 0.02, 0.03], "sky_fill_color": [1, 1, 1], "sky_fill_intensity": 1,
        "diffuse_sky_tint": [1, 1, 1], "ground_color": [0.9, 0.8, 0.6], "ground_intensity": 0.5,
        "base_exposure": )" +
           std::to_string(exposure) + R"(, "camera": {"type": "aces", "version": 1, "contrast": 0.7}})";
}

std::string TimeOfDayJson(const std::string &transitions, float night_exposure)
{
    return R"({"version": 1, "enabled": true, "transition_hours": )" + transitions + R"(,
        "celestial": {"moon_overlap_hours": 2, "handoff_hours": 0.5, "twilight_hours": 0.4, "shadow_morning_hour": 6.25,
                      "shadow_evening_hour": 20, "shadow_morning_fade_minutes": 1, "shadow_evening_fade_minutes": 1},
        "presets": {"dawn": )" +
           Period("[1, 0.7, 0.5]", 2) + R"(, "day": )" + Period("[1, 1, 1]", 2) + R"(, "sunset": )" +
           Period("[1, 0.6, 0.4]", 1) + R"(, "night": )" + Period("[0.1, 0.2, 0.6]", night_exposure) + "}}";
}
} // namespace

TEST_CASE("time of day")
{
    Report report;
    const TimeOfDay day = ParseTimeOfDay(TimeOfDayJson("[5, 7, 8, 10, 17, 18, 19, 20]", 1), report);
    CHECK(report.ok());
    CHECK((day.enabled && day.version == 1 && day.transition_hours[7] == 20 && day.celestial.handoff_hours == 0.5f));
    CHECK((day.periods[kDawn].light_color[1] == 0.7f && day.periods[kNight].light_color[2] == 0.6f));
    CHECK((day.periods[kDay].sky_day_radiance[2] == 3 && day.periods[kSunset].camera.contrast == 0.7f));
    CHECK((day.sun_height == 63.0f && day.sun_azimuth == 54.0f)); // the game's engine's own without the keys
    std::string arc = TimeOfDayJson("[5, 7, 8, 10, 17, 18, 19, 20]", 1);
    arc.insert(1, R"("sun_height": 35, "sun_azimuth": 270, )");
    CHECK(day.periods[kNight].shadow_strength == 1.0f); // full without the key
    arc.insert(arc.find("\"night\": {") + 10, R"("shadow_strength": 0.86, )");
    const TimeOfDay turned = ParseTimeOfDay(arc, report);
    CHECK((report.ok() && turned.sun_height == 35.0f && turned.sun_azimuth == 270.0f));
    CHECK((turned.periods[kNight].shadow_strength == 0.86f && turned.periods[kDay].shadow_strength == 1.0f));

    Report backwards;
    ParseTimeOfDay(TimeOfDayJson("[5, 7, 8, 10, 17, 18, 21, 20]", 1), backwards);
    CHECK(backwards.errors.size() == 1);
    Report dark;
    ParseTimeOfDay(TimeOfDayJson("[5, 7, 8, 10, 17, 18, 19, 20]", 0), dark); // log2 of 0
    CHECK(dark.errors.size() == 1);
    Report missing;
    ParseTimeOfDay(R"({"version": 1, "enabled": true, "transition_hours": [1, 2, 3, 4, 5, 6, 7, 8]})", missing);
    CHECK((missing.errors.size() == 2 && contains(missing.errors, "$.presets: missing")));

    // An atmosphere with a time of day of its own.
    Report nested;
    const Atmosphere sea = ParseAtmosphere(
        R"({"version": 1, "time_of_day": )" + TimeOfDayJson("[5, 7, 8, 10, 17, 18, 19, 20]", 1) + "}", nested);
    CHECK((nested.ok() && nested.unknown_keys.empty()));
    REQUIRE(sea.time_of_day);
    CHECK((sea.time_of_day->enabled && sea.time_of_day->periods[kDawn].light_color[1] == 0.7f));
    Report nested_wrong;
    ParseAtmosphere(R"({"time_of_day": {"version": 1}})", nested_wrong);
    CHECK(contains(nested_wrong.errors, "$.time_of_day.presets: missing"));
}

TEST_CASE("the main menu's light")
{
    Report report;
    const MenuLighting menu = ParseMenuLighting(R"({"hour": 14.5, "sun_azimuth": 315, "sun_height": 42})", report);
    CHECK((report.ok() && menu.hour == 14.5f && menu.sun_azimuth == 315.0f && menu.sun_height == 42.0f));
    Report wrong;
    ParseMenuLighting(R"({"hour": 25, "sun_azimuth": 315})", wrong);
    CHECK(wrong.errors.size() == 2);
}

TEST_CASE("atmosphere")
{
    const auto fog = [](float attenuation, float top) {
        return R"({"attenuation_distance": )" + std::to_string(attenuation) +
               R"(, "base_height": 0, "maximum_height": )" + std::to_string(top) +
               R"(, "start_distance": 10, "max_distance": 1e5, "max_opacity": 0.9, "mip_near": 0, "mip_far": 100,
                  "mip_max": 0, "color": [0.6, 0.3, 0.2], "tint": [1, 1, 1], "sky_color": false})";
    };
    const auto json = [&](float night_attenuation) {
        const std::string periods = R"({"Morning": )" + fog(120, 30) + R"(, "Day": )" + fog(1000, 33) +
                                    R"(, "Evening": )" + fog(400, 96) + R"(, "Night": )" + fog(night_attenuation, 20) +
                                    "}";
        const char *haze_color = R"({"tint": [1, 1, 1], "radiance": [0.5, 0.7, 0.9], "brightness": 0.9})";
        const auto cloud = [](float opacity) {
            return R"({"intensity": 2, "opacity": )" + std::to_string(opacity) +
                   R"(, "edge_lighting_strength": 1, "reflection_strength": 0.2, "moon_intensity": 1,
                "sun_transmission_strength": 2, "moon_transmission_strength": 5, "sun_transmission_radius": 19,
                "moon_transmission_radius": 15, "sun_intensity": 1, "ambient_intensity": 3, "sky_tint": 0.6,
                "lighting_contrast": 1.6, "twilight_sun_multiplier": 1, "twilight_base_lighting": 2, "twilight_warmth": 1,
                "twilight_edge_color": 0.2, "twilight_opposite_strength": 0.8, "twilight_transition_width": 131,
                "twilight_ambient_intensity": 1.4, "twilight_tint": [0.4, 0.5, 0.7]})";
        };
        const std::string clouds = R"({"version": 1, "enabled": true, "rotation_speeds": [0.1, 0.3, 1],
            "layers": {"cirrus": ["high.bmsky"], "cumulus": ["a.bmsky", "b.bmsky"], "rain": []},
            "periods": {"dawn": )" +
                                   cloud(0.67f) + R"(, "day": )" + cloud(0.28f) + R"(, "sunset": )" + cloud(0.53f) +
                                   R"(, "night": )" + cloud(1.0f) + "}}";
        return R"({"version": 1, "textured_clouds": )" + clouds + R"(,
            "horizon_haze": {"enabled": true, "sky_color": true, "intensity": 1, "sea_width_degrees": 30,
                "sky_width_degrees": 8.6, "edge_fade": 1, "sea_start": 0, "sea_fade": 2000, "sample_elevation_degrees": 1.4,
                "transition_hours": [5, 7, 8, 10, 17, 18, 19, 20],
                "colors": {"Dawn": )" +
               std::string(haze_color) + R"(, "Day": )" + haze_color + R"(, "Sunset": )" + haze_color +
               R"(, "Night": )" + haze_color + R"(}},
            "height_fog": {"enabled": true, "profiles": {"Land": {"enabled": true,
                "transition_hours": [5, 7, 8, 10, 17, 18, 19, 20], "periods": )" +
               periods + "}}}}";
    };
    Report report;
    const Atmosphere atmosphere = ParseAtmosphere(json(30), report);
    CHECK(report.ok());
    REQUIRE((atmosphere.horizon_haze && atmosphere.land && !atmosphere.sea && atmosphere.height_fog &&
             atmosphere.textured_clouds));
    CHECK((atmosphere.textured_clouds->enabled && atmosphere.textured_clouds->rotation_speeds[1] == 0.3f &&
           atmosphere.textured_clouds->periods[kDay].opacity == 0.28f &&
           atmosphere.textured_clouds->periods[kNight].twilight_tint[2] == 0.7f));
    CHECK((atmosphere.textured_clouds->layer_files[0] == std::vector<std::string>{"high.bmsky"} &&
           atmosphere.textured_clouds->layer_files[1] == std::vector<std::string>{"a.bmsky", "b.bmsky"} &&
           atmosphere.textured_clouds->layer_files[2].empty()));
    CHECK((atmosphere.horizon_haze->sky_width_degrees == 8.6f &&
           atmosphere.horizon_haze->colors[kNight].brightness == 0.9f));
    CHECK((atmosphere.land->periods[kNight].attenuation_distance == 30 &&
           atmosphere.land->periods[kSunset].maximum_height == 96));
    CHECK(!atmosphere.sky_appearance);
    Report graded;
    const Atmosphere sky = ParseAtmosphere(R"({"version": 1, "sky_appearance": {"version": 1, "enabled": true,
        "periods": {"dawn": {"solar_glow_strength": 16, "solar_glow_radius_deg": 3}, "day": {"exposure_ev": -0.39,
        "tint": [0.7, 0.9, 1], "contrast": 1.2}, "sunset": {}, "night": {"saturation": 0.7, "haze": 1}}}})",
                                           graded);
    CHECK((graded.ok() && contains(graded.unknown_keys, "$.sky_appearance.periods.night.haze")));
    REQUIRE((sky.sky_appearance && sky.sky_appearance->enabled));
    const auto &looks = sky.sky_appearance->periods;
    CHECK((looks[kDay].exposure_ev == -0.39f && looks[kDay].tint[0] == 0.7f && looks[kDay].saturation == 1.0f));
    CHECK((looks[kDawn].solar_glow_radius_deg == 3.0f && looks[kNight].saturation == 0.7f));
    Report zero;
    ParseAtmosphere(json(0), zero); // a density of 1 / 0
    CHECK(zero.errors.size() == 1);
}

TEST_CASE("atmosphere: the sun and moon shafts")
{
    const auto json = [](const std::string &length) {
        return R"({"version": 1, "light_shafts": {"enabled": true, "sun_radius": 0.06, "moon_radius": 0.075,
            "near_fade": 20, "sun_intensity": {"Morning": 1.0, "Day": 1.2, "Evening": 1.4, "Night": 1.6},
            "moon_intensity": {"Morning": 0.1, "Day": 0.12, "Evening": 0.14, "Night": 0.16},
            "length": {"Morning": 1, "Day": 0.9, "Evening": 0.8, "Night": )" +
               length + R"(}, "falloff": {"Morning": 2, "Day": 2.5, "Evening": 3, "Night": 3.5},
            "transition_hours": [5, 6, 7, 9, 17, 18, 19, 20]}})";
    };
    Report report;
    const Atmosphere atmosphere = ParseAtmosphere(json("0.7"), report);
    CHECK(report.ok());
    REQUIRE(atmosphere.light_shafts);
    const LightShafts &shafts = *atmosphere.light_shafts;
    CHECK((shafts.enabled && shafts.sun_radius == 0.06f && shafts.moon_radius == 0.075f && shafts.near_fade == 20.0f));
    CHECK((shafts.sun_intensity[kDawn] == 1.0f && shafts.sun_intensity[kNight] == 1.6f &&
           shafts.moon_intensity[kSunset] == 0.14f && shafts.length[kNight] == 0.7f && shafts.falloff[kDay] == 2.5f));
    CHECK(shafts.transition_hours[7] == 20.0f);
    Report beyond;
    ParseAtmosphere(json("1.5"), beyond); // a length past the light
    CHECK(beyond.errors.size() == 1);
}

TEST_CASE("fft sea settings")
{
    // The water's look: all of its keys at the top level and in every period, or a reported error.
    const std::string foam_look = R"("foam_color": [0.5, 0.5, 0.5], "foam_brightness": 0.8, "foam_roughness": 0.4,
                                "sea_foam_opacity": 0.6)";
    const std::string look = foam_look + R"(, "deep_color": [0, 0.1, 0.2], "shallow_color": [0, 0.4, 0.3],
        "water_brightness": 0.25, "reflection_intensity": 0.8, "reflection_clarity": 1, "reflection_distortion": 0.7,
        "reflection_sky_brightness": 0.7, "reflection_fresnel_power": 6, "reflection_facing_strength": 0.03,
        "reflection_grazing_limit": 0.35, "reflection_brightness_limit": 1, "reflection_object_strength": 3,
        "sun_glare_intensity": 12,
        "sun_glare_sharpness": 1500, "sun_glare_brightness_limit": 64, "moon_glare_intensity": 4,
        "moon_glare_sharpness": 2500, "moon_glare_brightness_limit": 64)";
    const auto periods = [](const std::string &each) {
        return R"("appearance": {"dawn": {)" + each + R"(}, "day": {)" + each + R"(}, "sunset": {)" + each +
               R"(}, "night": {)" + each + "}}";
    };
    const std::string appearance = periods(look);
    const std::string caps = R"("fft_sea_foam_enabled": true, "fft_sea_foam_threshold": 0.3,
        "fft_sea_foam_softness": 0.2, "fft_sea_foam_strength": 0.5, "fft_sea_foam_source": 1.5,
        "fft_sea_foam_generation": 5, "fft_sea_foam_decay": 1.5, "fft_foam_pattern_world_size": 3,
        "fft_foam_cutoff": 0.25, "fft_foam_softness": 0.9, "fft_foam_fade_start": 80, "fft_foam_fade_end": 200)";
    const std::string waves = R"("fft_wind_speed": 12, "simulation": {
            "micro": {"size": 10, "speed": 1.5, "intensity": 0.5, "spatialScale": 0.5, "choppiness": 3},
            "main": {"size": 100, "speed": 0.5, "intensity": 1, "spatialScale": 2, "choppiness": 1},
            "macro": {"size": 400, "speed": 0.25, "intensity": 2, "spatialScale": 4, "choppiness": 0.5},
            "mainWarpStrength": 3, "mainWarpWorldSize": 40, "nearCascadeArea": 1})";
    const std::string water = R"("fft_deep_opacity": 0.95, "fft_shallow_opacity": 0.5, "fft_depth_opacity": 15,
        "fft_power_opacity": 1, "fft_color_depth": 30, "fft_color_depth_fade": 23, "fft_absorbtion": 1,
        "fft_shore_fade": 1, "fft_horizon_sea_strength": 1, "fft_horizon_sea_start": 0, "fft_horizon_sea_end": 2000)";
    const std::string simulation = waves + ", " + water;
    Report report;
    const FftSeaSettings sea = ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + caps + "}", report);
    CHECK(report.ok());
    CHECK(sea.wind_speed == 12.0f);
    CHECK(sea.micro.choppiness == 3.0f);
    CHECK(sea.main.spatial_scale == 2.0f);
    CHECK(sea.macro.size == 400.0f);
    CHECK(sea.macro.speed == 0.25f);
    CHECK(sea.main_warp_world_size == 40.0f);
    REQUIRE(sea.whitecaps);
    CHECK(sea.whitecaps->generation == 5.0f);
    CHECK(sea.whitecaps->fade_end == 200.0f);
    CHECK(sea.appearance[kSunset].foam_roughness == 0.4f);
    CHECK(sea.appearance[kNight].foam_color[1] == 0.5f);
    CHECK(report.unknown_keys.size() == 1); // nearCascadeArea
    CHECK(sea.water.horizon_end == 2000.0f);
    CHECK(sea.appearance[kDay].deep_color[2] == 0.2f);
    CHECK(sea.appearance[kDay].shallow_color[1] == 0.4f);
    CHECK(sea.water.color_depth_fade == 23.0f);
    CHECK(sea.appearance[kNight].moon_glare_sharpness == 2500.0f);
    CHECK(sea.appearance[kDay].reflection_object_strength == 3.0f);
    CHECK_FALSE(sea.script_wave_heights);
    CHECK_FALSE(sea.water.shallow_zone);
    // The shallow colour's zone about a location's origin: both of its keys, neither below 0.
    const auto zoned = [&](const std::string &keys) {
        Report zone;
        const FftWaterSettings w =
            ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + keys + "}", zone).water;
        CHECK(zone.unknown_keys.size() == 1); // nearCascadeArea
        return std::pair{zone.ok(), w};
    };
    const auto [zone_ok, zone] = zoned(R"("fft_shallow_color_radius": 500, "fft_shallow_color_fade": 300)");
    CHECK((zone_ok && zone.shallow_zone && zone.shallow_radius == 500.0f && zone.shallow_fade == 300.0f));
    CHECK_FALSE(zoned(R"("fft_shallow_color_radius": 500)").first);
    CHECK_FALSE(zoned(R"("fft_shallow_color_radius": 500, "fft_shallow_color_fade": -1)").first);
    // The light inside the water apart from its colours: in every period or in none; a place's shallows only with it.
    const auto cleared = [&](const std::string &gain, const std::string &keys) {
        Report clear;
        const FftSeaSettings settings =
            ParseFftSeaSettings("{" + simulation + ", " + periods(look + gain) + keys + "}", clear);
        return std::pair{clear.ok(), settings};
    };
    const std::string gain = R"(, "water_turbid_gain": 0.8)";
    const auto lagoon = [](const std::string &enabled, const std::string &red) {
        return R"(, "fft_lagoon": {"enabled": )" + enabled + R"(, "limit": 12, "red": )" + red +
               R"(, "green": 9, "blue": 7, "bend": 1, "scatter": 0.5, "tintAmount": 0.25, "tint": [0.1, 0.2, 0.3], "sun": 0.8, "sky": 2,)" +
               R"( "caustics": 0.7, "down": 0.9})";
    };
    CHECK_FALSE(sea.water.clear);
    const auto [clear_ok, clear] = cleared(gain, lagoon("true", "3"));
    CHECK((clear_ok && clear.water.clear && clear.water.shallow));
    CHECK(clear.appearance[kDay].scattered_light == Approx(0.4f));
    CHECK(clear.appearance[kDay].deep_color[2] == Approx(0.4f * 0.2f));
    CHECK(clear.appearance[kDay].shallow_color[1] == Approx(0.4f * 0.4f));
    CHECK((clear.water.shallow->limit == 12.0f && clear.water.shallow->half_red == 3.0f &&
           clear.water.shallow->half_blue == 7.0f && clear.water.shallow->tint_amount == 0.25f &&
           clear.water.shallow->tint[2] == 0.3f));
    CHECK((clear.water.shallow->sun == 0.8f && clear.water.shallow->sky == 2.0f &&
           clear.water.shallow->caustics == 0.7f && clear.water.shallow->down == 0.9f));
    // The waves bend what is seen through clear water only; near objects need both of the mirror's switches.
    const auto bends = [](const std::string &on) {
        return R"(, "fft_refraction_enabled": )" + on + R"(, "fft_refraction_strength": 200)";
    };
    CHECK(cleared(gain, bends("true")).second.water.refraction == 200.0f);
    CHECK(cleared(gain, bends("false")).second.water.refraction == 0.0f);
    CHECK(cleared("", bends("true")).second.water.refraction == 0.0f);
    const std::string planar = R"(, "fft_reflection_planar": true)";
    CHECK(cleared(gain, planar + R"(, "fft_reflection_enhanced": true)").second.water.near_objects);
    CHECK_FALSE(cleared(gain, planar).second.water.near_objects);
    CHECK(BlendFftAppearance(clear.appearance, {0.5f, 0.5f, 0.0f, 0.0f}).scattered_light == Approx(0.4f));
    const auto [off_ok, off_lagoon] = cleared(gain, lagoon("false", "3"));
    CHECK((off_ok && off_lagoon.water.clear && !off_lagoon.water.shallow));
    CHECK_FALSE(cleared("", lagoon("true", "3")).first);
    CHECK_FALSE(cleared(gain, lagoon("true", "0")).first);
    Report one_period;
    std::string one = appearance;
    one.insert(one.find(R"("day": {)") + 8, R"("water_turbid_gain": 0.8, )");
    ParseFftSeaSettings("{" + simulation + ", " + one + "}", one_period);
    CHECK_FALSE(one_period.ok());
    Report no_water;
    ParseFftSeaSettings("{" + waves + ", " + appearance + "}", no_water);
    CHECK_FALSE(no_water.ok());
    Report no_look;
    ParseFftSeaSettings("{" + simulation + ", " + periods(foam_look) + "}", no_look);
    CHECK_FALSE(no_look.ok());
    // A surf map's own foam holds over the settings', but not in settings whose shore's foam is the swash's.
    FftSeaSettings surf;
    SurfProfile map;
    map.foam = 0.5f;
    map.shore_foam = {{"fft_shore_foam_intensity", 3.0f}, {"fft_shore_foam_glitter", 1.0f}};
    std::vector<std::string> unknown;
    CHECK_FALSE(PlaceShoreFoam(surf, map, unknown));
    surf.shore_foam.emplace().front_intensity = 2.0f;
    const std::optional<FftShoreFoam> laced = PlaceShoreFoam(surf, map, unknown);
    CHECK((laced && laced->intensity == 1.5f && laced->front_intensity == 1.0f));
    CHECK(unknown == std::vector<std::string>{"fft_shore_foam_glitter"});
    surf.shore_foam->front_intensity = 0.0f;
    surf.shore_swash.emplace();
    const std::optional<FftShoreFoam> replaced = PlaceShoreFoam(surf, map, unknown);
    CHECK((replaced && replaced->intensity == 0.0f && replaced->front_intensity == 0.0f));
    // The engine's own settings (a game without its own takes them): complete, every key known.
    std::ifstream engine_file(STORM_DEFAULT_SEA);
    REQUIRE(engine_file);
    std::stringstream engine_text;
    engine_text << engine_file.rdbuf();
    Report engine_report;
    const FftSeaSettings engine = ParseFftSeaSettings(engine_text.str(), engine_report);
    CHECK(engine_report.ok());
    CHECK(engine_report.unknown_keys.empty());
    CHECK((engine.script_wave_heights && engine.water_follows_light && engine.whitecaps && engine.caustics &&
           engine.characters_wetness));
    CHECK_FALSE(engine.shore_foam);
    CHECK_FALSE(engine.ship_wake); // its hulls leave the renderer's trail of foam (fx::SeaWakes), no arms of waves
    // The height of the script waves, when the settings ask for it.
    Report scripted;
    CHECK(ParseFftSeaSettings("{" + simulation + ", " + appearance + R"(, "script_wave_heights": true})", scripted)
              .script_wave_heights);
    CHECK(scripted.ok());

    Report off;
    CHECK_FALSE(ParseFftSeaSettings("{" + simulation + ", " + appearance + R"(, "fft_sea_foam_enabled": false})", off)
                    .whitecaps);
    CHECK(off.ok());
    Report partial;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + R"(, "fft_sea_foam_enabled": true})", partial);
    CHECK_FALSE(partial.ok());
    // The caustics: all of their keys with fft_caustics_enabled, or an error.
    const std::string caustics = R"("fft_caustics_intensity": 2, "fft_caustics_world_size": 3.3,
        "fft_caustics_speed": 1, "fft_caustics_depth_fade": 14.6, "fft_caustics_cutoff": 0, "fft_caustics_softness": 0.2)";
    Report lit_floor;
    const FftSeaSettings under = ParseFftSeaSettings(
        "{" + simulation + ", " + appearance + R"(, "fft_caustics_enabled": true, )" + caustics + "}", lit_floor);
    CHECK(lit_floor.ok());
    REQUIRE(under.caustics);
    CHECK(under.caustics->world_size == 3.3f);
    CHECK(under.caustics->depth_fade == 14.6f);
    CHECK(under.caustics->shore_depth == 0.2f);
    // The depth over which they grow from the waterline: a game's own, above 0.
    Report shore_depth;
    const FftSeaSettings deeper =
        ParseFftSeaSettings("{" + simulation + ", " + appearance +
                                R"(, "fft_caustics_enabled": true, "fft_caustics_shore_depth": 1.5, )" + caustics + "}",
                            shore_depth);
    CHECK(shore_depth.ok());
    REQUIRE(deeper.caustics);
    CHECK(deeper.caustics->shore_depth == 1.5f);
    Report shore_depth_zero;
    ParseFftSeaSettings("{" + simulation + ", " + appearance +
                            R"(, "fft_caustics_enabled": true, "fft_caustics_shore_depth": 0, )" + caustics + "}",
                        shore_depth_zero);
    CHECK_FALSE(shore_depth_zero.ok());
    Report no_caustics;
    CHECK_FALSE(
        ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + caustics + "}", no_caustics).caustics);
    CHECK(no_caustics.ok());
    Report caustics_partial;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + R"(, "fft_caustics_enabled": true})", caustics_partial);
    CHECK_FALSE(caustics_partial.ok());
    // The wetness of the shore and of the characters: all of their keys with their enabled key, or an error.
    const std::string wetness = R"("fft_shore_wetness_enabled": true, "fft_shore_wetness_speed": 12.1,
        "fft_shore_wetness_drying": 10, "fft_shore_wetness_film_drying": 10, "fft_shore_wetness_darkening": 1,
        "fft_shore_wetness_roughness": 0.4, "fft_shore_wetness_edge": 0.4, "characters_wetness_enabled": true,
        "characters_wetness_speed": 4, "characters_wetness_drying": 20, "characters_wetness_darkening": 1.5,
        "characters_wetness_roughness": 0.5, "characters_wetness_edge": 0.1)";
    Report wet_report;
    const FftSeaSettings wet =
        ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + wetness + "}", wet_report);
    CHECK(wet_report.ok());
    REQUIRE((wet.shore_wetness && wet.characters_wetness));
    CHECK((wet.shore_wetness->darkening == 1.0f && wet.shore_wetness->roughness == 0.4f &&
           wet.shore_wetness->film_drying == 10.0f));
    CHECK((wet.characters_wetness->drying == 20.0f && wet.characters_wetness->edge == 0.1f));
    Report wet_partial;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + R"(, "fft_shore_wetness_enabled": true})", wet_partial);
    CHECK_FALSE(wet_partial.ok());
    // The swash: all of its keys with the shore's wetness, or an error (one missing, or without the wetness).
    const std::string swash = R"("fft_swash_ground_enabled": true, "fft_swash_opacity": 1, "fft_swash_lifetime": 2.4,
        "swash_draw_distance": 70, "parcel_size": 1.8, "parcel_push": 2, "parcel_return": 2, "parcel_lifetime": 0.51,
        "parcel_density": 0.76, "parcel_opacity": 0.97, "parcel_normal_smoothing": 0.94, "parcel_roughness": 0.52,
        "water_foam_amount": 0.85, "water_foam_scale": 0.49, "water_foam_normal": 0.39, "contact_width": 1.34)";
    Report swash_report;
    const FftSeaSettings swashed =
        ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + wetness + ", " + swash + "}", swash_report);
    CHECK(swash_report.ok());
    REQUIRE(swashed.shore_swash);
    CHECK((swashed.shore_swash->ground && swashed.shore_swash->draw_distance == 70.0f &&
           swashed.shore_swash->parcel_density == 0.76f && swashed.shore_swash->contact_width == 1.34f));
    CHECK_FALSE(wet.shore_swash);
    Report swash_partial;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + wetness + R"(, "contact_width": 1.34})",
                        swash_partial);
    CHECK_FALSE(swash_partial.ok());
    Report swash_dry;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + swash + "}", swash_dry);
    CHECK_FALSE(swash_dry.ok());
    // The ships' wake: fft_ship_wake's arms and keys, the top-level ship foam keys and every period's ship foam, with
    // its waves or its foam enabled; the foam disabled zeroes its strength.
    const std::string shape = R"({"height": 0.5, "width": 2, "length": 11, "angle": 44, "decay": 2, "hullFollow": 0,
        "tailWidth": 1.7, "offset": 0.35, "hullLength": 0.25})";
    const std::string arm = R"({"enabled": true, "minimumSpeed": 0.9, "slowSpeed": 7.4, "fastSpeed": 13.2,
        "offset": 0.9, "thickness": 1.5, "slow": )" +
                            shape + R"(, "fast": )" + shape + "}";
    const std::string wake = R"("fft_ship_waves_enabled": true, "fft_ship_foam_enabled": false,
        "fft_ship_wave_height": 1.76, "fft_ship_foam_strength": 2, "fft_ship_foam_bow_strength": 1,
        "fft_ship_foam_bow_width": 0.8, "fft_ship_foam_bow_decay": 3, "fft_ship_foam_stern_strength": 0.65,
        "fft_ship_foam_stern_width": 0.8, "fft_ship_foam_stern_decay": 1.5, "fft_ship_foam_keel_strength": 0.3,
        "fft_ship_foam_contact_strength": 0.18, "fft_ship_foam_radius": 0.48, "fft_ship_foam_crest_threshold": 0.055,
        "fft_object_foam_texture_scale": 16.4, "fft_ship_wake": {"bow": )" +
                             arm + R"(, "stern": )" + arm + R"(, "keel": )" + arm +
                             R"(, "bowBendStartSpeed": 8.8, "bowBendEndSpeed": 13.8,
        "bowBendPower": 2.3, "bowTipOffset": 1.1, "bowHullReach": 0.11, "bowFlareStart": 0.29, "bowFlareSmoothing": 1,
        "sternSeparation": 0.25, "keelCrest": 0.27, "keelTrough": 0.4, "keelCrestLength": 0.15,
        "keelTroughLength": 0.14, "minimumWorldSize": 128})";
    const std::string ship_look = look + R"(, "ship_foam_fresh_color": [0.76, 0.76, 0.76],
        "ship_foam_old_color": [0.34, 0.34, 0.34], "ship_foam_brightness": 0.54, "ship_foam_fresh_roughness": 0.475,
        "ship_foam_old_roughness": 0, "ship_foam_opacity": 0.68)";
    const std::string ship_appearance = periods(ship_look);
    Report waked;
    const FftSeaSettings ships =
        ParseFftSeaSettings("{" + simulation + ", " + ship_appearance + ", " + wake + "}", waked);
    CHECK(waked.ok());
    REQUIRE(ships.ship_wake);
    CHECK((ships.ship_wake->wave_height == 1.76f && ships.ship_wake->foam_strength == 0.0f));
    CHECK((ships.ship_wake->keel.fast.hull_length == 0.25f && ships.ship_wake->bow.thickness == 1.5f));
    CHECK((ships.ship_wake->minimum_world_size == 128.0f && ships.ship_wake->crest_threshold == 0.055f));
    CHECK(ships.appearance[kDay].ship_foam_old_color[0] == 0.34f);
    Report wake_partial;
    ParseFftSeaSettings("{" + simulation + ", " + appearance + ", " + wake + "}", wake_partial); // no ship foam looks
    CHECK_FALSE(wake_partial.ok());
    // The ship foam as patches (the object fft_ship_foam in place of the crest foam's keys): the wake without crest
    // or contact foam and the patches' settings; its keys the patches do not use are reported; a key missing or a
    // range out of order is an error; both models in one file are an error.
    const std::string crest_keys = R"("fft_ship_foam_enabled": false,)";
    std::string patch_wake = wake;
    patch_wake.erase(patch_wake.find(crest_keys), crest_keys.size());
    const size_t crest_from = patch_wake.find(R"("fft_ship_foam_strength")");
    patch_wake.erase(crest_from, patch_wake.find(R"("fft_object_foam_texture_scale")") - crest_from);
    const std::string patch_keys =
        R"("enabled": true, "debug": false, "strength": 2, "bowStrength": 1, "bowWidth": 3.7, "bowTrailPosition": 0.11,
        "minimumSpeed": 0.8, "fullSpeed": 18, "slowLength": 13, "fastLength": 60, "lifetime": 36.8,
        "sternStrength": 0.2, "sternWidth": 1, "sternOffset": -7.9, "spread": 0.535, "decay": 0.5,
        "coreStrength": 1.05, "edgeStrength": 1.2, "eddySize": 13, "breakup": 1, "textureScale": 8, "animationSpeed": 2,
        "animationDuration": 6, "emissionRate": 1.65, "drift": 0.5, "advection": 0, "flowDrag": 1.25,
        "bowSpread": 0.015, "stretch": 1.05, "subsurface": 1, "maximumPatches": 256, "nearDistance": 150,
        "farDistance": 600, "maximumShips": 8, "detailWorldSize": 128, "detailNearDistance": 100, "detailFarDistance": 303)";
    const auto patched_file = [&](const std::string &keys) {
        return "{" + simulation + ", " + ship_appearance + ", " + patch_wake + R"(, "fft_ship_foam": {)" + keys + "}}";
    };
    Report patched;
    const FftSeaSettings patches = ParseFftSeaSettings(patched_file(patch_keys), patched);
    CHECK(patched.ok());
    CHECK(patched.unknown_keys.size() == waked.unknown_keys.size() + 2); // "debug", "textureScale"
    REQUIRE(patches.ship_wake);
    REQUIRE(patches.ship_foam_patches);
    CHECK((patches.ship_foam_patches->maximum_patches == 256 && patches.ship_foam_patches->maximum_ships == 8 &&
           patches.ship_foam_patches->stern_offset == -7.9f && patches.ship_foam_patches->far_distance == 600.0f &&
           patches.ship_foam_patches->detail_world_size == 128.0f &&
           patches.ship_foam_patches->detail_far_distance == 303.0f && patches.ship_foam_patches->subsurface == 1.0f));
    CHECK((patches.ship_wake->wave_height == 1.76f && patches.ship_wake->foam_strength == 0.0f &&
           patches.ship_wake->contact_strength == 0.0f));
    Report patch_missing;
    std::string without_drag = patch_keys;
    without_drag.erase(without_drag.find(R"("flowDrag": 1.25,)"), std::string_view(R"("flowDrag": 1.25,)").size());
    ParseFftSeaSettings(patched_file(without_drag), patch_missing);
    CHECK_FALSE(patch_missing.ok());
    Report patch_range;
    std::string far_inside = patch_keys;
    far_inside.replace(far_inside.find(R"("farDistance": 600)"), std::string_view(R"("farDistance": 600)").size(),
                       R"("farDistance": 100)");
    ParseFftSeaSettings(patched_file(far_inside), patch_range);
    CHECK_FALSE(patch_range.ok());
    Report detail_range;
    std::string detail_inside = patch_keys;
    detail_inside.replace(detail_inside.find(R"("detailFarDistance": 303)"),
                          std::string_view(R"("detailFarDistance": 303)").size(), R"("detailFarDistance": 50)");
    ParseFftSeaSettings(patched_file(detail_inside), detail_range);
    CHECK_FALSE(detail_range.ok());
    Report patches_off;
    std::string switched_off = patch_keys;
    switched_off.replace(switched_off.find(R"("enabled": true)"), std::string_view(R"("enabled": true)").size(),
                         R"("enabled": false)");
    CHECK_FALSE(ParseFftSeaSettings(patched_file(switched_off), patches_off).ship_foam_patches);
    CHECK(patches_off.ok());
    CHECK_FALSE(ships.ship_foam_patches);
    Report both_models;
    ParseFftSeaSettings("{" + simulation + ", " + ship_appearance + ", " + wake +
                            R"(, "fft_ship_foam": {"enabled": true}})",
                        both_models);
    CHECK_FALSE(both_models.ok());
    Report broken;
    ParseFftSeaSettings(R"({"fft_wind_speed": 12, "simulation": {"micro": {"size": 0}}})", broken);
    CHECK_FALSE(broken.ok());
}

namespace
{
template <typename T> void put(std::string &out, T value)
{
    out.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

// An irradiance file of one grid: `dims` probes over a box, the probe i's dc red i / 10, every other probe valid. With
// `windows` (0: none in the grid) HSEGI002: probe i sees window w by 10 i + w.
std::string irradiance_file(std::array<uint32_t, 3> dims, uint32_t period = 1, std::optional<uint32_t> windows = {})
{
    std::string out = windows ? "HSEGI002" : "HSEGI001";
    put<uint32_t>(out, 1);
    const std::string id = "room_01";
    put<uint32_t>(out, uint32_t(id.size()));
    put<uint32_t>(out, period);
    out += id;
    for (const uint32_t d : dims)
        put(out, d);
    for (const float f : {1.0f, 2.0f, 3.0f, 0.0f, -39.0f, 0.0f, 10.0f, 4.0f, 6.0f})
        put(out, f);
    put<uint64_t>(out, 0x1234);
    for (uint32_t i = 0; i < dims[0] * dims[1] * dims[2]; ++i)
        for (int f = 0; f < 32; ++f)
            put(out, f == 0 ? float(i) / 10.0f : f == 3 ? float(i % 2 == 0) : f == 4 ? 0.5f : f == 16 ? 2.5f : 0.0f);
    if (!windows)
        return out;
    put(out, *windows);
    if (*windows > 0)
        put<uint64_t>(out, 0x5678);
    for (uint32_t i = 0; i < dims[0] * dims[1] * dims[2]; ++i)
        for (uint32_t word = 0; word < (*windows + 11) / 12 * 4; ++word)
        {
            uint32_t bytes = 0;
            for (uint32_t b = 0; b < 3; ++b)
                if (const uint32_t w = 3 * word + b; w < *windows)
                    bytes |= (10 * i + w) << (8 * b);
            put(out, float(bytes));
        }
    return out;
}
} // namespace

TEST_CASE("interior irradiance: the game engine's layout and limits")
{
    Report report;
    const InteriorIrradiance baked = ParseInteriorIrradiance(irradiance_file({3, 2, 2}), report);
    REQUIRE(report.ok());
    REQUIRE(baked.grids.size() == 1);
    const IrradianceGrid &grid = baked.grids[0];
    CHECK(grid.volume == "room_01");
    CHECK(grid.period == 1);
    CHECK(grid.dims == std::array<int, 3>{3, 2, 2});
    CHECK(grid.position == std::array<float, 3>{1.0f, 2.0f, 3.0f});
    CHECK(grid.rotation[1] == -39.0f);
    CHECK(grid.size == std::array<float, 3>{10.0f, 4.0f, 6.0f});
    REQUIRE(grid.probes.size() == 12);
    CHECK(grid.probes[5].dc[0] == Approx(0.5f));
    CHECK_FALSE(grid.probes[5].valid);
    CHECK(grid.probes[4].valid);
    CHECK(grid.probes[4].l1[0][0] == 0.5f);
    CHECK(grid.probes[4].depth[0] == 2.5f);

    const auto refused = [](std::string bytes) {
        Report r;
        const InteriorIrradiance out = ParseInteriorIrradiance(bytes, r);
        return !r.ok() && out.grids.empty();
    };
    const std::string good = irradiance_file({3, 2, 2});
    CHECK(refused(good.substr(0, good.size() - 4))); // short
    CHECK(refused(good + "x"));                      // long
    CHECK(refused("HSEGI003" + good.substr(8)));     // magic
    CHECK(refused("HSEGI002" + good.substr(8)));     // no windows' count
    CHECK(refused(irradiance_file({3, 2, 2}, 4)));   // period
    CHECK(refused(irradiance_file({0, 2, 2})));      // no probe
    CHECK(refused(irradiance_file({128, 8, 9})));    // over 8192 probes
}

TEST_CASE("interior irradiance: the windows each probe sees")
{
    Report report;
    const InteriorIrradiance baked = ParseInteriorIrradiance(irradiance_file({3, 2, 1}, 0, 14), report);
    REQUIRE(report.ok());
    const IrradianceGrid &grid = baked.grids.at(0);
    CHECK(grid.probes.size() == 6);
    CHECK(grid.windows == 14);
    CHECK(grid.window_key == 0x5678);
    REQUIRE(grid.window_sight.size() == 6 * 14);
    CHECK(grid.window_sight[0] == 0);
    CHECK(grid.window_sight[4 * 14 + 5] == 45);
    CHECK(grid.window_sight[5 * 14 + 13] == 63); // the second row of four words

    Report none;
    const InteriorIrradiance without = ParseInteriorIrradiance(irradiance_file({3, 2, 1}, 0, 0), none);
    REQUIRE(none.ok());
    CHECK(without.grids.at(0).windows == 0);

    const auto refused = [](const std::string &bytes) {
        Report r;
        return ParseInteriorIrradiance(bytes, r).grids.empty() && !r.ok();
    };
    const std::string good = irradiance_file({3, 2, 1}, 0, 14);
    CHECK(refused(good.substr(0, good.size() - 4)));
    CHECK(refused(good + "x"));
    CHECK(refused(irradiance_file({1, 1, 1}, 0, 65)));
    std::string half = good;
    const float broken = 1.5f;
    half.replace(half.size() - 4, 4, reinterpret_cast<const char *>(&broken), 4);
    CHECK(refused(half));
}

TEST_CASE("interior lighting volumes: a period follows the day in what it leaves out")
{
    Report report;
    const InteriorLighting lighting = ParseInteriorLighting(
        R"({"version": 1, "volumes": [{"id": "a", "position": [1, 2, 3], "rotation": [0, 0, 0], "size": [4, 5, 6],
            "static_lighting": true, "gi_by_period": {
              "dawn": {"diffuse": 0.5, "window_bake_tint": [1, 0.5, 0.25]},
              "day": {"diffuse": 0, "gi_strength": 4, "exposure_ev": 0.1},
              "night": {"gi_saturation": 0.6}}}]})",
        report);
    REQUIRE(report.ok());
    CHECK(report.unknown_keys.empty());
    const InteriorLightingVolume &volume = lighting.volumes.at(0);
    CHECK(volume.static_lighting);
    CHECK(volume.periods[kDawn].diffuse == 0.5f);
    CHECK(volume.periods[kDawn].gi_strength == 4.0f); // the day's, though the file gives the day after it
    CHECK(volume.periods[kDawn].window_tint[2] == 0.25f);
    CHECK(volume.periods[kDay].window_tint[2] == 1.0f);
    CHECK(volume.periods[kSunset].exposure_ev == 0.1f);
    CHECK(volume.periods[kNight].diffuse == 0.0f);
    CHECK(volume.periods[kNight].gi_saturation == 0.6f);
    CHECK(volume.periods[kDay].gi_saturation == 1.0f);
}

TEST_CASE("interior lighting volumes: keys and the engine's defaults")
{
    Report report;
    const InteriorLighting lighting = ParseInteriorLighting(
        R"({"version": 1, "volumes": [{"id": "a", "position": [1, 2, 3], "rotation": [0, -39, 0], "size": [4, 5, 6],
            "gi_strength": 4, "tint": [1, 0.5, 0.25], "tint_mix": 1, "diffuse": 0.5},
           {"id": "b", "position": [0, 0, 0], "rotation": [0, 0, 0], "size": [1, 1, 1], "blend_distance": 0.5}]})",
        report);
    REQUIRE(report.ok());
    REQUIRE(lighting.volumes.size() == 2);
    CHECK(lighting.volumes[0].periods[kDay].gi_strength == 4.0f);
    CHECK(lighting.volumes[0].periods[kDay].tint[2] == 0.25f);
    CHECK(lighting.volumes[1].periods[kDay].gi_strength == 1.0f);
    CHECK(lighting.volumes[1].periods[kDay].diffuse == 0.25f);
    CHECK(lighting.volumes[1].periods[kDay].tint_mix == 0.0f);
    CHECK(lighting.volumes[1].periods[kDay].exposure_ev == 0.75f);
    CHECK(lighting.volumes[1].periods[kDay].exterior_ev == 0.0f);
    CHECK_FALSE(lighting.windows.enabled); // no window_lighting block: no window light
    Report with_windows;
    const InteriorLighting windows = ParseInteriorLighting(
        R"({"volumes": [], "reversed_windows": [1, 4],
            "window_lighting": {"enabled": true, "day": {"intensity": 20, "reach": 5}, "night": {"intensity": 1.5}}})",
        with_windows);
    REQUIRE(with_windows.ok());
    CHECK(windows.windows.enabled);
    CHECK(windows.windows.day_intensity == 20.0f);
    CHECK(windows.windows.night_intensity == 1.5f);
    CHECK(windows.windows.night_reach == 6.27f);
    CHECK(windows.reversed_windows == std::vector<int>{1, 4});
    Report flat;
    ParseInteriorLighting(
        R"({"volumes": [{"id": "a", "position": [0, 0, 0], "rotation": [0, 0, 0], "size": [1, 0, 1]}]})", flat);
    CHECK_FALSE(flat.ok());
}

namespace
{
std::string PaintFile(const std::string &surface, const std::string &slot0 = "",
                      const std::string &head = R"("Version": 2)")
{
    std::string slots = slot0.empty()
                            ? R"({"Albedo": "a_ah.dds", "Normal": "a_nra.dds", "Rma": "", "Height": "", "Tiling": 3,
                                 "Projection": "Triplanar", "WorldTileMeters": 2, "PomDepthMm": 30})"
                            : slot0;
    slots += R"(, {"Albedo": "b_ah.dds", "Normal": "b_nra.dds", "Tiling": 5})";
    for (int i = 2; i < 16; ++i)
        slots += R"(, {"Albedo": "", "Normal": "", "Tiling": 1})";
    const std::string digest(64, 'A');
    return "{" + head + R"(, "HeightStrength": 0.5, "Slots": [)" + slots + R"(], "Surfaces": {"Place.gm/3/Ground": {
        "Signature": ")" +
           digest + R"(", "WeightHash": ")" + digest + R"(", "Palettes": [)" + surface + "]}}}";
}
constexpr const char *kPalettes = R"({"EndExclusive": 7, "Slots": [1]}, {"EndExclusive": 9, "Slots": [0, 1]})";
} // namespace

TEST_CASE("a painted ground: slots, projections and palettes")
{
    Report report;
    const std::optional<TerrainPaint> paint = ParseTerrainPaint(PaintFile(kPalettes), report);
    REQUIRE(report.ok());
    CHECK(report.unknown_keys.empty());
    REQUIRE(paint);
    CHECK(paint->height_strength == 0.5f);
    CHECK(paint->slots[0].projection == PaintSlot::Projection::Triplanar);
    CHECK(paint->slots[0].scale == 0.5f); // repeats per metre, not the model's tiling
    CHECK(paint->slots[1].projection == PaintSlot::Projection::ModelUv);
    CHECK(paint->slots[1].scale == 5.0f);
    CHECK(paint->slots[2].albedo.empty());
    const auto surface = paint->surfaces.find("place.gm/3/ground");
    REQUIRE(surface != paint->surfaces.end());
    REQUIRE(surface->second.palettes.size() == 2);
    CHECK(surface->second.palettes[1].end == 9);
    CHECK(surface->second.palettes[1].count == 2);
    CHECK(surface->second.palettes[1].slots[1] == 1);
}

TEST_CASE("a malformed painted ground is refused")
{
    const auto surfaces = [](const std::string &text) {
        Report report;
        const std::optional<TerrainPaint> paint = ParseTerrainPaint(text, report);
        CHECK_FALSE(report.ok());
        return paint ? int(paint->surfaces.size()) : -1;
    };
    CHECK(surfaces("{") == -1);
    CHECK(surfaces(PaintFile(kPalettes, "", R"("Version": 3)")) == -1);
    CHECK(surfaces(PaintFile(kPalettes, R"({"Albedo": "a.dds", "Normal": "", "Tiling": 1})")) == -1);
    CHECK(surfaces(PaintFile(kPalettes, R"({"Albedo": "a.dds", "Normal": "n.dds", "Tiling": 0})")) == -1);
    CHECK(surfaces(PaintFile(kPalettes,
                             R"({"Albedo": "a.dds", "Normal": "n.dds", "Tiling": 1, "Projection": "Cube"})")) == -1);
    // A bad surface is left out, the file stays.
    for (const char *palettes :
         {"", R"({"EndExclusive": 7, "Slots": []})", R"({"EndExclusive": 7, "Slots": [0, 1, 2, 3, 4]})",
          R"({"EndExclusive": 7, "Slots": [16]})", R"({"EndExclusive": 7, "Slots": [1, 1]})",
          R"({"EndExclusive": 7, "Slots": [1]}, {"EndExclusive": 7, "Slots": [0]})",
          R"({"EndExclusive": -1, "Slots": [0]})"})
        CHECK(surfaces(PaintFile(palettes)) == 0);
}

TEST_CASE("roads through their nodes")
{
    const auto file = [](const std::string &paths) {
        return R"({"Version": 1, "Nodes": [{"Id": 1, "X": 1, "Y": 2, "Z": 3}, {"Id": 5, "X": 4, "Y": 5, "Z": 6}], "Paths": [)" +
               paths + "]}";
    };
    const std::string good = R"({"Id": 1, "Nodes": [5, 1], "Width": 1.5, "TileLength": 4, "Material": "r_ah.dds",
        "Normal": "r_nra.dds", "Rma": null, "EdgeMask": "m.dds", "EdgeWidth": 0.6, "PomDepthMm": 35})";
    Report report;
    const std::vector<RoadPath> roads = ParseSplineRoads(file(good), report);
    REQUIRE(report.ok());
    CHECK(report.unknown_keys.empty());
    REQUIRE(roads.size() == 1);
    REQUIRE(roads[0].nodes.size() == 2);
    CHECK(roads[0].nodes[0] == std::array<float, 3>{4, 5, 6});
    CHECK(roads[0].edge_width == 0.6f);
    CHECK(roads[0].edge_mask == "m.dds");
    // A bad path is left out, the good one stays.
    for (const auto &[from, to] :
         {std::pair{"[5, 1]", "[5]"}, std::pair{"[5, 1]", "[5, 2]"}, std::pair{"1.5", "0"},
          std::pair{"\"TileLength\": 4", "\"TileLength\": 0"}, std::pair{"\"r_nra.dds\"", "\"\""}})
    {
        std::string bad = good;
        bad.replace(bad.find(from), std::strlen(from), to);
        Report refused;
        CHECK(ParseSplineRoads(file(good + "," + bad), refused).size() == 1);
        CHECK_FALSE(refused.ok());
    }
}

TEST_CASE("scene data of an installed game", "[.corpus]")
{
    namespace fs = std::filesystem;
    const char *root = std::getenv("STORM_GAME_DIR");
    if (!root || !*root)
    {
        std::puts("NOT_RUN: set STORM_GAME_DIR to an installed game");
        std::exit(77);
    }
    struct Count
    {
        int files = 0, failed = 0, entries = 0;
        std::map<std::string, int> unknown;
    };
    std::map<std::string, Count> counts;
    const auto record = [&](const std::string &kind, const fs::path &path, const Report &report, int entries) {
        Count &count = counts[kind];
        ++count.files;
        count.entries += entries;
        if (!report.ok())
        {
            ++count.failed;
            std::printf("FAILED %s: %s\n", path.c_str(), report.errors.front().c_str());
        }
        for (std::string key : report.unknown_keys)
        {
            // $.models.<object>.key and $.hours.<hour>.key are counted per key.
            for (const std::string_view prefix : {"$.models.", "$.hours."})
                if (key.starts_with(prefix))
                    if (const size_t dot = key.find('.', prefix.size()); dot != std::string::npos)
                        key = std::string(prefix) + "*" + key.substr(dot);
            ++count.unknown[key];
        }
    };
    for (const auto &entry : fs::recursive_directory_iterator(root))
    {
        const std::string name = lower(entry.path().filename().string());
        if (entry.is_regular_file() && name.ends_with(".irradiance"))
        {
            Report report;
            const InteriorIrradiance baked = ParseInteriorIrradiance(read(entry.path()), report);
            record("irradiance", entry.path(), report, int(baked.grids.size()));
        }
        if (!entry.is_regular_file() || !name.ends_with(".json"))
            continue;
        const std::string folders = lower(fs::relative(entry.path().parent_path(), root).generic_string()) + "/";
        if (name.ends_with("_interior_lighting.json"))
        {
            Report report;
            const InteriorLighting lighting = ParseInteriorLighting(read(entry.path()), report);
            record("interior lighting", entry.path(), report, int(lighting.volumes.size()));
        }
        else if (name == "terrain-paint.json")
        {
            Report report;
            const std::optional<TerrainPaint> paint = ParseTerrainPaint(read(entry.path()), report);
            record("painted ground", entry.path(), report, paint ? int(paint->surfaces.size()) : 0);
        }
        else if (name == "spline-roads.json")
        {
            Report report;
            record("roads", entry.path(), report, int(ParseSplineRoads(read(entry.path()), report).size()));
        }
        else if (folders.ends_with("ini/pickups/"))
        {
            Report report;
            record("pickups", entry.path(), report, int(ParseWorldPickups(read(entry.path()), report).size()));
        }
        else if (name.ends_with("_surf.json"))
        {
            Report report;
            const SurfMap surf = ParseSurfMap(read(entry.path()), report);
            record("surf map", entry.path(), report, int(surf.strokes.size()));
        }
        // <model>.gm.maya.json and <model>.gm.walkcut.json beside a model are an editor's, not materials.
        else if (folders.find("models/") != std::string::npos && name.find(".gm.") == std::string::npos)
        {
            Report report;
            const ModelSidecar sidecar = ParseModelSidecar(read(entry.path()), report);
            record("model materials", entry.path(), report, int(sidecar.models.size()));
        }
        else if (folders.find("lighting/") != std::string::npos || folders == "resource/weather/")
        {
            Report report;
            const LightingPreset preset = ParseLightingPreset(read(entry.path()), report);
            record("lighting preset", entry.path(), report,
                   int(std::ranges::count_if(preset.hours, [](const auto &hour) { return hour.has_value(); })));
        }
        else if (name == "grass.json")
        {
            Report report;
            ParseGrassCover(read(entry.path()), report);
            record("grass cover", entry.path(), report, 1);
        }
        else if (name == "texture_library.json")
        {
            Report report;
            const TextureLibrary library = ParseTextureLibrary(read(entry.path()), report);
            int presets = 0;
            for (const auto &kind : library.kinds)
                presets += int(kind.size());
            record("texture library", entry.path(), report, presets);
        }
        else if (name == "shadows.json")
        {
            Report report;
            ParseSunShadows(read(entry.path()), report);
            record("sun shadows", entry.path(), report, 1);
        }
        else if (name == "aces.json")
        {
            Report report;
            ParseToneMapping(read(entry.path()), report);
            record("tone mapping", entry.path(), report, 1);
        }
        else if (name == "time_of_day.json")
        {
            Report report;
            ParseTimeOfDay(read(entry.path()), report);
            record("time of day", entry.path(), report, kPeriods);
        }
        else if (name == "atmosphere.json")
        {
            Report report;
            const Atmosphere atmosphere = ParseAtmosphere(read(entry.path()), report);
            record("atmosphere", entry.path(), report,
                   int(atmosphere.horizon_haze.has_value()) + int(atmosphere.land.has_value()) +
                       int(atmosphere.sea.has_value()));
        }
    }
    int failed = 0;
    for (const auto &[kind, count] : counts)
    {
        std::printf("%-16s files %5d  failed %3d  entries %6d\n", kind.c_str(), count.files, count.failed,
                    count.entries);
        for (const auto &[key, n] : count.unknown)
            std::printf("    not modelled %-40s %6d\n", key.c_str(), n);
        failed += count.failed;
    }
    REQUIRE(failed == 0);
}

TEST_CASE("model materials: a level of detail takes its base object's")
{
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(
        R"({"models": {"House": {"rma_texture": "h_rma.dds", "PointLight": true, "point_shadow": false,
                                 "fonar": {"halo_size": 1.0}},
                       "House_lod2": {"rma_texture": "lod_rma.dds"},
                       "Own_lod1": {"rma_texture": "own.dds", "separate_lod_material": true}}})",
        report);
    REQUIRE(report.ok());
    const auto &m = sidecar.models;
    const std::optional<ModelMaterial> lod = LodMaterial(&m.at("House"), &m.at("House_lod2"));
    REQUIRE(lod);
    CHECK((lod->rma_texture == "h_rma.dds" && !lod->point_light && lod->point_shadow && !lod->fonar));
    // An object casts the point lights' shadows unless its entry says it does not (a lamp's own fixture).
    CHECK((!m.at("House").point_shadow && m.at("House_lod2").point_shadow));
    CHECK(LodMaterial(&m.at("House"), &m.at("Own_lod1"))->rma_texture == "own.dds");
    CHECK(LodMaterial(nullptr, &m.at("Own_lod1"))->rma_texture == "own.dds");
    CHECK(!LodMaterial(nullptr, &m.at("House_lod2")));
}

TEST_CASE("grass cover")
{
    Report report;
    const GrassCover cover = ParseGrassCover(
        R"({"enabled": true, "start": 20.0, "transition": 15.0, "far_density": 0.5, "strength": 0.25,
            "tint": [0.1, 0.2, 0.0], "colour": 1})",
        report);
    CHECK(report.errors.empty());
    CHECK((cover.enabled && cover.start == 20.0f && cover.transition == 15.0f && cover.far_density == 0.5f));
    CHECK((cover.strength == 0.25f && cover.tint == Rgb{0.1f, 0.2f, 0.0f}));
    CHECK(contains(report.unknown_keys, "$.colour"));

    Report wrong;
    const GrassCover bad = ParseGrassCover(R"({"enabled": true, "far_density": 1.5, "start": -1})", wrong);
    CHECK(wrong.errors.size() == 2);
    CHECK((bad.far_density == 1.0f && bad.start == 0.0f));
}

TEST_CASE("the engine's changes to a game's data file: all of them on the file they are made for, or none")
{
    const std::string game = R"({"night": {"light": 0.03, "sky": [1, 2, 3], "moon": "old"}, "day": 5})";
    // sha256sum of that text
    const std::string made_for =
        R"("game_file_sha256": ["00", "A5A73BC0A85CB03838DD3921A2D3224F2E46DC47297048789CE27FCCB5E69021"])";
    const auto lay = [&](const std::string &text, const std::string &changes, Report &report) {
        return AdjustGameData(text, "{" + made_for + ", \"changes\": " + changes + "}", report);
    };
    Report report;
    CHECK(lay(game, R"({"night": {"light": 1, "sky": [4, 5, 6]}})", report) ==
          R"({"night":{"light":1,"sky":[4,5,6],"moon":"old"},"day":5})");
    CHECK(report.ok());
    // Another build's file: nothing is laid, and it is no error of the data.
    CHECK_FALSE(lay(game + " ", R"({"night": {"light": 1}})", report));
    CHECK(report.ok());
    // A change that replaces nothing is an error, and the sound one beside it is not laid either.
    for (const char *wrong :
         {R"({"day": 6, "night": {"lamp": 1}})", R"({"day": 6, "night": {"light": "1"}})", R"({"day": 6, "night": 1})",
          R"({"day": 6, "night": {"sky": [1, 2]}})", R"({"day": {"noon": 6}})", R"({"day": null})", "7"})
    {
        Report broken;
        INFO(wrong);
        CHECK_FALSE(lay(game, wrong, broken));
        CHECK(broken.errors.size() == 1);
    }
    for (const char *wrong : {R"({"changes": {}})", R"({"game_file_sha256": []})", "{",
                              R"({"game_file_sha256": [], "changes": {}, "game": "x"})"})
    {
        Report broken;
        INFO(wrong);
        CHECK_FALSE(AdjustGameData(game, wrong, broken));
        CHECK(broken.errors.size() == 1);
    }
}

TEST_CASE("sun shadows: the penumbra's numbers in the game's ranges, others refused")
{
    Report report;
    const SunShadows shadows = ParseSunShadows(
        R"({"angular_diameter": 1.8, "blocker_distance": 2.0, "filter": 1, "penumbra_limit": 1.0, "resolution": 2048})",
        report);
    CHECK(report.errors.empty());
    CHECK(contains(report.unknown_keys, "$.resolution"));
    // tan(0.9 degrees) x 2 m, under the 1 m limit.
    CHECK(std::fabs(shadows.WidestPenumbra() - 0.031418f) < 1e-5f);
    // The limit caps a far caster's: tan(2.5 degrees) x 200 m = 8.7 m.
    Report far;
    CHECK(ParseSunShadows(R"({"angular_diameter": 5, "blocker_distance": 200, "penumbra_limit": 0.5})", far)
              .WidestPenumbra() == 0.5f);

    Report wrong;
    const SunShadows bad =
        ParseSunShadows(R"({"angular_diameter": 6, "blocker_distance": 0.5, "penumbra_limit": "wide"})", wrong);
    CHECK(wrong.errors.size() == 3);
    CHECK((bad.angular_diameter == 1.0f && bad.blocker_distance == 50.0f && bad.penumbra_limit == 0.75f));
    Report broken;
    ParseSunShadows(R"({"angular_diameter": 1.8,)", broken);
    CHECK_FALSE(broken.ok());
}

TEST_CASE("texture library: each kind's presets and maps, other sections left alone")
{
    Report report;
    const TextureLibrary library = ParseTextureLibrary(
        R"({"grass_preset": {"default": {"albedo_texture": "resource\\Textures\\Grass\\A.dds", "rma_texture": "",
                                         "normal_texture": ""},
                             "wet": {"albedo_texture": "B.dds", "normal_texture": "B_nom.dds"}},
            "sail_preset": {"default": {"albedo_texture": "S.dds", "rma_texture": "S_rma.dds",
                                        "normal_texture": "S_nom.dds", "tiling": 2}},
            "cloud_preset": {"default": {"albedo_texture": "C.dds", "radiance_scale": 1}}})",
        report);
    CHECK(report.errors.empty());
    const auto &grass = library[TextureKind::Grass];
    CHECK(grass.size() == 2);
    CHECK(grass.at("default").albedo == "resource\\Textures\\Grass\\A.dds");
    CHECK(grass.at("default").normal.empty());
    CHECK(grass.at("wet").normal == "B_nom.dds");
    const TexturePreset *sail = DefaultPreset(library, TextureKind::Sail);
    REQUIRE(sail);
    CHECK(sail->albedo == "S.dds");
    CHECK(sail->rma == "S_rma.dds");
    CHECK(sail->normal == "S_nom.dds");
    // A kind the file does not have, or a game without the file: no preset, the draws keep their own textures.
    CHECK(!DefaultPreset(library, TextureKind::Blood));
    Report none;
    CHECK(!DefaultPreset(ParseTextureLibrary("{}", none), TextureKind::Sail));
    CHECK(report.unknown_keys == std::vector<std::string>{"$.sail_preset.default.tiling"});
}

TEST_CASE("model materials: terrain blending and its ground")
{
    Report report;
    const ModelSidecar sidecar = ParseModelSidecar(
        R"({"models": {"Rock": {"terrain_blending": true, "terrain_blending_height": 0.28, "terrain_blending_depth": 0.1},
                       "Ground": {"collision_class": "terrain"},
                       "Deck": {"collision_class": "terrain", "terrain_blending_source": false},
                       "Crate": {"terrain_blending": false, "terrain_blending_source": true}}})",
        report);
    REQUIRE(report.ok());
    const auto &m = sidecar.models;
    REQUIRE(m.at("Rock").terrain_blending);
    CHECK((m.at("Rock").terrain_blending->height == 0.28f && m.at("Rock").terrain_blending->depth == 0.1f &&
           m.at("Rock").terrain_blending->strength == 0.8f && m.at("Rock").terrain_blending->noise == 0.25f));
    CHECK((m.at("Ground").floor && m.at("Deck").floor && !m.at("Rock").floor && !m.at("Crate").floor));
    // Unwritten: location geometry is ground, a prop is not; collision_class plays no part; a blending object never.
    CHECK((TerrainSource(m.at("Ground"), true) && !TerrainSource(m.at("Ground"), false)));
    CHECK((!TerrainSource(m.at("Deck"), true) && !TerrainSource(m.at("Rock"), true)));
    CHECK((!m.at("Crate").terrain_blending && TerrainSource(m.at("Crate"), false)));
    // A model's lights by its locators' groups: a candle, not its flame effect or a place to stand.
    CHECK((IsLightGroup("candles") && IsLightGroup("Chandeliers") && !IsLightGroup("candles_p") &&
           !IsLightGroup("goto")));

    Report wrong;
    const ModelSidecar bad = ParseModelSidecar(
        R"({"models": {"A": {"terrain_blending": true, "terrain_blending_height": 0.001, "collision_class": "water"}}})",
        wrong);
    CHECK(wrong.errors.size() == 2);
    CHECK(bad.models.at("A").terrain_blending->height == 0.01f);
}

TEST_CASE("surf map: the profile's foam share, left out by maps made for shore foam without lace")
{
    const std::string strokes = R"("strokes": [{"flip": false, "strength": 1, "points": [[0, 0, 4], [10, 0, 4]]}]})";
    const std::string profile = R"({"version": 1, "profile": {"height": 0.25, "spacing": 12, "speed": 2,
        "steepness": 2.9, "variation": 0.46)";
    Report with_foam;
    CHECK(ParseSurfMap(profile + R"(, "foam": 0.4}, )" + strokes, with_foam).profile.foam == 0.4f);
    CHECK(with_foam.ok());
    Report without_foam;
    CHECK(ParseSurfMap(profile + "}, " + strokes, without_foam).profile.foam == 1.0f);
    CHECK(without_foam.ok());
}
