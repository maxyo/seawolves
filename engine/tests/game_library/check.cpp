#include "platform/app_games.hpp"
#include "platform/game_library.hpp"

#include <catch2/catch.hpp>

#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace storm::library;

namespace
{
void put(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

fs::path scratch(const std::string &name)
{
    const auto root = fs::temp_directory_path() / ("game-library-" + name);
    std::error_code absent;
    fs::permissions(root / "closed", fs::perms::owner_all, absent);
    fs::remove_all(root);
    return root;
}

void game(const fs::path &root, const std::string &title)
{
    put(root / "Engine.ini", "");
    put(root / "Program/_LSC_on_off.h",
        "#define VERSION_NUMBER1 \"" + title + "  \"\r\n#define VERSION_NUMBER2 \"ver. 1.7\"\r\n");
    put(root / "RESOURCE/INI/TEXTS/language.ini", "; a comment = 1\r\ndefaultLanguage = Russian ; ours\r\n");
}

std::string refused(const std::string &text, FolderKind kind = FolderKind::Absolute)
{
    try
    {
        parse(text, kind);
    }
    catch (const std::runtime_error &error)
    {
        return error.what();
    }
    return {};
}

std::string listed(const std::string &folder)
{
    return R"({"format": 1, "games": [{"folder": ")" + folder + R"(", "title": "", "version": ""}]})";
}

Refusal refusal(const fs::path &folder)
{
    try
    {
        describe(folder);
    }
    catch (const NotPlayable &error)
    {
        return error.refusal;
    }
    FAIL(folder.string() + " is playable");
    return {};
}
} // namespace

TEST_CASE("game_library.file")
{
    const auto file = scratch("file") / "config/games.json";
    REQUIRE(!load(file, FolderKind::Absolute).found);
    Library library;
    put(library, storm::storage::utf8Path("/games/Корсары"), {"Корсары", "ver. 1", "russian"}).bytes =
        12'000'000'000ull;
    put(library, "/games/two", {});
    library.last = "/games/two";
    {
        const Lock lock(file);
        save(file, library);
    }

    const auto loaded = load(file, FolderKind::Absolute);
    REQUIRE((loaded.found && loaded.damaged.empty()));
    REQUIRE(loaded.library.games.size() == 2);
    const auto &one = loaded.library.games[0], &two = loaded.library.games[1];
    REQUIRE(one.folder == storm::storage::utf8Path("/games/Корсары"));
    REQUIRE((one.title == "Корсары" && one.version == "ver. 1" && one.bytes == 12'000'000'000ull));
    REQUIRE((two.title.empty() && !two.bytes && loaded.library.last == two.folder));

    // The same folder again is the same entry.
    auto changed = loaded.library;
    put(changed, one.folder, {"Корсары", "ver. 2", "russian"});
    REQUIRE((changed.games.size() == 2 && changed.games[0].version == "ver. 2" && changed.games[0].bytes == one.bytes));

    remove(changed, "/games/two");
    REQUIRE((changed.games.size() == 1 && changed.last.empty()));
}

// A write that fails (here: its temporary file cannot be made) leaves the list as it was.
TEST_CASE("game_library.failed_write")
{
    const auto file = scratch("write") / "games.json";
    fs::create_directories(file.parent_path());
    Library library;
    put(library, "/games/one", {});
    save(file, library);
    fs::create_directories(file.string() + ".storm-tmp");
    put(library, "/games/two", {});
    REQUIRE_THROWS(save(file, library));
    REQUIRE(load(file, FolderKind::Absolute).library.games.size() == 1);
}

TEST_CASE("game_library.damaged")
{
    const auto file = scratch("damaged") / "games.json";
    const auto text = [](const fs::path &path) { return storm::library::detail::fileText(path); };
    put(file, "first {");
    put(file.string() + ".damaged", "earlier {");
    const auto loaded = load(file, FolderKind::Absolute);
    REQUIRE((loaded.found && loaded.library.games.empty() && !loaded.damaged.empty()));
    REQUIRE(text(file) == "first {"); // reading leaves it
    // Each damaged list is kept; an empty one takes its place.
    REQUIRE(setAside(file) == file.string() + ".damaged-2");
    REQUIRE(text(file.string() + ".damaged") == "earlier {");
    REQUIRE(text(file.string() + ".damaged-2") == "first {");
    const auto now = load(file, FolderKind::Absolute);
    REQUIRE((now.found && now.damaged.empty() && now.library.games.empty()));
}

TEST_CASE("game_library.untrusted")
{
    REQUIRE(refused(R"({"format": 1, "games": []})").empty());
    for (const char *text :
         {"", "[]", "{}", R"({"format": 2, "games": []})", R"({"format": 1})", R"({"format": 1, "games": {}})",
          R"({"format": 1, "games": [5]})", R"({"format": 1, "games": [{"folder": "/a", "title": "", "version": 1}]})",
          R"({"format": 1, "games": [{"folder": "/a", "title": "", "version": "", "bytes": -1}]})",
          R"({"format": 1, "games": [{"folder": "/a", "title": "", "version": "", "key": "../x"}]})",
          R"({"format": 1, "games": [{"folder": "/a", "title": "", "version": "", "build": "0123456789ABCDEF"}]})",
          R"({"format": 1, "games": [], "last": "/a"})", R"({"format": 1, "games": [], "last": 1})",
          R"({"format": 1, "games": [{"folder": "/a", "title": "", "version": ""},
                                     {"folder": "/a", "title": "", "version": ""}]})"})
    {
        INFO(text);
        REQUIRE(!refused(text).empty());
    }
    REQUIRE(refused(listed("/games/one")).empty());
    for (const char *folder : {"", "games/one", "/games/../home", "/games/a\\u0000b"})
    {
        INFO(folder);
        REQUIRE(!refused(listed(folder)).empty());
    }
    // The application's own folders of games: nothing that leads elsewhere.
    for (const char *folder : {"game", "game-0123456789abcdef", "game-0123456789abcdef-12"})
    {
        INFO(folder);
        REQUIRE(refused(listed(folder), FolderKind::Name).empty());
    }
    for (const char *folder :
         {"", ".", "..", "/data", "a/b", "../saves", "one", "game-", "game2", "game-0123456789abcde",
          "game-0123456789abcdef-", "game-0123456789abcdef/..", "game-0123456789abcdef-1/a"})
    {
        INFO(folder);
        REQUIRE(!refused(listed(folder), FolderKind::Name).empty());
    }
}

TEST_CASE("game_library.describe")
{
    const auto root = scratch("describe");
    game(root / "one", "Sea Game");
    const auto one = describe(root / "one");
    REQUIRE((one.title == "Sea Game" && one.version == "ver. 1.7" && one.language == "russian"));

    game(root / "old", "\xCA\xEE\xF0\xF1\xE0\xF0\xFB"); // Windows-1251
    REQUIRE(describe(root / "old").title == "Корсары");

    game(root / "untitled", "");
    REQUIRE(describe(root / "untitled").title.empty());

    REQUIRE(refusal(root / "nowhere") == Refusal::Missing);
    REQUIRE(refusal(root / "one/Engine.ini") == Refusal::NotGame);
    for (const char *part : {"Program", "RESOURCE", "Engine.ini"})
    {
        INFO(part);
        game(root / "part", "Part");
        fs::remove_all(root / "part" / part);
        REQUIRE(refusal(root / "part") == Refusal::NotGame);
    }
    game(root / "closed", "Closed");
    fs::permissions(root / "closed", fs::perms::none);
    REQUIRE(refusal(root / "closed") == Refusal::Unreadable);
    fs::permissions(root / "closed", fs::perms::owner_all);
    // A header that is there and cannot be read is no game without a title.
    game(root / "header", "Header");
    fs::permissions(root / "header/Program/_LSC_on_off.h", fs::perms::none);
    REQUIRE(refusal(root / "header") == Refusal::Unreadable);
}

TEST_CASE("game_library.bytes")
{
    const auto root = scratch("bytes");
    put(root / "game/a", "12345");
    put(root / "game/deep/er/b", "123");
    put(root / "outside/c", "1234567");
    fs::create_symlink(root / "outside/c", root / "game/linked");
    fs::create_directory_symlink(root / "outside", root / "game/folder");
    std::atomic<bool> stop = false;
    REQUIRE(folderBytes(root / "game", stop) == 8);
    stop = true;
    REQUIRE(!folderBytes(root / "game", stop));
}

namespace
{
struct App
{
    explicit App(const std::string &name) : root(scratch(name)), games{root / "storm", root / "external"}
    {
        fs::create_directories(games.root);
    }
    fs::path root;
    AppGames games;
    std::vector<std::string> warnings;
    Warn warn = [this](const std::string &line) { warnings.push_back(line); };

    std::string read(const char *file) const
    {
        return storm::library::detail::fileText(games.user / file);
    }
    // What the import does: the copy gets its name and its place.
    std::string add(const std::string &title, const std::string &script = "")
    {
        game(root / "copy", title);
        put(root / "copy/Program/main.c", script);
        const auto name = admission(games, root / "copy").name;
        fs::rename(root / "copy", games.root / name);
        refresh(games, warn, name);
        return name;
    }
};
} // namespace

// The one game of the versions without a list keeps its folder and its saves; the next ones get their own.
TEST_CASE("game_library.app_former_game")
{
    App app("former");
    game(app.games.root / "game", "First");
    put(app.games.user / "SaveData/player/one", "save");
    const auto library = refresh(app.games, app.warn).library;
    REQUIRE((library.games.size() == 1 && library.last == "game" && library.games[0].title == "First"));
    const auto first = selected(app.games);
    REQUIRE(
        (first && first->game == app.games.root / "game" && first->player == app.games.user && first->others.empty()));
    REQUIRE(first->build == buildIdentity(app.games.root / "game"));

    const auto name = app.add("Second");
    REQUIRE(isAppGame(name));
    const auto second = selected(app.games);
    REQUIRE((second->game == app.games.root / name && second->player.parent_path() == app.games.user / "games"));
    REQUIRE((second->others.size() == 1 && second->others[0].saves == app.games.user / "SaveData"));
    REQUIRE((second->others[0].until && second->others[0].title.empty()));
    select(app.games, "game");
    REQUIRE(selected(app.games)->player == app.games.user);
    REQUIRE_THROWS(select(app.games, "game-0123456789abcdef"));
    REQUIRE(app.read("SaveData/player/one") == "save");
    REQUIRE(app.warnings.empty());

    // The first game taken away and put back finds its saves again, now below another name.
    forget(app.games, "game");
    fs::remove_all(app.games.root / "game");
    REQUIRE(app.add("First") != "game");
    REQUIRE(selected(app.games)->player == app.games.user);
}

TEST_CASE("game_library.app_new")
{
    App app("new");
    REQUIRE(!selected(app.games));
    app.add("First");
    const auto first = selected(app.games);
    REQUIRE(first->player == app.games.user); // the folder is the first game's that asks
    app.add("Second");
    REQUIRE(selected(app.games)->others.empty()); // it had no saves of another game
}

TEST_CASE("game_library.app_admission")
{
    App app("admission");
    const auto one = app.add("Game", "one"), two = app.add("Game", "two");
    REQUIRE((two == one + "-2" && app.add("Game", "three") == one + "-3"));
    // The same game, whatever its version: the same saves.
    const auto third = selected(app.games)->player;
    select(app.games, one);
    REQUIRE(selected(app.games)->player == third);

    fs::copy(app.games.root / two, app.root / "again", fs::copy_options::recursive);
    const auto again = admission(app.games, app.root / "again");
    REQUIRE((again.name.empty() && again.same == two));

    // A folder that is there without an entry is not written over, and a cut short removal leaves the game listed.
    forget(app.games, two);
    REQUIRE(admission(app.games, app.root / "again").name == one + "-4");
    REQUIRE(refresh(app.games, app.warn).library.games.size() == 3);
}

TEST_CASE("game_library.app_removal")
{
    App app("removal");
    const auto one = app.add("One"), two = app.add("Two");
    const auto build = selected(app.games)->build;
    const auto player = selected(app.games)->player;
    put(player / "SaveData/player/save", "save");
    const auto removed = forget(app.games, two);
    REQUIRE((removed.build == build && removed.library.last == one && removed.library.games.size() == 1));
    fs::remove_all(app.games.root / two);
    app.add("Two");
    REQUIRE((selected(app.games)->player == player && fs::exists(player / "SaveData/player/save")));

    // The files of another folder that are the same build still need its caches.
    fs::copy(app.games.root / one, app.games.root / (one + "-2"), fs::copy_options::recursive);
    refresh(app.games, app.warn);
    REQUIRE(forget(app.games, one).build.empty());
}

TEST_CASE("game_library.app_damaged_list")
{
    App app("damaged-list");
    game(app.games.root / "game", "First");
    refresh(app.games, app.warn);
    const auto second = app.add("Second");
    const auto player = selected(app.games)->player;
    put(app.games.list(), "{");
    REQUIRE_THROWS(selected(app.games));
    REQUIRE_THROWS(select(app.games, "game"));

    // Without the storage nothing is written.
    REQUIRE(refresh({app.games.user, {}}, app.warn).library.games.empty());
    REQUIRE(app.read("games.json") == "{");

    const auto library = refresh(app.games, app.warn).library;
    REQUIRE((library.games.size() == 2 && library.last == "game"));
    REQUIRE(app.read("games.json.damaged") == "{");
    REQUIRE(selected(app.games)->player == app.games.user);
    select(app.games, second);
    REQUIRE(selected(app.games)->player == player);
}

TEST_CASE("game_library.app_storage_away")
{
    App app("away");
    game(app.games.root / "game", "First");
    refresh(app.games, app.warn);
    const auto list = app.read("games.json");
    REQUIRE(refresh({app.games.user, app.root / "nowhere"}, app.warn).library.games.size() == 1);
    REQUIRE(app.read("games.json") == list);
}

// Nothing can be written: the games are shown all the same, at every try, and nothing on the disk changes. With room
// again the next look saves what this one could not.
TEST_CASE("game_library.app_full_disk")
{
    App app("full");
    game(app.games.root / "game", "First");
    game(app.games.root / "game-0123456789abcdef", "Second");
    put(app.games.user / "SaveData/player/one", "save");
    const auto closed = [&](bool on) {
        fs::permissions(app.games.user, fs::perms::owner_write, on ? fs::perm_options::remove : fs::perm_options::add);
    };
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        closed(true);
        const auto now = refresh(app.games, app.warn);
        closed(false);
        REQUIRE((now.library.games.size() == 2 && now.library.last == "game" && !now.unsaved.empty()));
        REQUIRE(now.library.games[0].title == "First");
        REQUIRE(!fs::exists(app.games.list()));
        REQUIRE(!fs::exists(keysFile(app.games.user)));
        // The lock can be taken, the rest not.
        put(app.games.user / "games.json.lock", "");
    }
    // The list alone can be written: it would name a key no folder has.
    put(app.games.user / "keys.storm-tmp/in the way", "");
    REQUIRE(!refresh(app.games, app.warn).unsaved.empty());
    REQUIRE(!fs::exists(app.games.list()));
    fs::remove_all(app.games.user / "keys.storm-tmp");
    // An import must not take a list that is not saved for its success.
    closed(true);
    REQUIRE_THROWS(refresh(app.games, app.warn, "game"));
    closed(false);
    REQUIRE(refresh(app.games, app.warn).unsaved.empty());
    REQUIRE(selected(app.games)->player == app.games.user);
}

// One game that cannot be read does not hide the others.
TEST_CASE("game_library.app_unreadable")
{
    App app("unreadable");
    const std::string bad = "game-0123456789abcdef";
    game(app.games.root / bad, "Bad");
    put(app.games.root / bad / "Program/main.c", "void Main() {}");
    game(app.games.root / "game", "First");
    fs::permissions(app.games.root / bad / "Program/main.c", fs::perms::none);
    const auto now = refresh(app.games, app.warn);
    REQUIRE((now.library.games.size() == 1 && now.library.last == "game" && now.unsaved.empty()));
    REQUIRE((now.unreadable.size() == 1 && now.unreadable[0].first == bad));
    fs::permissions(app.games.root / bad / "Program/main.c", fs::perms::owner_all);
    const auto again = refresh(app.games, app.warn);
    REQUIRE((again.library.games.size() == 2 && again.unreadable.empty()));
}

// The saves of a game that came back under a key that does not lead to them, or that is not there any more.
TEST_CASE("game_library.app_other_saves")
{
    App app("other");
    put(app.games.user / "SaveData/player/one", "save"); // of the versions with one game
    app.add("First");
    const auto old = app.add("", "one");
    const auto player = selected(app.games)->player;
    const auto former = selected(app.games)->others;
    REQUIRE((former.size() == 1 && former[0].saves == app.games.user / "SaveData" && former[0].until));
    const auto updated = app.add("", "two");
    REQUIRE(selected(app.games)->others.size() == 1); // the other one is still that game's
    forget(app.games, old);
    fs::remove_all(app.games.root / old);
    auto others = selected(app.games)->others;
    REQUIRE((others.size() == 2 && others[1].saves == player / "SaveData" && !others[1].until));
    REQUIRE(others[1].title.empty());

    // The first game of all gone: all its saves, whenever they were made, by its title.
    const auto first = app.games.root / utf8Text(select(app.games, updated).games[0].folder);
    forget(app.games, utf8Text(first.filename()));
    fs::remove_all(first);
    others = selected(app.games)->others;
    REQUIRE((others.size() == 2 && others[0].saves == app.games.user / "SaveData" && !others[0].until));
    REQUIRE(others[0].title == "First");
}

// Scripts that change between two starts: the title that keys the saves too.
// An update of a mod whose title has its version: changed in place, and as another copy beside it.
TEST_CASE("game_library.app_version_in_title")
{
    App app("version");
    app.add("First");
    const auto name = app.add("Sea Mod v.1.3.2 ATR");
    const auto player = selected(app.games)->player;
    game(app.games.root / name, "Sea Mod v.1.3.3 ATR");
    prepare(app.games, name, app.warn);
    REQUIRE((selected(app.games)->player == player && selected(app.games)->title == "Sea Mod v.1.3.3 ATR"));
    REQUIRE(app.add("Sea Mod v.1.4.0 ATR") != name);
    REQUIRE(selected(app.games)->player == player);
    // Renamed as well: the folder it had.
    game(app.games.root / name, "Sea Mod v.1.5.0 Renamed");
    prepare(app.games, name, app.warn);
    REQUIRE(selected(app.games)->player == player);
    REQUIRE(app.warnings.empty());
}

TEST_CASE("game_library.app_key_change")
{
    App app("key");
    app.add("First");
    const auto name = app.add("");
    const auto player = selected(app.games)->player;
    const auto build = selected(app.games)->build;
    game(app.games.root / name, "Named");
    const auto library = prepare(app.games, name, app.warn);
    REQUIRE((library.games[1].title == "Named" && library.games[1].build != build));
    REQUIRE(selected(app.games)->player == player);
    // Without its entry too: its folder names both keys.
    forget(app.games, name);
    refresh(app.games, app.warn, name);
    REQUIRE(selected(app.games)->player == player);
    REQUIRE(app.warnings.empty());

    fs::remove_all(app.games.root / name / "Program");
    REQUIRE_THROWS_AS(prepare(app.games, name, app.warn), NotPlayable);
}
