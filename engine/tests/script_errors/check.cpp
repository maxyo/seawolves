// Each script error a scope lives through is reported with the file and line it was raised at, in order.
#include "compiler.h"
#include "core_impl.h"
#include "game_profile.hpp"
#include "platform/android_script_errors.hpp"
#include "platform/storage.hpp"

#include <catch2/catch.hpp>

#include <fstream>

namespace fs = std::filesystem;
using storm::android::ScriptErrorScope;

namespace
{
void WriteProgram()
{
    const fs::path game = fs::temp_directory_path() / "script_errors_game";
    fs::create_directories(game / "PROGRAM");
    std::ofstream(game / "PROGRAM" / "main.c") << "#include \"first.c\"\n#include \"second.c\"\n"
                                                  "int Both()\n{\n\tFirst();\n\tSecond();\n\treturn 1;\n}\n";
    std::ofstream(game / "PROGRAM" / "first.c") << "void First()\n{\n\tint zero = 0;\n\tint value = 1 / zero;\n}\n";
    std::ofstream(game / "PROGRAM" / "second.c") << "void Second()\n{\n\tint values[2];\n\tvalues[5] = 1;\n}\n";
    fs::current_path(game);
    storm::setGameProfile(storm::GameProfile::Legacy);
    storm::storage::select({.game = game, .saves = game / "saves"});
    fio->ScanResourcePaths();
}
} // namespace

TEST_CASE("an error in one file and then in another are reported in that order, each with its place")
{
    WriteProgram();
    std::vector<std::string> diagnostics;
    COMPILER compiler;
    core_internal.Compiler = &compiler;
    compiler.ConfigureCompileCheck(&diagnostics, true);
    compiler.SetProgramDirectory("PROGRAM");
    REQUIRE(compiler.BC_LoadSegment("main.c"));

    const uint64_t epoch = storm::android::scriptErrorEpoch;
    ScriptErrorScope outer;
    {
        ScriptErrorScope inner;
        std::string value;
        REQUIRE(compiler.RunScriptFunction("Both", value));
        REQUIRE(inner.errors().size() >= 2);
        CHECK(inner.errors()[0].file == "first.c");
        CHECK(inner.errors()[0].line == 4);
        CHECK(inner.errors()[1].file == "second.c");
        CHECK(inner.errors()[1].line == 4);
    }
    CHECK(outer.errors().size() == storm::android::scriptErrorEpoch - epoch);
    compiler.Release();
    core_internal.Compiler = nullptr;
}
