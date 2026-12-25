#include "script_graphics.hpp"
#include "settings_texts.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>

using namespace storm::render;

namespace
{
template <typename Set> ScriptGraphics With(Set set)
{
    ScriptGraphics graphics;
    set(graphics);
    return graphics;
}

std::map<std::string, int> Options(const ScriptGraphics &graphics, const ScriptKeptLevels &levels = {})
{
    std::map<std::string, int> options;
    for (const auto &[name, value] : ScriptGraphicsOptions(graphics, levels))
    {
        const GraphicsOption *option = FindGraphicsOption(name);
        REQUIRE(option);
        REQUIRE(GraphicsOptionAllows(*option, value));
        REQUIRE(options.emplace(name, value).second);
    }
    return options;
}

std::map<std::string, int> Effects(const char *option, int value, uint32_t height = 1080)
{
    std::map<std::string, int> effects;
    for (const auto &effect : GraphicsOptionEffects(*FindGraphicsOption(option), value, height))
        REQUIRE(effects.emplace(effect.name, effect.value).second);
    return effects;
}
} // namespace

TEST_CASE("script_graphics.unset")
{
    // A game whose scripts never set an option (the legacy games) leaves every option as it is.
    REQUIRE(Options({}).empty());
}

TEST_CASE("script_graphics.shadows")
{
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.shadows = 0; }))["sun_shadows"] == 0);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.shadows = 1; }))["sun_shadows"] > 0);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.shadows = 1; }))["sun_shadows"] <=
            Options(With([&](ScriptGraphics &g) { g.shadows = 3; }))["sun_shadows"]);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.lamp_shadows = 0; }))["lamp_shadows"] == 0);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.ambient_occlusion = 0; }))["ambient_occlusion"] == 0);
    // Every step is a different picture, a higher one never less, and each reads back as itself.
    const auto lamps = [](int step) {
        return Options(With([&](ScriptGraphics &g) { g.lamp_shadows = step; })).at("lamp_shadows");
    };
    for (int step = 0; step <= 3; ++step)
    {
        REQUIRE((step == 0 || lamps(step) > lamps(step - 1)));
        REQUIRE(ScriptLampShadowsStep(lamps(step)) == step);
    }
    REQUIRE(lamps(3) == FindGraphicsOption("lamp_shadows")->desktop); // the game's default
    const auto occlusion = [](int step) {
        return Options(With([&](ScriptGraphics &g) { g.ambient_occlusion = step; })).at("ambient_occlusion");
    };
    REQUIRE(occlusion(1) == FindGraphicsOption("ambient_occlusion")->desktop); // the game's default
    REQUIRE(occlusion(2) > occlusion(1));
}

TEST_CASE("script_graphics.sea")
{
    // The numbers the game's options screen sends for its qualities 0, 1, 2.
    const auto detail = [](float textures, int geometry, bool refraction) {
        const auto quality = ScriptSeaQualityOf(textures, geometry, refraction);
        REQUIRE(quality);
        const int value = kScriptSeaQualities[*quality].sea_detail;
        REQUIRE(GraphicsOptionAllows(*FindGraphicsOption("sea_detail"), value));
        REQUIRE(ScriptSeaQualityShown(value) == *quality);
        return value;
    };
    REQUIRE(detail(1.0f, 2, true) == FindGraphicsOption("sea_detail")->desktop); // the game's default
    REQUIRE(Effects("sea_detail", detail(0.5f, 1, false)) != Effects("sea_detail", detail(1.0f, 2, true)));
    REQUIRE(Effects("sea_detail", detail(1.0f, 4, true)) != Effects("sea_detail", detail(1.0f, 2, true)));
    const auto waves = [&](int value) { return Effects("sea_detail", value).at("fx_sea_cascade_size"); };
    REQUIRE(waves(detail(1.0f, 4, true)) > waves(detail(0.5f, 1, false)));
    REQUIRE(!ScriptSeaQualityOf(2.0f, 2, true));
    // The desktop's default leaves the size of the wave field to the preset.
    REQUIRE(!Effects("sea_detail", FindGraphicsOption("sea_detail")->desktop).contains("fx_sea_cascade_size"));
    // Reflections: off and on again brings the player's level back.
    ScriptKeptLevels levels;
    REQUIRE(levels.sea_reflections == FindGraphicsOption("sea_reflections")->desktop);
    levels.Keep(0, 3);
    levels.Keep(0, 0);
    REQUIRE(levels.sea_reflections == 3);
}

TEST_CASE("script_graphics.anti_aliasing")
{
    const auto aa = [](int fxaa, int ssaa, bool temporal = false) {
        return Options(With([&](ScriptGraphics &g) {
                   g.fxaa = fxaa;
                   g.ssaa = ssaa;
                   g.taa = temporal;
               }))
            .at("anti_aliasing");
    };
    const auto msaa = [](int value) { return Effects("anti_aliasing", value).at("fx_msaa"); };
    const auto smaa = [](int value) { return Effects("anti_aliasing", value).at("fx_smaa"); };
    REQUIRE((msaa(aa(0, 0)) == 1 && smaa(aa(0, 0)) == 0));
    REQUIRE((msaa(aa(2, 0)) == 1 && smaa(aa(2, 0)) == 1));
    REQUIRE((smaa(aa(0, 1)) == 0 && msaa(aa(0, 1)) > 1 && msaa(aa(0, 3)) > msaa(aa(0, 1))));
    // The game's default TAA (and DLAA) is never "none": the most samples.
    REQUIRE(msaa(aa(0, 0, true)) == 4);
    // It is the level the player chose where that one smooths the edges, and comes back after an off or SMAA.
    ScriptKeptLevels levels;
    for (const int chosen : {4, 0, 1})
    {
        levels.Keep(chosen, 0);
        REQUIRE(Options(With([](ScriptGraphics &g) { g.taa = true; }), levels).at("anti_aliasing") == 4);
        REQUIRE(Options(With([](ScriptGraphics &g) { g.fxaa = 1; }), levels).at("anti_aliasing") == 1);
    }
    // The options screen shows the TAA the player chose while its stand-in draws, and off when nothing does.
    const ScriptGraphics taa = With([](ScriptGraphics &g) { g.taa = true; });
    REQUIRE(ScriptTaaShown(taa, Options(taa).at("anti_aliasing")));
    REQUIRE(!ScriptTaaShown(taa, 0));
    REQUIRE(!ScriptTaaShown({}, 3));
    // The temporal one stands alone: no MSAA or SMAA under it, and no other value asks for it.
    for (const int value : FindGraphicsOption("anti_aliasing")->choices)
        REQUIRE(Effects("anti_aliasing", value).at("fx_temporal") == (value == 4 ? 1 : 0));
    REQUIRE((msaa(4) == 1 && smaa(4) == 0));
    // Alpha to coverage (the leaves' edges) exactly where MSAA runs.
    for (const int value : FindGraphicsOption("anti_aliasing")->choices)
        REQUIRE(Effects("anti_aliasing", value).at("fx_alpha_to_coverage") == (msaa(value) > 1 ? 1 : 0));
}

TEST_CASE("script_graphics.colour")
{
    const int neutral = Options(With([&](ScriptGraphics &g) { g.temperature = 0.0f; }))["colour_temperature"];
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.temperature = -1.0f; }))["colour_temperature"] < neutral);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.temperature = 1.0f; }))["colour_temperature"] > neutral);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.saturation = 1.0f; }))["colour_saturation"] == 100);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.saturation = 0.0f; }))["colour_saturation"] == 0);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.saturation = 2.0f; }))["colour_saturation"] > 100);
}

TEST_CASE("script_graphics.glow")
{
    // The glow slider: its default leaves the bloom as it is, its ends are none and more.
    REQUIRE(BloomStrengthOfGlow(50) == 100);
    REQUIRE(BloomStrengthOfGlow(0) == 0);
    REQUIRE(BloomStrengthOfGlow(250) == 500);
}

TEST_CASE("script_graphics.anisotropy")
{
    // The game's levels 0 (off), 4, 8, 16.
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.anisotropy = 0; }))["anisotropic_filtering"] == 1);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.anisotropy = 4; }))["anisotropic_filtering"] == 4);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.anisotropy = 16; }))["anisotropic_filtering"] == 16);
    REQUIRE(Options(With([&](ScriptGraphics &g) { g.anisotropy = 64; }))["anisotropic_filtering"] == 16);
}

TEST_CASE("graphics_options.table")
{
    for (const GraphicsOption &option : GraphicsOptions())
    {
        INFO(option.name);
        REQUIRE(FindGraphicsOption(option.name) == &option);
        REQUIRE(GraphicsOptionAllows(option, option.desktop));
        REQUIRE(!GraphicsOptionAllows(option, option.max + 1));
        REQUIRE(!GraphicsOptionAllows(option, option.min - 1));
        REQUIRE((option.kind == OptionKind::Number) == option.choices.empty());
    }
    REQUIRE(!FindGraphicsOption("no_such_option"));
    REQUIRE(!GraphicsOptionAllows(*FindGraphicsOption("anisotropic_filtering"), 3));
}

TEST_CASE("graphics_options.render_scale")
{
    // The window's own size by default; a share of its height below 100 %.
    REQUIRE(Effects("render_scale", FindGraphicsOption("render_scale")->desktop).at("fx_render_height") == 0);
    REQUIRE(Effects("render_scale", 75, 1440).at("fx_render_height") == 1080);
}

TEST_CASE("graphics_options.desktop_full_quality")
{
    // Every effect the desktop's defaults draw is on; the texture generation is off, as on phones.
    for (const char *on : {"sun_shadows", "bloom", "sun_shafts", "lens_flare", "sea_wakes"})
        REQUIRE(FindGraphicsOption(on)->desktop == FindGraphicsOption(on)->max);
    for (const char *off : {"texture_normal_maps", "texture_height_maps", "texture_upscale"})
        REQUIRE(FindGraphicsOption(off)->desktop == 0);
    REQUIRE(Effects("anti_aliasing", FindGraphicsOption("anti_aliasing")->desktop).at("fx_msaa") == 4);
}

TEST_CASE("graphics_options.readme")
{
    // engine/README.md, "Graphics options", shows this table: on a failure paste the text below over it.
    std::ifstream file(STORM_ENGINE_README);
    const std::string readme{std::istreambuf_iterator<char>(file), {}};
    INFO(GraphicsOptionsMarkdown());
    REQUIRE(readme.find(GraphicsOptionsMarkdown()) != std::string::npos);
}

TEST_CASE("script_graphics.display_sizes")
{
    const std::vector<storm::DisplayMode> modes{{1920, 1080, 60}, {1280, 720, 144}, {1920, 1080, 144},
                                                {640, 480, 60},   {1024, 768, 30},  {1600, 900, 0}};
    REQUIRE(ScriptDisplaySizes(modes) == std::vector<std::pair<int, int>>{{1280, 720}, {1600, 900}, {1920, 1080}});
}

TEST_CASE("script_graphics.picture_tone")
{
    // The sliders at their defaults leave the picture as it is; each moves its own part of the tone.
    CHECK(ScriptPictureTone(kScriptGammaAsIs, kScriptContrastAsIs, 0.0f) == PictureTone{});
    CHECK(ScriptPictureTone(1.5f, kScriptContrastAsIs, 0.0f).gamma > 1.0f);
    CHECK(ScriptPictureTone(kScriptGammaAsIs, 1.156f, 0.0f).contrast > 1.0f);
    CHECK(ScriptPictureTone(kScriptGammaAsIs, kScriptContrastAsIs, 1.0f).exposure == 1.0f);
    CHECK(ScriptPictureTone(kScriptGammaAsIs, kScriptContrastAsIs, -1.0f).exposure > -4.0f); // dark, not black
    // Darker reaches the effects too: a negative option would be the preset's own value.
    const auto effect = [](const PictureTone &tone, std::string_view name) {
        const std::vector<EffectsOption> all = PictureToneEffects(tone);
        return std::ranges::find(all, name, &EffectsOption::name)->value;
    };
    CHECK(effect({}, "fx_exposure") == 5000);
    CHECK(effect({.exposure = -2.0f}, "fx_exposure") == 3000);
    CHECK(effect({}, "fx_offset") == 1000);
    CHECK(effect({.offset = -0.2f}, "fx_offset") == 800);
}

TEST_CASE("script_graphics.settings_texts")
{
    // The desktop's settings screen words every option of the table and every value it offers, in each language.
    namespace texts = settings_texts;
    const auto worded = [](const texts::Words &words) {
        return std::ranges::all_of(words, [](const char *word) { return word && *word; });
    };
    for (const GraphicsOption &option : GraphicsOptions())
    {
        INFO(option.name);
        const texts::OptionText *text = texts::Find(option.name);
        REQUIRE(text);
        REQUIRE(text->group);
        CHECK(worded(*text->group));
        CHECK(worded(text->label));
        if (option.kind == OptionKind::Choice || !text->values.empty())
            for (const int value : option.choices)
            {
                INFO(value);
                const auto shown = std::ranges::find(text->values, value, &texts::ValueText::value);
                REQUIRE(shown != text->values.end());
                CHECK(worded(shown->words));
            }
    }
    for (const texts::OptionText &text : texts::Options())
    {
        INFO(text.option);
        CHECK(FindGraphicsOption(text.option));
    }
    const texts::ScreenWords &screen = texts::Screen();
    for (const texts::Words *words : {&screen.title, &screen.restart, &screen.unsupported, &screen.old_games,
                                      &screen.done, &screen.keys, &screen.off, &screen.on})
        CHECK(worded(*words));
    CHECK(texts::FromGameLanguage("russian") == texts::Russian);
    CHECK(texts::FromGameLanguage("English") == texts::English);
    CHECK(texts::FromGameLanguage("klingon") == texts::kLanguages);
}
