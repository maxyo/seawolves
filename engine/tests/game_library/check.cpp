#include "platform/game_library.hpp"

#include <catch2/catch.hpp>

#include <fstream>
#include <string>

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
    const auto text = [](const fs::path &path) { return storm::desktop::detail::fileText(path); };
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
    // Names below the application's folder of games: nothing that leads elsewhere.
    REQUIRE(refused(listed("one"), FolderKind::Name).empty());
    for (const char *folder : {"", ".", "..", "/data", "a/b", "../saves", "a\\\\b"})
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
