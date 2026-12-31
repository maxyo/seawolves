// The desktop's launcher without its window: what the player does with his games and what of his files it touches.
#include "launcher.hpp"

#include "storm_ui/sdl_mouse.h"

#include <catch2/catch.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <fstream>
#include <map>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using namespace storm;
using launcher::Launcher;
using launcher::Place;
using nlohmann::json;

// sdl_mouse.h asks it for the wheel; no event here is one.
extern "C" Uint32 SDLCALL SDL_GetMouseState(int *, int *)
{
    return 0;
}

namespace
{
void put(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

void game(const fs::path &root, const std::string &title, const std::string &language = "russian")
{
    put(root / "engine.ini", "");
    put(root / "PROGRAM/_LSC_on_off.h",
        "#define VERSION_NUMBER1 \"" + title + "\"\n#define VERSION_NUMBER2 \"ver. 1\"\n");
    put(root / "PROGRAM/seadogs.c", "void Main() {}\n");
    put(root / "RESOURCE/INI/texts/language.ini", "defaultLanguage = " + language + "\n");
}

// Every file below `root` with its size and time: a folder that is only read stays the same.
std::map<fs::path, std::pair<uintmax_t, fs::file_time_type>> contents(const fs::path &root)
{
    std::map<fs::path, std::pair<uintmax_t, fs::file_time_type>> files;
    for (const auto &entry : fs::recursive_directory_iterator(root))
        files[entry.path()] = {entry.is_regular_file() ? entry.file_size() : 0, entry.last_write_time()};
    return files;
}

struct Player
{
    fs::path root;
    desktop::BaseFolders base;
    std::vector<Place> places;

    explicit Player(const std::string &name) : root(fs::temp_directory_path() / ("desktop-launcher-" + name))
    {
        fs::remove_all(root);
        fs::create_directories(root / "home/games");
        root = fs::canonical(root);
        base = {root / "config", root / "data", root / "cache", root / "state"};
        places = {{Place::Kind::Home, root / "home"}};
    }
    Launcher open() const
    {
        return Launcher(base, places, [](launcher::Level, const std::string &) {});
    }
    std::vector<std::string> listed() const
    {
        std::vector<std::string> folders;
        for (const auto &entry : desktop::loadGames(base).library.games)
            folders.push_back(library::utf8Text(entry.folder.filename()));
        return folders;
    }
};

json state(const Launcher &launcher)
{
    return json::parse(launcher.State("english"));
}

json screen(const Launcher &launcher)
{
    return state(launcher)["launcher"];
}

// Waits for what the launcher's threads find.
template <typename Ready> json settled(Launcher &launcher, Ready ready)
{
    for (int i = 0; i < 1000; ++i)
    {
        launcher.Update();
        if (auto now = screen(launcher); ready(now))
            return now;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    FAIL("not settled: " + screen(launcher).dump());
    return {};
}

json browsed(Launcher &launcher)
{
    return settled(launcher, [](const json &now) { return !now["browse"]["loading"].get<bool>(); })["browse"];
}

json checked(Launcher &launcher)
{
    return settled(launcher, [](const json &now) { return !now["starting"].get<bool>(); });
}

template <typename Ready> bool waited(Launcher &launcher, Ready ready)
{
    for (int i = 0; i < 1000 && !ready(); ++i)
    {
        launcher.Update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return ready();
}

std::string row(const json &rows, const std::string &name)
{
    for (const auto &entry : rows)
        if (entry["name"] == name)
            return entry["id"];
    FAIL(name + " is not in " + rows.dump());
    return {};
}
} // namespace

TEST_CASE("desktop_launcher.add_and_start")
{
    const Player player("add");
    game(player.root / "home/games/one", "Sea Game");
    put(player.root / "home/music/song", "la");
    const auto before = contents(player.root / "home");
    auto launcher = player.open();
    REQUIRE((screen(launcher)["phase"] == "setup" && state(launcher)["language"] == "english"));

    launcher.Act("folder", "");
    auto browse = browsed(launcher);
    REQUIRE(browse["folders"].size() == 2);
    REQUIRE(!browse["folders"][0].contains("game"));
    launcher.Act("enter", row(browse["folders"], "games"));
    browse = browsed(launcher);
    REQUIRE(browse["folders"][0]["game"]["name"] == "Sea Game");
    launcher.Act("up", "");
    browse = browsed(launcher);
    REQUIRE((browse["path"] == (player.root / "home").string() && browse["places"][0]["selected"] == true));
    launcher.Act("enter", row(browse["folders"], "games"));
    launcher.Act("connect", row(browsed(launcher)["folders"], "one"));

    const auto now = settled(launcher, [](const json &s) { return s["games"][0].contains("bytes"); });
    REQUIRE((now["phase"] == "ready" && now["games"].size() == 1));
    REQUIRE((now["games"][0]["selected"] == true && now["games"][0]["problem"] == ""));
    REQUIRE(state(launcher)["language"] == "russian"); // the game's
    REQUIRE(player.listed() == std::vector<std::string>{"one"});
    REQUIRE(launcher.Started().empty());
    launcher.Act("play", "");
    REQUIRE(screen(launcher)["starting"] == true);
    checked(launcher);
    REQUIRE(launcher.Started() == player.root / "home/games/one");
    REQUIRE(contents(player.root / "home") == before); // the player's folders were only read
}

TEST_CASE("desktop_launcher.several")
{
    const Player player("several");
    const auto games = player.root / "home/games";
    game(games / "one", "Sea Game");
    game(games / "two", "Other Game", "english");
    game(games / "three", "");
    {
        auto launcher = player.open();
        for (const char *name : {"one", "two", "three"})
            launcher.Drop(games / name);
        launcher.Drop(games / "two/engine.ini"); // a file of a game is that game, and it is there already
        fs::create_directory_symlink(games / "two", player.root / "home/link"); // so is another way to it
        launcher.Drop(player.root / "home/link");
        const auto now = screen(launcher);
        REQUIRE(!now.contains("result"));
        REQUIRE(now["games"].size() == 3);
        REQUIRE(now["games"][1]["selected"] == true);
        REQUIRE(now["games"][2]["name"] == "three"); // no title: the folder's name
        launcher.Act("select", "2");
        REQUIRE(screen(launcher)["games"][2]["selected"] == true);
        launcher.Act("play", "");
        checked(launcher);
        REQUIRE(launcher.Started() == games / "three");
    }
    // Each has saves and settings of its own.
    const auto one = desktop::gameFolders(player.base, games / "one"),
               two = desktop::gameFolders(player.base, games / "two");
    REQUIRE((one.saves != two.saves && one.settings != two.settings && one.cache != two.cache));
    // The one started last is chosen and gives the language.
    auto list = desktop::loadGames(player.base).library;
    list.last = games / "two";
    library::save(desktop::gamesFile(player.base), list);
    const auto launcher = player.open();
    REQUIRE(screen(launcher)["games"][1]["selected"] == true);
    REQUIRE(state(launcher)["language"] == "english");
}

TEST_CASE("desktop_launcher.disconnect")
{
    const Player player("disconnect");
    const auto games = player.root / "home/games";
    game(games / "one", "Sea Game");
    fs::copy(games / "one", games / "copy", fs::copy_options::recursive); // the same build twice
    const auto folders = desktop::gameFolders(player.base, games / "one");
    put(folders.saves / "first", "the player's");
    put(folders.settings / "options", "the player's");
    put(folders.cache / "derived", "ours");
    put(player.base.cache / "seawolves/another/derived", "ours");
    const auto before = contents(player.root / "home");
    auto launcher = player.open();
    launcher.Drop(games / "one");
    launcher.Drop(games / "copy");

    launcher.Act("delete-game", "1");
    REQUIRE(player.listed() == std::vector<std::string>{"one"});
    launcher.Act("play", ""); // the builds are compared before it
    checked(launcher);
    REQUIRE(fs::exists(folders.cache / "derived")); // the other entry is the same build
    REQUIRE(screen(launcher)["games"][0]["selected"] == true);
    launcher.Act("delete-game", "0");
    REQUIRE((player.listed().empty() && screen(launcher)["phase"] == "setup"));
    REQUIRE(waited(launcher, [&] { return !fs::exists(folders.cache); }));
    REQUIRE(fs::exists(player.base.cache / "seawolves/another/derived"));
    REQUIRE((fs::exists(folders.saves / "first") && fs::exists(folders.settings / "options")));
    REQUIRE(contents(player.root / "home") == before);
    launcher.Act("delete-game", "7"); // no such row
    REQUIRE(player.listed().empty());
}

TEST_CASE("desktop_launcher.refused")
{
    const Player player("refused");
    const auto games = player.root / "home/games";
    game(games / "one", "Sea Game");
    fs::create_directories(games / "empty");
    auto launcher = player.open();
    launcher.Drop(games / "empty");
    REQUIRE(screen(launcher)["result"]["key"] == "folder_not_game");
    REQUIRE(screen(launcher)["result"]["args"][0] == (games / "empty").string());
    launcher.Drop(games / "nowhere");
    REQUIRE(screen(launcher)["result"]["key"] == "folder_missing");
    REQUIRE(player.listed().empty());

    // A connected folder that goes away keeps its entry and says so; it does not start.
    launcher.Drop(games / "one");
    REQUIRE(!screen(launcher).contains("result"));
    fs::rename(games / "one", games / "away");
    launcher.Act("play", "");
    checked(launcher);
    REQUIRE((launcher.Started().empty() && screen(launcher)["games"][0]["problem"] == "missing"));
    REQUIRE(!screen(launcher).contains("result")); // the row says it
    REQUIRE(screen(launcher)["games"][0]["name"] == "Sea Game");
    fs::rename(games / "away", games / "one");
    launcher.Act("play", "");
    checked(launcher);
    REQUIRE(launcher.Started() == games / "one");

    // The player's folders inside the game folder: the engine would not start there.
    const Player inside("inside");
    auto base = inside.base;
    base.data = inside.root / "home/games/one/data";
    game(inside.root / "home/games/one", "Sea Game");
    Launcher refused(base, inside.places, [](launcher::Level, const std::string &) {});
    refused.Drop(inside.root / "home/games/one");
    refused.Act("play", "");
    checked(refused);
    REQUIRE((refused.Started().empty() && screen(refused)["result"]["key"] == "start_failed"));
}

TEST_CASE("desktop_launcher.list_file")
{
    const Player player("list");
    const auto file = desktop::gamesFile(player.base);
    game(player.root / "home/games/one", "Sea Game");
    // The game a version without a list kept: it is not taken again in place of a damaged list.
    put(desktop::settingsFile(player.base), json{{"game", (player.root / "home/games/one").string()}}.dump());
    put(file, "{");
    // A game started without the launcher, and --folders, leave the damaged list for the launcher to tell of.
    REQUIRE(!desktop::loadGames(player.base).damaged.empty());
    REQUIRE_THROWS(desktop::changeGames(
        player.base, [&](library::Library &games) { desktop::putLast(games, player.root / "home/games/one"); }));
    REQUIRE(fs::file_size(file) == 1);
    {
        const auto launcher = player.open();
        REQUIRE(screen(launcher)["result"]["key"] == "list_damaged");
        REQUIRE(fs::file_size(file.string() + ".damaged") == 1);
    }
    REQUIRE(player.listed().empty());
    {
        auto launcher = player.open();
        REQUIRE(!screen(launcher).contains("result"));
        // The list cannot be written: nothing is connected, and the player is told.
        fs::create_directories(file.string() + ".storm-tmp");
        launcher.Drop(player.root / "home/games/one");
        REQUIRE(screen(launcher)["result"]["key"] == "list_not_saved");
        REQUIRE(screen(launcher)["phase"] == "setup");
        fs::remove(file.string() + ".storm-tmp");
        launcher.Drop(player.root / "home/games/one");
    }
    REQUIRE(player.listed() == std::vector<std::string>{"one"});
}

// Two launchers, and a game started without one: no change of the list is lost, and the screen's rows stay the games
// they were.
TEST_CASE("desktop_launcher.two_at_once")
{
    const Player player("two");
    const auto games = player.root / "home/games";
    for (const char *name : {"one", "two", "three", "four"})
        game(games / name, name);
    auto first = player.open();
    first.Drop(games / "one");
    first.Drop(games / "two");
    settled(first, [](const json &s) { return s["games"][0].contains("bytes") && s["games"][1].contains("bytes"); });
    auto second = player.open();
    second.Drop(games / "three");
    second.Act("delete-game", "0");
    desktop::changeGames(player.base, [&](library::Library &list) { desktop::putLast(list, games / "four"); });
    // The size the first counted when it was opened, or its own action, writes the list.
    first.Act("delete-game", "1");
    REQUIRE(player.listed() == std::vector<std::string>{"three", "four"});
    REQUIRE(desktop::loadGames(player.base).library.last == games / "four");
    REQUIRE(screen(first)["games"].size() == 2);
    REQUIRE(screen(first)["games"][1]["selected"] == true);

    // At the same moment.
    std::vector<std::thread> writers;
    for (int i = 0; i < 8; ++i)
        writers.emplace_back([&player, i] {
            for (int turn = 0; turn < 10; ++turn)
                desktop::changeGames(player.base, [&](library::Library &list) {
                    library::put(list, "/games/" + std::to_string(i) + "-" + std::to_string(turn), {});
                });
        });
    for (auto &writer : writers)
        writer.join();
    REQUIRE(player.listed().size() == 82);
}

// The second click of a double click would answer for what the first one brought under the pointer.
TEST_CASE("desktop_launcher.double_click")
{
    const auto taps = [](storm::ui::DoubleClick double_click) {
        int downs = 0, ups = 0;
        for (const Uint8 clicks : {1, 2})
            for (const Uint32 type : {SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP})
            {
                SDL_Event event{};
                event.type = type;
                event.button.button = SDL_BUTTON_LEFT;
                event.button.clicks = clicks;
                REQUIRE(storm::ui::MouseAsFingers(event, 1.0f, double_click,
                                                  [&](storm::ui::TouchPhase phase, int, float, float, double) {
                                                      ++(phase == storm::ui::TouchPhase::Down ? downs : ups);
                                                  }));
            }
        return std::pair(downs, ups);
    };
    REQUIRE(taps(storm::ui::DoubleClick::Once) == std::pair(1, 1));
    REQUIRE(taps(storm::ui::DoubleClick::Twice) == std::pair(2, 2));
}

TEST_CASE("desktop_launcher.browse")
{
    Player player("browse");
    const auto home = player.root / "home";
    fs::create_directories(home / ".hidden");
    fs::create_directories(home / "Beta");
    fs::create_directories(home / "alpha/inner");
    put(home / "file", "");
    put(home / "bad\xff/x", ""); // no text: it cannot be shown
    player.places.push_back({Place::Kind::Disk, home / "alpha"});
    auto launcher = player.open();
    launcher.Act("add", "");
    launcher.Act("browse-close", "");
    REQUIRE(screen(launcher)["phase"] == "setup");
    launcher.Act("add", "");
    auto browse = browsed(launcher);
    std::vector<std::string> names;
    for (const auto &folder : browse["folders"])
        names.push_back(folder["name"]);
    REQUIRE(names == std::vector<std::string>{"alpha", "Beta", "games", ".hidden"});
    // A listing that comes after another folder was opened is not shown for it.
    launcher.Act("place", "0");
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); // it is ready, and not looked at yet
    launcher.Act("place", "1");
    launcher.Update();
    const auto raced = screen(launcher);
    for (const auto &folder : raced["browse"]["folders"])
        REQUIRE(folder["name"] == "inner");
    launcher.Act("place", "0");
    browse = browsed(launcher);
    launcher.Act("enter", row(browse["folders"], "alpha"));
    REQUIRE(browsed(launcher)["folders"][0]["name"] == "inner");

    fs::permissions(home / "alpha", fs::perms::none);
    launcher.Act("place", "0");
    launcher.Act("enter", row(browsed(launcher)["folders"], "alpha"));
    REQUIRE(browsed(launcher)["problem"] == "unreadable");
    fs::permissions(home / "alpha", fs::perms::owner_all);
}

TEST_CASE("desktop_launcher.places")
{
    const Player player("places");
    const auto root = player.root;
    const auto steam = root / "home/.local/share/Steam/steamapps", library = root / "big disk/SteamLibrary";
    fs::create_directories(steam / "common");
    fs::create_directories(library / "steamapps/common");
    fs::create_directories(root / "home/.steam");
    fs::create_directory_symlink(root / "home/.local/share/Steam", root / "home/.steam/steam");
    put(steam / "libraryfolders.vdf", "\"libraryfolders\"\n{\n\"0\"\n{\n\"path\"\t\t\"" + library.string() +
                                          "\"\n}\n\"1\"\n{\n\"path\" \"/nowhere\"\n}\n}\n");
    fs::create_directories(root / "media/player/Disk");
    fs::create_directories(root / "mnt/games");
    const std::map<std::string, std::string> environment{{"HOME", (root / "home").string()}, {"USER", "player"}};
    std::vector<fs::path> folders;
    for (const auto &place : launcher::Places(
             [&](const char *name) -> const char * {
                 const auto found = environment.find(name);
                 return found == environment.end() ? nullptr : found->second.c_str();
             },
             [](launcher::Level, const std::string &) {}, root))
        folders.push_back(place.folder);
    // Steam's folder once, though two paths lead to it.
    REQUIRE(folders == std::vector<fs::path>{root / "home", steam / "common", library / "steamapps/common",
                                             root / "media/player/Disk", root / "mnt/games"});
}
