#include "script_game.h"

#include "../src/screens/script_screen.h"
#include "compiler.h"
#include "core_impl.h"
#include "fixture_texts.hpp"
#include "platform/layer_files.hpp"
#include "platform/storage.hpp"
#include "script_port.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;

namespace storm::ui
{
namespace
{
std::string ReadText(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
} // namespace

struct ScriptGame::Program
{
    std::vector<ScriptScreen> screens;
    storm::ui_scripts::Attacher attacher{
        {[] { return ReadText(STORM_UI_SCRIPT_LIST); },
         [](const std::string &path) { return fio->_FileOrDirectoryExists(path.c_str()); },
         [this](const std::vector<ScriptScreen> &attached) { screens = attached; }, [this] { screens.clear(); }}};
    storm::ui_scripts::VmPort port{attacher};
    COMPILER compiler;
    FixtureTexts texts;
};

namespace
{
fs::path &FixtureGame()
{
    static fs::path game = STORM_UI_SCRIPT_GAME;
    return game;
}
} // namespace

void ScriptGame::UseGame(fs::path game)
{
    FixtureGame() = std::move(game);
}

ScriptGame &ScriptGame::Get()
{
    static ScriptGame game;
    return game;
}

// The game's files are read while the program compiles, from the game's folder as the working directory (as in the
// engine); the check's own relative paths keep working after it.
ScriptGame::ScriptGame()
{
    for (auto *c : __STORM_CLASSES_REGISTRY) // as CoreImpl::Init: libraries are found by the hash of their name
        c->SetHash(MakeHashValue(c->GetName()));
    const fs::path cwd = fs::current_path();
    fs::current_path(FixtureGame());
    storm::storage::select({.game = FixtureGame().string(),
                            .layers = {.mobileUi = storm::layers::directory("mobile-ui", STORM_UI_SCRIPT_LAYER)}});
    fio->ScanResourcePaths();
    program_ = std::make_unique<Program>();
    core_internal.Compiler = &program_->compiler;
    storm::script::SetAttacher(&program_->attacher);
    program_->compiler.SetProgramDirectory("PROGRAM");
    if (!program_->compiler.CreateProgram("seadogs.c") || !program_->compiler.Run())
        throw std::runtime_error("the fixture game's program does not run");
    fs::current_path(cwd);
}

ScriptGame::~ScriptGame()
{
    program_->compiler.Release();
    storm::script::SetAttacher(nullptr);
    core_internal.Compiler = nullptr;
}

const std::vector<ScriptScreen> &ScriptGame::Screens() const
{
    return program_->screens;
}

ScriptPort &ScriptGame::Port()
{
    return program_->port;
}

void ScriptGame::Set(const std::string &path, const std::string &value)
{
    const size_t dot = path.find('.');
    const size_t bracket = path.find('[');
    const bool element = bracket < dot;
    auto *global = static_cast<VDATA *>(core.GetScriptVariable(path.substr(0, element ? bracket : dot).c_str()));
    if (global && dot == std::string::npos && !element)
    {
        const char *text = nullptr;
        if (global->Get(text))
            global->Set(value);
        else
            global->Set(static_cast<int32_t>(std::stoi(value)));
        return;
    }
    ATTRIBUTES *root = !global || dot == std::string::npos ? nullptr
                       : element ? global->GetAClass(static_cast<uint32_t>(std::stoul(path.substr(bracket + 1))))
                                 : global->GetAClass();
    ATTRIBUTES *at = root ? root->FindAClass(root, path.c_str() + dot + 1) : nullptr;
    if (!at)
        throw std::runtime_error("the fixture game has no " + path);
    at->SetValue(value);
}

screens::Router::ScriptScreens ScriptGame::Entries(const fs::path &pack)
{
    const Json components = Json::parse(ReadText(pack / "components.json"));
    screens::Router::ScriptScreens entries;
    size_t screens = 0;
    for (const ScriptScreen &screen : program_->screens)
    {
        if (screen.interface == kHudInterface)
            continue; // a HUD scene, not a router's screen
        ++screens;
        for (const Json &entry : components.at("components"))
            if (entry.at("tag") == screen.component)
            {
                specs_.push_back(ParseComponentSpec(entry));
                entries.emplace_back(screen.interface, [&screen, spec = specs_.back().get(), this] {
                    return screens::CreateScriptScreen(screen, *spec, program_->port);
                });
            }
    }
    if (entries.size() != screens)
        throw std::runtime_error("the pack " + pack.string() + " lacks a script screen's component");
    return entries;
}
} // namespace storm::ui
