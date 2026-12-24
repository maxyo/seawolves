// A model texture that cannot be created: one the running game's data names but does not ship (KnownMissingGameTexture,
// tools/known_game_defects.json) is a known data defect, logged once per session as a WARNING with the model that asked
// for it; any other is an ERROR of the scene being loaded. A scene whose owner was deleted before its reveal is
// abandoned with an ERROR. No GPU: the renderer's log lines are collected through its sink.
#include <bits/stdc++.h>
#include "effects/scene_reveal.hpp"
#include "../renderer_bgfx/log_lines.hpp"
#include "storm/render/effects.hpp"
#include "storm/render/pipelines.hpp"
#include "scene_load_status.hpp"
using namespace storm;
using LogLevel = spdlog::level::level_enum;
namespace
{
std::vector<std::pair<LogLevel, std::string>> lines;
void Collect(LogLevel level, std::string_view line)
{
    lines.emplace_back(level, line);
}
size_t Count(LogLevel level, std::string_view text)
{
    return std::count_if(lines.begin(), lines.end(),
                         [&](const auto &l) { return l.first == level && l.second.find(text) != std::string::npos; });
}
} // namespace
int main()
{
    // Each game's own entries only: a Caribbean Legend entry is a real failure for another game and the other way
    // round.
    render::ConfigureEffectsGame({.profile = "caribbean_legend"});
    assert(render::KnownMissingGameTexture("resource\\textures\\AKELLA_HUMAN.TGA.tx"));
    assert(!render::KnownMissingGameTexture("PHONG256_BW.GIF"));
    render::ConfigureEffectsGame({.profile = "legacy"});
    assert(!render::KnownMissingGameTexture("resource\\textures\\AKELLA_HUMAN.TGA.tx"));
    // The game's spellings of the one known texture, in any folder; nothing else.
    for (const char *name : {"PHONG256_BW.GIF", "resource\\textures\\PHONG256_BW.GIF.tx",
                             "ships\\Sloop1\\phong256_bw.gif", "resource/textures/ships/PHONG256_BW.GIF.tx"})
        assert(render::KnownMissingGameTexture(name) &&
               std::strstr(render::KnownMissingGameTexture(name), "sloop1_mast2.gm"));
    // A name the game ships in other folders: only the folder it lacks it in.
    for (const char *name : {"resource\\textures\\AMMO\\CHECKER.TGA.tx", "AMMO\\checker.tga", "ammo/checker.tga"})
        assert(render::KnownMissingGameTexture(name) &&
               std::strstr(render::KnownMissingGameTexture(name), "blade_29.gm"));
    for (const char *name : {"A_big.tga", "resource\\textures\\A_BIG.TGA.tx"})
        assert(render::KnownMissingGameTexture(name) &&
               std::strstr(render::KnownMissingGameTexture(name), "storeSmall_locators.gm"));
    for (const char *name : {"resource\\textures\\LIGHTING\\DAY1\\LOCATIONS\\DECKS\\DECK01\\SHADOW.TGA.tx",
                             "lighting\\storm\\locations\\decks\\deck01\\shadow.tga"})
        assert(render::KnownMissingGameTexture(name) &&
               std::strstr(render::KnownMissingGameTexture(name), "deck01.gm"));
    assert(render::KnownMissingGameTexture("PHONG256.GIF") && render::KnownMissingGameTexture("TORNADO\\ITEMS.TGA"));
    for (const char *name :
         {"A_big22.tga", "phong256.gif.bak", "phong256_bw.gif.bak", "items.tga",
          "lighting/locations/decks/deck01/shadow", "lighting/day1/x/locations/decks/deck01/shadow",
          "lighting/day1/locations/decks/deck01/shadow2", "ships\\Sloop1\\sloop1.tga", "", "resource\\textures\\",
          "checker.tga", "resource\\textures\\characters\\checker.tga.tx", "x\\ammo\\checker.tga"})
        assert(!render::KnownMissingGameTexture(name));
    assert(!render::KnownMissingGameTexture(nullptr));

    // A placeholder left on a model: only while the game, the model, the object and the texture are the entry's.
    const char *cave = "resource\\models\\locations\\Outside\\Jungles\\CaveEnt2\\caveEnt2.gm";
    const char *board = "Location\\Jungle12_uv1.dds";
    const auto drawnAs = [&](const char *object) {
        const char *texture = render::GamePlaceholderDrawnAs(cave, object, board);
        return std::string_view(texture ? texture : "");
    };
    assert(!render::GamePlaceholderDrawnAs(cave, "terra", board));
    render::ConfigureEffectsGame({.profile = "caribbean_legend"});
    assert(drawnAs("terra") == "location/soilrock3.dds");
    assert(drawnAs("terra_rock1") == "location/rock_cliff11.dds");
    assert(!render::GamePlaceholderDrawnAs(cave, "terra", "Location\\SoilRock3.dds")); // the data is put right
    assert(!render::GamePlaceholderDrawnAs(cave, "stones", board));
    assert(!render::GamePlaceholderDrawnAs("resource\\models\\locations\\Outside\\Jungles\\Jungle4\\jungle4.gm",
                                           "terra", board));
    render::ConfigureEffectsGame({.profile = "legacy"});

    host_check::CollectLog(Collect);
    effects::BeginSceneResources("sea", 0);
    render::FailSceneTexture("resource\\textures\\PHONG256_BW.GIF.tx",
                             "resource\\models\\ships\\Sloop1\\Sloop1_mast2.gm");
    render::FailSceneTexture("PHONG256_BW.GIF", "resource\\models\\ships\\Frigate_h1\\Frigate_h1.gm");
    effects::BeginSceneResources("location/FortFrance_town", 0); // another scene, the same session
    render::FailSceneTexture("ships\\Sloop1\\PHONG256_BW.GIF", "resource\\models\\ships\\Sloop1\\sloop1_mast201.gm");
    // One WARNING for the session, naming the first model; no ERROR for it in any scene.
    assert(Count(LogLevel::warn, "WARNING: known game data defect: texture 'phong256_bw.gif' requested by "
                                 "resource\\models\\ships\\Sloop1\\Sloop1_mast2.gm") == 1);
    assert(Count(LogLevel::warn, "") == 1);
    assert(Count(LogLevel::err, "") == 0);

    // Any other missing model texture is still an ERROR of the scene being loaded, once per texture there.
    render::FailSceneTexture("resource\\textures\\ships\\nosuch.tga.tx", "resource\\models\\ships\\x.gm");
    render::FailSceneTexture("resource\\textures\\ships\\nosuch.tga.tx", "resource\\models\\ships\\y.gm");
    assert(Count(LogLevel::err, "ERROR: location readiness: location/FortFrance_town: texture 'ships/nosuch' "
                                "requested by resource\\models\\ships\\x.gm could not be created") == 1);
    assert(Count(LogLevel::err, "") == 1);
    // A name shipped in other folders: its WARNING names the folder; the same name elsewhere is a real failure.
    render::FailSceneTexture("resource\\textures\\AMMO\\CHECKER.TGA.tx", "resource\\models\\Ammo\\blade_29.gm");
    render::FailSceneTexture("AMMO\\checker.tga", "resource\\models\\Ammo\\blade_29.gm");
    assert(Count(LogLevel::warn, "WARNING: known game data defect: texture 'ammo/checker' requested by "
                                 "resource\\models\\Ammo\\blade_29.gm") == 1);
    assert(Count(LogLevel::warn, "") == 2);
    render::FailSceneTexture("resource\\textures\\ships\\checker.tga.tx", "resource\\models\\ships\\z.gm");
    assert(Count(LogLevel::err, "texture 'ships/checker'") == 1);

    effects::BeginSceneResources("location/OldWorld_Port", 42);
    const auto status = render::GetSceneLoadStatus();
    assert(status.active && status.owner == 42);
    render::AbandonSceneLoad(status.generation + 1); // not this load
    assert(render::GetSceneLoadStatus().active);
    render::AbandonSceneLoad(status.generation);
    assert(!render::GetSceneLoadStatus().active);
    assert(Count(LogLevel::err, "ERROR: location readiness: location/OldWorld_Port was unloaded before its reveal") ==
           1);

    // The title's scene is a load of this contract like a location: it holds the loading screen, and what fails in it
    // is an ERROR naming it. A scene name the contract does not know is not admitted.
    effects::BeginSceneResources("mainmenu", 43);
    const auto title = render::GetSceneLoadStatus();
    assert(title.active && title.owner == 43 && title.state == "preparing");
    render::FailSceneTexture("resource\\textures\\mainmenu\\nosuch.tga.tx", "resource\\models\\MainMenu\\MainMenu.gm");
    assert(Count(LogLevel::err, "ERROR: location readiness: mainmenu: texture 'mainmenu/nosuch' requested by "
                                "resource\\models\\MainMenu\\MainMenu.gm could not be created") == 1);
    render::AbandonSceneLoad(title.generation);
    assert(!render::GetSceneLoadStatus().active);
    assert(Count(LogLevel::err, "ERROR: location readiness: mainmenu was unloaded before its reveal") == 1);
    effects::BeginSceneResources("credits", 44);
    assert(!render::GetSceneLoadStatus().active);
    host_check::StopCollectingLog();
    std::puts("PASS a texture the game's data names but does not ship: one WARNING per session; any other missing: "
              "ERROR; an abandoned scene: ERROR; the title scene is admitted and reported the same way");
}
