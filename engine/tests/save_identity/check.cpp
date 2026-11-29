// A save record's description carries the hero and the place of the game in progress after the game's own fields
// (save_identity.hpp): the game's own functions answer, with no interface script attached.
#include "compiler.h"
#include "core_impl.h"
#include "game_profile.hpp"
#include "platform/storage.hpp"
#include "save_identity.hpp"
#include "vma.hpp"

#include <catch2/catch.hpp>

#include <filesystem>
#include <fstream>
#include <memory>

namespace fs = std::filesystem;

namespace
{
// What the games define of the functions the identity asks (their bodies are the check's own).
constexpr char kProgram[] = R"(
int nMainCharacterIndex = 1;
object Characters[3];
ref pchar;

string GetFullName(ref chr)
{
	return chr.name + " " + chr.lastname;
}

string GetCurLocationName()
{
	return "Harbour";
}

string GetPlayTime()
{
	return "1:02:03";
}

float GetTime()
{
	return 13.5;
}

string GetStringTime(float time)
{
	if (time == 13.5) return "13:30";
	return "?";
}

int GetDataDay()
{
	return 2;
}

int GetDataMonth()
{
	return 10;
}

int GetDataYear()
{
	return 1654;
}

string GetStringDate(int day, int month, int year)
{
	return day + "." + month + "." + year;
}

void Main()
{
	Characters[1].name = "Hero";
	Characters[1].lastname = "One";
	makeref(pchar, Characters[nMainCharacterIndex]);
}
)";

struct Game
{
    std::unique_ptr<COMPILER> compiler; // made once the game is chosen: it reads the game's folders
    Game()
    {
        for (auto *c : __STORM_CLASSES_REGISTRY) // as CoreImpl::Init: classes are found by the hash of their name
            c->SetHash(MakeHashValue(c->GetName()));
        const fs::path game = fs::temp_directory_path() / "game";
        fs::create_directories(game / "PROGRAM");
        std::ofstream(game / "PROGRAM" / "main.c") << kProgram;
        fs::current_path(game);
        storm::setGameProfile(storm::GameProfile::Legacy);
        storm::storage::select({.game = game});
        fio->ScanResourcePaths();
        compiler = std::make_unique<COMPILER>();
        core_internal.Compiler = compiler.get();
        compiler->SetProgramDirectory("PROGRAM");
        REQUIRE(compiler->CreateProgram("main.c"));
        compiler->Run();
    }
    ~Game()
    {
        compiler->Release();
        core_internal.Compiler = nullptr;
    }
};
} // namespace

TEST_CASE("save_identity")
{
    Game game;
    const auto identity = storm::save::CurrentSaveIdentity();
    REQUIRE(identity);
    CHECK(identity->hero == "Hero One"); // the game's function was given the hero
    CHECK(identity->location == "Harbour");
    CHECK(identity->playTime == "1:02:03");
    CHECK(identity->stamp == "13:30  2.10.1654");
    CHECK(storm::save::DescribeSave("fields") == "fields@Hero One@Harbour");

    // Before a game is in progress: the game's fields alone.
    static_cast<VDATA *>(core.GetScriptVariable("nMainCharacterIndex"))->Set(int32_t{-1});
    CHECK(!storm::save::CurrentSaveIdentity());
    CHECK(storm::save::DescribeSave("fields") == "fields");
}
