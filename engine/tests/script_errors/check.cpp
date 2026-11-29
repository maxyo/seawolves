// Each script error a scope lives through is reported with the file and line it was raised at, in order.
#include "compiler.h"
#include "core_impl.h"
#include "game_profile.hpp"
#include "platform/android_script_errors.hpp"
#include "platform/storage.hpp"

#include <catch2/catch.hpp>

#include <fstream>
#include <utility>

namespace fs = std::filesystem;
using storm::android::ScriptErrorScope;

namespace
{
void WriteProgram()
{
    static bool written = false;
    if (written)
        return;
    written = true;
    const fs::path game = fs::temp_directory_path() / "script_errors_game";
    fs::create_directories(game / "PROGRAM");
    std::ofstream(game / "PROGRAM" / "main.c")
        << "#include \"first.c\"\n#include \"second.c\"\n#include \"leave.c\"\n#include \"refused.c\"\n"
           "int Both()\n{\n\tFirst();\n\tSecond();\n\treturn 1;\n}\n";
    std::ofstream(game / "PROGRAM" / "first.c") << "void First()\n{\n\tint zero = 0;\n\tint value = 1 / zero;\n}\n";
    std::ofstream(game / "PROGRAM" / "refused.c")
        << "int Refused()\n{\n\tint value = 5;\n\tfor (int n = 0; n < 3; n++)\n\t\tvalue = value - \"x\";\n"
           "\tvalue = value * \"y\";\n\treturn value;\n}\n";
    std::ofstream(game / "PROGRAM" / "second.c") << "void Second()\n{\n\tint values[2];\n\tvalues[5] = 1;\n}\n";
    std::ofstream(game / "PROGRAM" / "leave.c")
        << "int reached = 0;\n"
           "void Arm()\n{\n\tSetEventHandler(\"Leave\", \"Caller\", 0);\n\tSetEventHandler(\"Build\", \"Build\", 0);\n"
           "\tSetEventHandler(\"Raise\", \"Raise\", 0);\n\tSetEventHandler(\"Raised\", \"Leave\", 0);\n"
           "\tSetEventHandler(\"Raised\", \"Build\", 0);\n}\n"
           "void Leave()\n{\n\tint left = 1;\n\tExitProgram();\n\treached = reached + 1;\n}\n"
           "void Caller()\n{\n\tint called = 1;\n\tLeave();\n\treached = reached + 10;\n}\n"
           "void Build()\n{\n\tint count;\n\tstring name;\n\tint data = GetEventData();\n"
           "\treached = reached + 100;\n}\n"
           "void Raise()\n{\n\tint raised = 1;\n\tEvent(\"Raised\", \"l\", raised);\n\treached = reached + 1000;\n}\n"
           "int HowFar()\n{\n\treturn reached;\n}\n";
    fs::current_path(game);
    storm::setGameProfile(storm::GameProfile::Legacy);
    storm::storage::select({.game = game, .saves = game / "saves"});
    fio->ScanResourcePaths();
}

// The program compiled with debug information (as the compile check sets it) or without (engine.ini's default).
struct Program
{
    const bool written = (WriteProgram(), true); // the game's folders before the compiler exists
    std::vector<std::string> diagnostics;
    COMPILER compiler;

    explicit Program(bool debug_information)
    {
        core_internal.Compiler = &compiler;
        if (debug_information)
            compiler.ConfigureCompileCheck(&diagnostics, true);
        compiler.SetProgramDirectory("PROGRAM");
        REQUIRE(compiler.BC_LoadSegment("main.c"));
    }
    ~Program()
    {
        compiler.Release();
        core_internal.Compiler = nullptr;
    }
    void Run(const char *function = "Both")
    {
        std::string value;
        REQUIRE(compiler.RunScriptFunction(function, value));
    }
};
} // namespace

TEST_CASE("an error in one file and then in another are reported in that order, each with its place")
{
    Program program(true);
    const uint64_t epoch = storm::android::scriptErrorEpoch;
    ScriptErrorScope outer;
    {
        ScriptErrorScope inner;
        program.Run();
        REQUIRE(inner.errors().size() >= 2);
        CHECK(inner.errors()[0].file == "first.c");
        CHECK(inner.errors()[0].line == 4);
        CHECK(inner.errors()[1].file == "second.c");
        CHECK(inner.errors()[1].line == 4);
    }
    CHECK(outer.errors().size() == storm::android::scriptErrorEpoch - epoch);
}

TEST_CASE("without debug information an error is placed in its segment, without a line")
{
    Program program(false);
    ScriptErrorScope scope;
    program.Run();
    REQUIRE(!scope.errors().empty());
    for (const auto &error : scope.errors())
    {
        CHECK(error.file == "main.c");
        CHECK(error.line == 0);
    }
}

// TEHO's engine.ini compiles with debug information: once the program asked to exit, a running function stops at its
// next line. It ends as a returned one does: the engine raises events in what is left of that frame.
TEST_CASE("functions stopped by the program's exit leave the script stack as they found it")
{
    Program program(true);
    std::string value;
    REQUIRE(program.compiler.RunScriptFunction("Arm", value));
    program.compiler.ProcessFrame(0); // the handlers are armed from the next frame on
    const auto reached = [&] {
        const bool exiting = std::exchange(core_internal.Exit_flag, false);
        REQUIRE(program.compiler.RunScriptFunction("HowFar", value));
        core_internal.Exit_flag = exiting;
        return value;
    };
    {
        ScriptErrorScope errors;
        SECTION("the function that asked, and its caller")
        {
            core.Event("Leave");
        }
        SECTION("an event raised after it, with a value for its handler")
        {
            core.Event("Leave");
            core.Event("Build", "l", 7);
        }
        SECTION("the handlers of an event a running function raised, and that function")
        {
            core.Event("Raise");
        }
        CHECK(errors.errors().empty());
    }
    CHECK(reached() == "0");
    core_internal.Exit_flag = false;
}

TEST_CASE("a refused operation is reported once at its place, however often it runs")
{
    Program program(true);
    ScriptErrorScope scope;
    program.Run("Refused");
    REQUIRE(scope.errors().size() == 2);
    CHECK(scope.errors()[0].line == 5);
    CHECK(scope.errors()[1].line == 6);
}
