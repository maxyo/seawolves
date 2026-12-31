#include "platform/desktop_folders.hpp"
#include "platform/desktop_settings.hpp"

#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <catch2/catch.hpp>

namespace fs = std::filesystem;
using namespace storm::desktop;
using storm::library::buildIdentity;
using storm::library::gameKey;

namespace
{
void put(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

BaseFolders base(const std::map<std::string, std::string> &environment)
{
    return baseFolders([&](const char *name) -> const char * {
        const auto found = environment.find(name);
        return found == environment.end() ? nullptr : found->second.c_str();
    });
}

template <typename Operation> std::string failure(Operation operation)
{
    try
    {
        operation();
    }
    catch (const std::exception &error)
    {
        return error.what();
    }
    return {};
}

// A game whose scripts name it `title` the way the series' scripts do.
void game(const fs::path &root, const std::string &title = "Sea Game  ")
{
    put(root / "engine.ini", "screen_x = 1\n");
    put(root / "PROGRAM/seadogs.c", "void Main() {}\n");
    put(root / "PROGRAM/interface/menu.c", "void Menu() {}\n");
    put(root / "PROGRAM/_LSC_on_off.h",
        "// #define VERSION_NUMBER1 \"Commented\"\r\n#define VERSION_NUMBER10 \"Other\"\r\n"
        "#define VERSION_NUMBER1       \"" +
            title + "\" // the game's own note\r\n#define VERSION_NUMBER2 \"ver. 1\"\r\n");
}
} // namespace

TEST_CASE("desktop_folders.base")
{
    const auto all = base({{"HOME", "/home/p"},
                           {"XDG_CONFIG_HOME", "/c"},
                           {"XDG_DATA_HOME", "/d"},
                           {"XDG_CACHE_HOME", "/k"},
                           {"XDG_STATE_HOME", "/s"}});
    REQUIRE((all.config == "/c" && all.data == "/d" && all.cache == "/k" && all.state == "/s"));
    const auto home = base({{"HOME", "/home/p"}, {"XDG_DATA_HOME", ""}});
    REQUIRE(home.config == "/home/p/.config");
    REQUIRE(home.data == "/home/p/.local/share"); // empty is unset
    REQUIRE(home.cache == "/home/p/.cache");
    REQUIRE(home.state == "/home/p/.local/state");
    REQUIRE(logsFolder(home) == "/home/p/.local/state/seawolves/logs");
    REQUIRE(settingsFile(home) == "/home/p/.config/seawolves/settings.json");
    REQUIRE(failure([] { base({{"HOME", "/home/p"}, {"XDG_CACHE_HOME", "relative"}}); }).find("XDG_CACHE_HOME") !=
            std::string::npos);
    REQUIRE(!failure([] { base({}); }).empty());
}

TEST_CASE("desktop_folders.identity")
{
    const auto root = fs::temp_directory_path() / "desktop-identity";
    fs::remove_all(root);
    game(root / "one");
    fs::create_directories(root / "moved");
    fs::copy(root / "one", root / "moved/elsewhere", fs::copy_options::recursive);
    const auto identity = buildIdentity(root / "one");
    REQUIRE(identity.size() == 16);
    REQUIRE(buildIdentity(root / "moved/elsewhere") == identity); // the same game in another place

    game(root / "renamed");
    fs::rename(root / "renamed/PROGRAM/interface", root / "renamed/PROGRAM/INTERFACE");
    REQUIRE(buildIdentity(root / "renamed") == identity); // the game's names are case-insensitive

    game(root / "version");
    put(root / "version/PROGRAM/interface/menu.c", "void Menu() { }\n");
    REQUIRE(buildIdentity(root / "version") != identity); // one script changed

    game(root / "added");
    put(root / "added/PROGRAM/new.c", "");
    REQUIRE(buildIdentity(root / "added") != identity);

    // The same bytes split otherwise between a file's name and its contents: another game.
    put(root / "split-one/PROGRAM/x", "1x");
    put(root / "split-two/PROGRAM/x1", "x");
    REQUIRE(buildIdentity(root / "split-one") != buildIdentity(root / "split-two"));

    put(root / "nothing/engine.ini", "");
    REQUIRE(failure([&] { buildIdentity(root / "nothing"); }).find("no PROGRAM") != std::string::npos);
    REQUIRE(failure([&] { gameKey(root / "nothing"); }).find("no PROGRAM") != std::string::npos);
}

TEST_CASE("desktop_folders.key")
{
    const auto root = fs::temp_directory_path() / "desktop-key";
    fs::remove_all(root);
    game(root / "one");
    const auto one = gameKey(root / "one");
    REQUIRE(one.title == "Sea Game");
    REQUIRE(one.key.size() == 16);
    REQUIRE(one.key != buildIdentity(root / "one"));

    // An update and a script mod: the same game, another build.
    game(root / "update");
    put(root / "update/PROGRAM/interface/menu.c", "void Menu() { New(); }\n");
    put(root / "update/PROGRAM/mod.c", "void Mod() {}\n");
    put(root / "update/PROGRAM/_LSC_on_off.h",
        "#define VERSION_NUMBER1 \" Sea Game\"\n#define VERSION_NUMBER2 \"ver. 2\"\n");
    REQUIRE(gameKey(root / "update").key == one.key);
    REQUIRE(buildIdentity(root / "update") != buildIdentity(root / "one"));

    // Another game of the series, even with the same scripts otherwise.
    game(root / "other", "Other Sea Game");
    REQUIRE(gameKey(root / "other").key != one.key);

    // A version in the title is not the game's name, a number is.
    const auto titled = [&](const std::string &title) {
        game(root / "titled", title);
        return gameKey(root / "titled").key;
    };
    const auto mod = titled("Sea Mod v.1.3.2 ATR");
    REQUIRE((titled("Sea Mod v.1.3.3 ATR") == mod && titled("Sea Mod Ver1.4 ATR") == mod));
    REQUIRE((titled("Sea Mod ATR") == mod && titled("Sea Mod 2.0 ATR") == mod));
    REQUIRE((titled("Sea Mod 2 ATR") != mod && titled("Sea Mod v2 ATR") != mod && titled("Sea Mod 2. ATR") != mod));
    const auto bare = titled("1.3.2");
    REQUIRE(titled("1.3.3") != bare);
    REQUIRE(gameKey(root / "titled").title == "1.3.3");

    // Scripts that name no title: the key is the build's.
    game(root / "untitled");
    put(root / "untitled/PROGRAM/_LSC_on_off.h", "#define VERSION_NUMBER2 \"ver. 1\"\n");
    const auto untitled = gameKey(root / "untitled");
    REQUIRE((untitled.title.empty() && untitled.key == buildIdentity(root / "untitled")));
    fs::remove(root / "untitled/PROGRAM/_LSC_on_off.h");
    REQUIRE(gameKey(root / "untitled").key == buildIdentity(root / "untitled"));
}

TEST_CASE("desktop_folders.game")
{
    const auto root = fs::temp_directory_path() / "desktop-game";
    fs::remove_all(root);
    const auto folders = base({{"HOME", (root / "home").string()}});
    game(root / "games/one");
    game(root / "games/update");
    put(root / "games/update/PROGRAM/seadogs.c", "void Main() { Updated(); }\n");
    game(root / "games/two", "Another Game");

    const auto one = gameFolders(folders, root / "games/one");
    const auto key = gameKey(root / "games/one").key, id = buildIdentity(root / "games/one");
    REQUIRE(one.game == root / "games/one");
    REQUIRE(one.saves == folders.data / "seawolves" / key / "saves");
    REQUIRE(one.settings == folders.config / "seawolves" / key);
    REQUIRE(one.cache == folders.cache / "seawolves" / id);
    REQUIRE(one.settingsFiles == std::vector<std::string>{"options", "engine.ini"});
    // An update keeps the saves and the settings and gets caches of its own; another game shares nothing.
    const auto update = gameFolders(folders, root / "games/update");
    REQUIRE((update.saves == one.saves && update.settings == one.settings && update.cache != one.cache));
    const auto two = gameFolders(folders, root / "games/two");
    REQUIRE((two.saves != one.saves && two.settings != one.settings && two.cache != one.cache));

    // The player's folders inside the game folder, or the game inside one of them: refused.
    const auto inside = base({{"HOME", (root / "games/one").string()}});
    REQUIRE(failure([&] { gameFolders(inside, root / "games/one"); }).find("overlap") != std::string::npos);
    const auto cached = folders.cache / "seawolves" / id / "game"; // inside its own cache folder
    game(cached);
    REQUIRE(failure([&] { gameFolders(folders, cached); }).find("overlap") != std::string::npos);
    REQUIRE(failure([&] { gameFolders(folders, "games/one"); }).find("absolute") != std::string::npos);

    // A later engine of the series names its settings file start.ini; engine.ini wins when both are there.
    game(root / "games/later");
    fs::rename(root / "games/later/engine.ini", root / "games/later/START.INI");
    REQUIRE(gameFolders(folders, root / "games/later").settingsFiles ==
            std::vector<std::string>{"options", "start.ini"});
    put(root / "games/later/engine.ini", "");
    REQUIRE(gameFolders(folders, root / "games/later").settingsFiles ==
            std::vector<std::string>{"options", "engine.ini"});
    fs::remove(root / "games/later/engine.ini");
    fs::remove(root / "games/later/START.INI");
    REQUIRE(failure([&] { gameFolders(folders, root / "games/later"); }).find("not a game folder") !=
            std::string::npos);
}

// The list of games takes over the one game earlier versions kept in the settings.
TEST_CASE("desktop_folders.former_game")
{
    const auto root = fs::temp_directory_path() / "desktop-former";
    fs::remove_all(root);
    const auto folders = base({{"HOME", root.string()}});
    const auto file = settingsFile(folders);
    REQUIRE(loadGames(folders).library.games.empty());
    REQUIRE(!fs::exists(gamesFile(folders))); // nothing to say yet

    const auto one = root / "Корсары";
    game(one);
    fs::create_directories(one / "RESOURCE");
    put(file, R"({"game": ")" + one.string() + R"(", "player_name": "Шарль"})");
    const auto taken = loadGames(folders).library;
    REQUIRE(taken.games.size() == 1);
    REQUIRE((taken.last == one && taken.games[0].folder == one && taken.games[0].title == "Sea Game"));
    REQUIRE(playerSettings(file).name == "Шарль");
    // Once only: a game the player removed from the list does not come back.
    storm::library::save(gamesFile(folders), {});
    REQUIRE(loadGames(folders).library.games.empty());

    // Its disk is away: the entry is there to be seen.
    fs::remove(gamesFile(folders));
    put(file, R"({"game": "/nowhere/game"})");
    REQUIRE(loadGames(folders).library.games.at(0).folder == "/nowhere/game");

    fs::remove(gamesFile(folders));
    put(file, "{\"game\": ");
    REQUIRE(failure([&] { loadGames(folders); }).find(file.string()) != std::string::npos);
    put(file, R"({"game": 5})");
    REQUIRE(failure([&] { loadGames(folders); }).find("not a string") != std::string::npos);
    put(file, "[]");
    REQUIRE(failure([&] { loadGames(folders); }).find("not a JSON object") != std::string::npos);
}

TEST_CASE("desktop_folders.player")
{
    const auto root = fs::temp_directory_path() / "desktop-player";
    fs::remove_all(root);
    const auto file = root / "config/seawolves/settings.json";
    REQUIRE(playerSettings(file).name.empty());
    REQUIRE(playerSettings(file).ownedApps.empty());
    put(file, R"({"game": "/g", "player_name": "Шарль", "owned_apps": [2230982, 3000000]})");
    REQUIRE(playerSettings(file).name == "Шарль");
    REQUIRE(playerSettings(file).ownedApps == std::vector<int32_t>{2230982, 3000000});
    put(file, R"({"player_name": 7})");
    REQUIRE(failure([&] { playerSettings(file); }).find("player_name") != std::string::npos);
    put(file, R"({"owned_apps": 2230982})");
    REQUIRE(failure([&] { playerSettings(file); }).find("owned_apps") != std::string::npos);
    for (const char *bad :
         {R"({"owned_apps": ["2230982"]})", R"({"owned_apps": [1.5]})", R"({"owned_apps": [4294967296]})"})
    {
        put(file, bad);
        REQUIRE(failure([&] { playerSettings(file); }).find("not an app id") != std::string::npos);
    }
}

// A game whose key changes keeps its saves and settings.
TEST_CASE("desktop_folders.key_change")
{
    const auto root = fs::temp_directory_path() / "desktop-key-change";
    fs::remove_all(root);
    const auto folders = base({{"HOME", (root / "home").string()}});
    std::vector<std::string> warnings;
    const auto start = [&](const fs::path &game) {
        auto list = loadGames(folders).library;
        const auto *entry = storm::library::find(list, game);
        const auto found = gameFolders(folders, game, entry ? entry->key : "");
        rememberStart(folders, game, [&](const std::string &line) { warnings.push_back(line); });
        return found;
    };
    const auto one = root / "games/one";
    game(one, "");
    const auto untitled = start(one);
    put(one / "PROGRAM/seadogs.c", "void Main() { Updated(); }\n");
    const auto updated = start(one);
    REQUIRE((updated.saves == untitled.saves && updated.settings == untitled.settings));
    REQUIRE(updated.cache != untitled.cache);
    game(one, "Sea Game");
    REQUIRE(start(one).saves == untitled.saves);
    REQUIRE(warnings.empty());

    // Its folder says so itself: another copy, and this one after the list is lost, have the same saves.
    game(root / "games/copy", "Sea Game");
    REQUIRE(start(root / "games/copy").saves == untitled.saves);
    fs::remove(folders.config / "seawolves/games.json");
    REQUIRE(start(one).saves == untitled.saves);

    // A key that is another game's already: each keeps its own.
    const auto two = root / "games/two";
    game(two, "Another Game");
    const auto other = start(two);
    REQUIRE(other.saves != untitled.saves);
    game(two, "Sea Game");
    REQUIRE(start(two).saves == other.saves);
    REQUIRE(warnings.size() == 1);
    REQUIRE(start(two).saves == other.saves); // and at the next start
    REQUIRE(start(one).saves == untitled.saves);

    // A damaged file of keys stops nothing: the folder's name is a key too.
    warnings.clear();
    game(two, "Another Game");
    const auto keys = storm::library::keysFile(other.saves.parent_path());
    put(keys, "{");
    REQUIRE(start(two).saves == other.saves);
    REQUIRE(warnings.size() == 1);
    REQUIRE(storm::library::readKeys(other.saves.parent_path())->keys.size() == 1);
}

// The folders the first release with a desktop made, named by the whole title or the build, without files of keys.
TEST_CASE("desktop_folders.first_release")
{
    const auto root = fs::temp_directory_path() / "desktop-first-release";
    fs::remove_all(root);
    const auto folders = base({{"HOME", (root / "home").string()}});
    std::vector<std::string> warnings;
    const auto start = [&](const fs::path &game) {
        auto list = loadGames(folders).library;
        const auto *entry = storm::library::find(list, game);
        const auto found = gameFolders(folders, game, entry ? entry->key : "");
        rememberStart(folders, game, [&](const std::string &line) { warnings.push_back(line); });
        return found;
    };
    const auto name = [](const std::string &title) { return storm::library::detail::hex64(storm::hash::fnv1a(title)); };
    const auto left = [&](const std::string &folder) { // what that release leaves; returns the saves
        const auto saves = folders.data / "seawolves" / folder / "saves";
        put(saves / "Player/One", folder);
        put(folders.config / "seawolves" / folder / "options", folder);
        return saves;
    };
    const auto one = root / "games/one", two = root / "games/two", third = root / "games/third";

    // A version in the title, two spaces in it: neither is in the key now.
    for (const std::string title : {"Sea Mod v.1.3.2 ATR", "Sea  Game"})
    {
        const auto old = root / "games" / name(title);
        game(old, title);
        const auto saves = left(name(title));
        const auto found = start(old);
        REQUIRE(found.saves == saves);
        REQUIRE(found.settings == folders.config / "seawolves" / name(title));
        REQUIRE(start(old).saves == saves);
    }
    // Its update beside it has the same saves.
    game(root / "games/update", "Sea Mod v.1.3.3 ATR");
    REQUIRE(start(root / "games/update").saves == folders.data / "seawolves" / name("Sea Mod v.1.3.2 ATR") / "saves");

    // Without a title then, with one now.
    game(one, "Titled Now");
    const auto build = left(storm::library::buildIdentity(one));
    REQUIRE(start(one).saves == build);
    REQUIRE(warnings.empty());

    // Two games told apart by the version alone: each keeps its own, whichever starts first.
    game(two, "Twin 1.0");
    game(third, "Twin 2.0");
    const auto twin1 = left(name("Twin 1.0")), twin2 = left(name("Twin 2.0"));
    REQUIRE(start(two).saves == twin1);
    REQUIRE(start(third).saves == twin2);
    REQUIRE(warnings.size() == 1);
    REQUIRE(warnings[0].find(twin1.parent_path().string()) != std::string::npos);
    REQUIRE(start(two).saves == twin1);
    REQUIRE(start(third).saves == twin2);
    REQUIRE(otherSaves(folders, loadGames(folders).library).empty());

    // Two folders of one game: the title's is played, the other is named and stays.
    warnings.clear();
    const auto both = root / "games/both";
    game(both, "Both 3.0");
    const auto titled = left(name("Both 3.0")), built = left(storm::library::buildIdentity(both));
    REQUIRE(start(both).saves == titled);
    REQUIRE(warnings.size() == 1);
    REQUIRE(warnings[0].find(built.parent_path().string()) != std::string::npos);
    REQUIRE(otherSaves(folders, loadGames(folders).library) == std::vector{built});
    REQUIRE(fs::exists(built / "Player/One"));
}
