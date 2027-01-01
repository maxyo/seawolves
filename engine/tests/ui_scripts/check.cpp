// The touch interface's scripts (app/mobile-ui) on the production compiler and VM: the segments of the pack's list
// attached to a program, isolated when they fail, kept out of its saves; the probe of what the game offers; the
// screens' scripts through the VM side of script screens, with the cost of a build and of a tap.
#include "compiler.h"
#include "core_impl.h"
#include "../../src/libs/ui/tools/fixture_texts.hpp"
#include "istring.hpp"
#include "game_profile.hpp"
#include "logging.hpp"
#include "platform/layer_files.hpp"
#include "platform/storage.hpp"
#include "save_state.hpp"
#include "save_state_highseas.hpp"
#include "script_libriary.h"
#include "script_port.hpp"
#include "game_text_pads.hpp"
#include "numbers.h"
#include "screens/admission.h"
#include "screens/script_props.h"
#include "storm_ui/interface_model.h"
#include "utf8.h"
#include "v_s_stack.h"
#include "vma.hpp"

#include <catch2/catch.hpp>
#include <spdlog/sinks/ringbuffer_sink.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <type_traits>

#include <sys/resource.h>

namespace fs = std::filesystem;
using storm::ui::Json;

namespace
{
std::string Environment(const char *name)
{
    const char *value = std::getenv(name);
    REQUIRE(value != nullptr);
    return value;
}

std::string ReadText(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The game: a fixture folder of tests/ui_scripts (`game`, or `game-cl`: the windows of a later game of the family, as
// node ids only) with the application's mobile-ui layer over it. The working directory is the game's, as in the engine.
void MakeGame(const std::string &folder)
{
    static std::string made;
    if (made == folder)
        return;
    if (made.empty())
        for (auto *c : __STORM_CLASSES_REGISTRY) // as CoreImpl::Init: libraries are found by the hash of their name
            c->SetHash(MakeHashValue(c->GetName()));
    made = folder;
    // The fixture game, read only (saves are made in memory), with the interface's layer over it as on a phone.
    const fs::path root = Environment("STORM_UI_TESTS") + "/" + folder;
    fs::current_path(root);
    storm::storage::select(
        {.game = root, .layers = {.mobileUi = storm::layers::directory("mobile-ui", Environment("STORM_UI_LAYER"))}});
    fio->ScanResourcePaths();
    // The fixture's profile, detected from its files as the engine does at start (it chooses the adapter set).
    storm::setGameProfile(
        storm::detectGameProfile([](const std::string &path) { return fio->_FileOrDirectoryExists(path.c_str()); },
                                 [](const std::string &reason) { FAIL("fixture game profile: " << reason); }));
}

std::string PackList()
{
    return ReadText(Environment("STORM_MOBILE_UI") + "/design/scripts.json");
}

// The lines the engine and the compiler log while it lives.
struct Log
{
    std::shared_ptr<spdlog::sinks::ringbuffer_sink_mt> sink = std::make_shared<spdlog::sinks::ringbuffer_sink_mt>(256);
    Log()
    {
        spdlog::default_logger()->sinks().push_back(sink);
        storm::logging::getOrCreateLogger("error")->sinks().push_back(sink);
    }
    ~Log()
    {
        for (const auto &logger : {spdlog::default_logger(), storm::logging::getOrCreateLogger("error")})
            std::erase(logger->sinks(), sink);
    }
    bool Has(std::string_view text) const
    {
        for (const std::string &line : sink->last_formatted())
            if (line.find(text) != std::string::npos)
                return true;
        return false;
    }
};

// A program with the pack's segments attached by the production attacher.
struct Vm
{
    const bool made; // the game's folders before the compiler exists
    storm::ui::FixtureTexts texts;
    std::vector<storm::ui::ScriptScreen> screens;
    int released = 0;
    storm::ui_scripts::Attacher attacher;
    COMPILER compiler;

    explicit Vm(std::string list = PackList(), const std::string &game = "game")
        : made((MakeGame(game), true)),
          attacher({[list] { return list; },
                    [](const std::string &path) { return fio->_FileOrDirectoryExists(path.c_str()); },
                    [this](const std::vector<storm::ui::ScriptScreen> &attached) { screens = attached; },
                    [this] {
                        screens.clear();
                        ++released;
                    },
                    [](const std::string &) {}})
    {
        core_internal.Compiler = &compiler;
        storm::script::SetAttacher(&attacher);
        compiler.SetProgramDirectory("PROGRAM");
    }
    ~Vm()
    {
        compiler.Release();
        storm::script::SetAttacher(nullptr);
        core_internal.Compiler = nullptr;
    }
    void Start()
    {
        REQUIRE(compiler.CreateProgram("seadogs.c"));
        compiler.Run();
    }
    bool Loaded(const char *segment)
    {
        return compiler.BC_SegmentIsLoaded(segment);
    }
    int Integer(const char *name)
    {
        auto *value = static_cast<VDATA *>(core.GetScriptVariable(name));
        REQUIRE(value != nullptr);
        return value->GetInt();
    }
};

// The globals of the game's interface in a recorded state: "game": {name: whole number or text}, or
// {"Global.attribute.…": whole number or text} for an attribute of a global object, made when the fixture lacks it.
void SetGame(const Json &recorded)
{
    if (!recorded.contains("game"))
        return;
    for (const auto &[name, value] : recorded.at("game").items())
    {
        const size_t dot = name.find('.');
        auto *variable = static_cast<VDATA *>(core.GetScriptVariable(name.substr(0, dot).c_str()));
        REQUIRE(variable != nullptr);
        if (dot == std::string::npos)
        {
            if (value.is_string())
                variable->Set(value.get<std::string>());
            else
                variable->Set(static_cast<int32_t>(value.get<int>()));
            continue;
        }
        ATTRIBUTES *root = variable->GetAClass();
        REQUIRE(root != nullptr);
        ATTRIBUTES *at = root->CreateSubAClass(root, name.c_str() + dot + 1);
        REQUIRE(at != nullptr);
        at->SetValue(value.is_string() ? value.get<std::string>() : std::to_string(value.get<int>()));
    }
}

// The saved values of the program's globals by name (the attribute names they use are codes of the save's name codec,
// which only grows, so a code stays the same).
std::map<std::string, std::vector<char>> GameState(Vm &vm)
{
    const std::vector<char> raw = vm.compiler.SerializeState();
    storm::save::ParsedState state;
    std::string error;
    REQUIRE(storm::save::parseState(raw.data(), raw.size(), state, error));
    std::map<std::string, std::vector<char>> values;
    for (size_t n = 0; n < state.variables.size(); n++)
    {
        const size_t end = n + 1 < state.variables.size() ? state.variables[n + 1].values : raw.size();
        values[state.variables[n].name].assign(raw.begin() + state.variables[n].values, raw.begin() + end);
    }
    return values;
}

std::string List(const std::string &segments)
{
    return R"({"segments": [{"file": "interface/touch/core/core.c", "core": true}, )" + segments + "]}";
}

// What a screen's script does through the natives, recorded; its view as the props of the pack screen.
struct Calls final : storm::ui::ScriptCall
{
    const storm::ui::ComponentSpec &spec;
    std::vector<storm::ui::Widget> widgets;
    Json props;
    std::vector<std::string> calls, bound, modals;
    std::optional<Json> predicted;
    bool first = true;
    std::map<std::string, storm::ui::ViewTree> notes; // UiPass / UiTake, by screen
    std::map<std::string, Json> states;               // UiState, by channel
    std::string answer;                               // of the hold the build is for
    std::vector<std::string> pending;                 // the presses waiting for the game (UiPending)
    std::optional<int> offered;                       // the amount the player set on the control, not the game's answer

    explicit Calls(const storm::ui::ComponentSpec &component) : spec(component)
    {
    }
    void Show(const storm::ui::ViewNode &view) override
    {
        props = storm::ui::screens::ScriptProps(view, spec);
    }
    void Predict(const storm::ui::ViewNode &view) override
    {
        predicted = storm::ui::screens::ScriptProps(view, spec);
    }
    void On(const std::string &id, const std::string &verb) override
    {
        bound.push_back(id + " " + verb);
    }
    void Send(const std::string &node, int row, const std::string &verb, const std::string &value,
              const std::string &guard, const std::string &lead) override
    {
        for (const std::string *sent : {&lead, &value})
            if (sent == &value || !lead.empty())
                calls.push_back("send " + node + (row < 0 ? "" : "#" + std::to_string(row)) + " " + verb + " " + *sent +
                                (guard.empty() ? "" : " @" + guard));
    }
    void Hold() override
    {
        calls.push_back("hold");
    }
    std::string Answer() const override
    {
        return answer;
    }
    void Await() override
    {
        calls.push_back("await");
    }
    void Rebuild() override
    {
        calls.push_back("rebuild");
    }
    bool First() const override
    {
        return first;
    }
    void Command(const storm::ui::ScriptCommand &command) override
    {
        calls.push_back(std::visit(
            [](const auto &asked) {
                using Kind = std::decay_t<decltype(asked)>;
                if constexpr (std::is_same_v<Kind, storm::ui::HostCommand>)
                    return "host " + asked.action;
                else if constexpr (std::is_same_v<Kind, storm::ui::QuickCommand>)
                    return "quick " + asked.which;
                else if constexpr (std::is_same_v<Kind, storm::ui::TitleCommand>)
                    return "title " + asked.command;
                else if constexpr (std::is_same_v<Kind, storm::ui::SettingsCommand>)
                    return "settings " + asked.verb;
                else if constexpr (std::is_same_v<Kind, storm::ui::SettingCommand>)
                    return "setting " + asked.key + "=" + std::to_string(asked.value);
                else if constexpr (std::is_same_v<Kind, storm::ui::HudControlCommand>)
                    return "control " + asked.control;
                else if constexpr (std::is_same_v<Kind, storm::ui::HudMapCommand>)
                    return "map " + asked.id;
                else if constexpr (std::is_same_v<Kind, storm::ui::HudMenuCommand>)
                    return "menu " + asked.menu + " " + asked.verb + " " + asked.id;
                else if constexpr (std::is_same_v<Kind, storm::ui::HudCombatCommand>)
                    return "combat " + asked.action + " " + asked.phase;
                else if constexpr (std::is_same_v<Kind, storm::ui::HudContextCommand>)
                    return "context " + asked.name;
                else if constexpr (std::is_same_v<Kind, storm::ui::HudSailsCommand>)
                    return "sails " + std::to_string(asked.position);
                else if constexpr (std::is_same_v<Kind, storm::ui::HudSeaActionCommand>)
                    return "seaAction " + asked.action;
                else
                    return "shortcut " + asked.name;
            },
            command));
    }
    void Pass(const std::string &screen, const storm::ui::ViewTree &note) override
    {
        std::string line = "pass " + screen;
        for (const storm::ui::ViewTree &field : note.children)
            line += " " + field.name + "=" + field.value;
        calls.push_back(line);
        notes[screen] = note;
    }
    std::optional<storm::ui::ViewTree> Take(const std::string &screen) override
    {
        const auto found = notes.find(screen);
        if (found == notes.end())
            return std::nullopt;
        storm::ui::ViewTree note = std::move(found->second);
        notes.erase(found);
        return note;
    }
    std::optional<storm::ui::ViewTree> State(const std::string &channel) const override
    {
        const auto found = states.find(channel);
        if (found == states.end())
            return std::nullopt;
        return storm::ui::screens::StateTree(channel, found->second);
    }
    void Toast(const std::string &text) override
    {
        calls.push_back("toast " + text);
    }
    void Read(const std::string &title, const std::string &text) override
    {
        calls.push_back("read " + title + ": " + text);
    }
    void EditText(const std::string &node, const std::string &title) override
    {
        calls.push_back("edit-text " + node + " " + title);
    }
    void Error(const std::string &text) override
    {
        throw std::runtime_error(text);
    }
    // The production reading (numbers.h), so a case sees the amount the engine sees.
    int Amount(const std::string &text, const std::string &what) const override
    {
        if (const std::optional<int> value = storm::ui::ParseAmount(text))
            return *value;
        throw std::runtime_error("no number in " + what + " ('" + text + "')");
    }
    bool HasAmount(const std::string &text) const override
    {
        return storm::ui::ParseAmount(text).has_value();
    }
    double Number(const std::string &text, const std::string &what) const override
    {
        if (const std::optional<double> value = storm::ui::ParseDecimal(text))
            return *value;
        throw std::runtime_error("no number in " + what + " ('" + text + "')");
    }
    std::string Decimal(const std::string &text) const override
    {
        return storm::ui::Decimal(text, "russian");
    }
    // As the engine's (screens/controls.cpp OneLine, which this check cannot link): line breaks and tabs are spaces.
    std::string OneLine(const std::string &text) const override
    {
        std::string line = text;
        for (char &c : line)
            if (c == '\r' || c == '\n' || c == '\t')
                c = ' ';
        return line;
    }
    std::string Fill(const std::string &text, const std::string &argument) const override
    {
        return text + " " + argument;
    }
    // The deal shows what the game's window holds; its moves and its button raise the events it names.
    storm::ui::DealView Deal(const storm::ui::DealSpec &spec) override
    {
        calls.push_back("deal " + spec.key + " " + std::to_string(spec.low) + ".." + std::to_string(spec.high) +
                        " answer " + std::to_string(spec.answer));
        bound.push_back(spec.offer + " ");
        bound.push_back(spec.commit + " ");
        const int value = offered.value_or(spec.answer);
        storm::ui::DealView view{.value = value, .change = value - spec.origin};
        if (offered && view.change != 0) // the button a set amount has (screens::AmountDraft::Buttons)
        {
            view.button.name = "button";
            view.button.children = {
                {"label",
                 "<" + (view.change > 0 ? spec.more : spec.less) + "> " + std::to_string(std::abs(view.change)),
                 {}},
                {"disabled", "0", {}},
                {"reason", "", {}},
                {"busy", "0", {}}};
        }
        return view;
    }
    void Back(const std::string &node) override
    {
        calls.push_back("back " + node);
    }
    void Modal(const std::string &id, const std::string &cancel) override
    {
        modals.push_back(id + " " + cancel);
    }
    void BackTo(const std::string &id) override
    {
        modals.push_back("back " + id);
    }
    bool Pending(const std::string &id) const override
    {
        return std::ranges::find(pending, id) != pending.end();
    }
    bool Offers(const std::string &node, const std::string &verb) const override
    {
        for (const auto &widget : widgets)
            if (storm::ui::SameNode(widget.node, node))
                return widget.Offers(verb);
        FAIL("Offers of a node the screen does not have: " << node);
        return false;
    }
    std::string Text(const std::string &key) const override
    {
        return "<" + key + ">";
    }
    // What the runtime gives the screen of the window: the nodes its binding names, with the types it expects. A
    // screen that names none (the generic layout, a probe) is given the whole window.
    std::vector<const storm::ui::Widget *> Admitted(const storm::ui::ScriptScreen &screen,
                                                    std::string *missing = nullptr) const
    {
        storm::ui::InterfaceModel window;
        window.widgets = widgets;
        std::vector<storm::ui::screens::NodeRule> rules;
        for (const auto &node : screen.nodes)
            rules.push_back({node.node.c_str(), node.type.c_str(), node.required});
        std::vector<const storm::ui::Widget *> out;
        const storm::ui::screens::Admission admitted = storm::ui::screens::Admit(window, rules);
        if (missing)
            *missing = admitted.missing;
        for (const storm::ui::Widget *known : admitted.known)
            out.push_back(&widgets[known - window.widgets.data()]);
        if (rules.empty())
            for (const auto &widget : widgets)
                out.push_back(&widget);
        return out;
    }
    bool Binds(const std::string &id, const std::string &verb) const
    {
        return std::ranges::find(bound, id + " " + verb) != bound.end() ||
               std::ranges::find(bound, id + " ") != bound.end();
    }
};

std::unique_ptr<storm::ui::ComponentSpec> PackScreen(const char *folder)
{
    const Json pack = Json::parse(ReadText(Environment("STORM_UI_PACK") + "/components.json"));
    for (const Json &entry : pack.at("components"))
        if (entry.at("tag") == std::string("s-") + folder)
            return storm::ui::ParseComponentSpec(entry);
    throw std::runtime_error(std::string("the pack has no s-") + folder);
}

// The capabilities of the screens the pack's list declares for the fixture game's set (legacy) and the common one, in
// its order: on the fixture game every one attaches (another game's set lists the screens of windows only it has).
std::vector<std::string> PackCapabilities()
{
    std::vector<std::string> capabilities;
    const Json list = Json::parse(PackList());
    for (const Json &segment : list.at("segments"))
        for (const Json &screen : segment.value("set", std::string("legacy")) != "legacy"
                                      ? Json::array()
                                      : segment.value("screens", Json::array()))
            capabilities.push_back(screen.at("capability"));
    return capabilities;
}

const storm::ui::ScriptScreen &Screen(const Vm &vm, const std::string &capability)
{
    for (const auto &screen : vm.screens)
        if (screen.capability == capability)
            return screen;
    FAIL("no script screen " << capability);
    return vm.screens.front();
}

storm::ui_scripts::VmPort *insidePort = nullptr;
const storm::ui::ScriptScreen *insideScreen = nullptr;
storm::ui::ScriptCall *insideCall = nullptr;

// TestBuildInside(): a screen's build asked for from inside a running script; 1 when it is refused.
uint32_t TestBuildInside(VS_STACK *stack)
{
    int refused = 0;
    try
    {
        insidePort->Build(*insideScreen, {}, *insideCall);
    }
    catch (const std::logic_error &)
    {
        refused = 1;
    }
    static_cast<VDATA *>(stack->Push())->Set(static_cast<int32_t>(refused));
    return IFUNCRESULT_OK;
}
} // namespace

class UiScriptsTest : public SCRIPT_LIBRIARY
{
  public:
    bool Init() override
    {
        IFUNCINFO info;
        info.pFuncName = "TestBuildInside";
        info.pReturnValueName = "int";
        info.nArguments = 0;
        info.pFuncAddress = TestBuildInside;
        core.SetScriptFunction(&info);
        info.pFuncName = "TestAnswer";
        info.pFuncAddress = [](VS_STACK *stack) -> uint32_t {
            static_cast<VDATA *>(stack->Push())->Set(int32_t{42});
            return IFUNCRESULT_OK;
        };
        core.SetScriptFunction(&info);
        return true;
    }
};
CREATE_SCRIPTLIBRIARY(UiScriptsTest)

TEST_CASE("the pack's segments are attached after Main, each on its own")
{
    Log log;
    Vm vm;
    vm.Start();
    CHECK(vm.Loaded("interface/touch/core/core.c"));
    CHECK(vm.Loaded("interface/touch/lineages/legacy/rest.c"));
    CHECK(vm.Loaded("interface/touch/screens/rest.c"));
    const auto &rest = Screen(vm, "rest");
    CHECK(rest.interface == "tavernwait"); // from the adapter's binding
    CHECK(rest.component == "s-rest");
    CHECK(rest.nodes.size() == 12);
    // The game's adapters need the game's scripts, which this program does not have: left out, loudly, the rest kept.
    CHECK_FALSE(vm.Loaded("interface/android_ui_bootstrap.c"));
    CHECK(log.Has("UI script interface/android_ui_bootstrap.c is off: does not compile"));
    std::string offered;
    for (const std::string &capability : PackCapabilities())
        offered += (offered.empty() ? "" : ", ") + capability;
    CHECK(log.Has("capabilities offered: " + offered + "; missing: none"));
}

TEST_CASE("a segment that fails is left out with its screens; the core stops the start")
{
    SECTION("does not compile")
    {
        Log log;
        Vm vm(List(R"({"file": "interface/test/broken.c", "screens": [{"capability": "broken", "interface": "x",
                       "component": "s-x", "nodes": []}]}, {"file": "interface/test/plain.c"})"));
        vm.Start();
        CHECK_FALSE(vm.Loaded("interface/test/broken.c"));
        CHECK(vm.Loaded("interface/test/plain.c"));
        CHECK(vm.screens.empty());
        CHECK(log.Has("UI script interface/test/broken.c is off: does not compile (see the compile log); its screens "
                      "(broken)"));
        CHECK(log.Has("missing: broken"));
    }
    SECTION("needs what the game does not offer: not even compiled")
    {
        Log log;
        Vm vm(List(R"({"file": "interface/test/plain.c", "requires": ["fn:GameFunction/3", "fn:Missing/0",
                       "var:Missing", "ev:Missing", "interface:missing", "file:PROGRAM/missing.c",
                       "node:tavernwait#NO_NODE", "node:missing#OK_BTN"]})"));
        vm.Start();
        CHECK_FALSE(vm.Loaded("interface/test/plain.c"));
        CHECK(log.Has("fn:GameFunction/3: GameFunction takes 2 arguments, not 3; fn:Missing/0: Missing is not a "
                      "function of the game; var:Missing: Missing is not a global of the game; ev:Missing: Missing "
                      "has no handler in the game; interface:missing: missing is not an interface of the game; "
                      "file:PROGRAM/missing.c: PROGRAM/missing.c is not in the game; node:tavernwait#NO_NODE: "
                      "RESOURCE\\INI\\INTERFACES\\TavernWait.ini has no node NO_NODE; node:missing#OK_BTN: missing is "
                      "not an interface of the game"));
    }
    SECTION("needs what the game offers")
    {
        Vm vm(List(R"({"file": "interface/test/plain.c", "requires": ["fn:gamefunction/2", "var:GameValue",
                       "ev:GameTick", "interface:TavernWait", "file:PROGRAM/seadogs.c", "node:TavernWait#HOURS_SLIDE"]})"));
        vm.Start();
        CHECK(vm.Loaded("interface/test/plain.c"));
    }
    SECTION("the core")
    {
        Vm vm(R"({"segments": [{"file": "interface/test/broken.c", "core": true}]})");
        REQUIRE(vm.compiler.CreateProgram("seadogs.c"));
        CHECK_THROWS_WITH(vm.compiler.Run(), Catch::Contains("interface/test/broken.c does not compile"));
    }
    // A segment scripts.json names that the installed app lacks: a broken build or installation.
    SECTION("its file is gone: said so, not called a compile error")
    {
        Log log;
        Vm vm(List(R"({"file": "interface/test/gone.c"}, {"file": "interface/test/plain.c"})"));
        vm.Start();
        CHECK(vm.Loaded("interface/test/plain.c"));
        CHECK(log.Has("UI script interface/test/gone.c is off: is missing from the installed app"));
    }
    SECTION("the core's file is gone")
    {
        Vm vm(R"({"segments": [{"file": "interface/test/gone.c", "core": true}]})");
        REQUIRE(vm.compiler.CreateProgram("seadogs.c"));
        CHECK_THROWS_WITH(
            vm.compiler.Run(),
            Catch::Contains("interface/test/gone.c is missing from the installed application. Reinstall"));
    }
}

TEST_CASE("a segment listed with one of the game's comes and goes with it")
{
    Log log;
    Vm vm(List(R"({"file": "interface/test/with_window.c", "with": "interface/test/window.c",
                   "requires": ["var:WindowOpen"]})"));
    vm.Start();
    CHECK_FALSE(vm.Loaded("interface/test/with_window.c"));
    for (int opened = 0; opened < 2; ++opened)
    {
        REQUIRE(vm.compiler.LoadGameSegment("Interface\\test\\window.c")); // as the game's scripts write a file
        REQUIRE(vm.Loaded("interface/test/with_window.c"));
        std::string value;
        REQUIRE(vm.compiler.RunScriptFunction("SeeWindow", value));
        CHECK(vm.Integer("SeenWindow") == 45); // with the native's answer: declared anew with every load
        vm.compiler.UnloadSegment("Interface\\test\\window.c");
        CHECK_FALSE(vm.Loaded("interface/test/with_window.c"));
    }
    REQUIRE(vm.compiler.LoadGameSegment("interface/test/refer.c")); // another one brings nothing
    CHECK_FALSE(vm.Loaded("interface/test/with_window.c"));
    CHECK_FALSE(log.Has("is off"));
}

TEST_CASE("a segment's function answers the game's calls of one of its own while it is attached")
{
    Log log;
    const auto named = [](Vm &vm) {
        std::string value;
        REQUIRE(vm.compiler.RunScriptFunction("NameKeys", value));
        return std::string(static_cast<VDATA *>(core.GetScriptVariable("KeysNamed"))->GetString());
    };
    const auto listed = [](const std::string &stands_in) {
        return List(R"({"file": "interface/test/stand_in.c", "standsIn": )" + stands_in + "}");
    };
    SECTION("its own calls of the function still reach the game's; gone, so do the game's")
    {
        Vm vm(listed(R"({"KeyName": "TestButtonName"})"));
        vm.Start();
        REQUIRE(vm.Loaded("interface/test/stand_in.c"));
        CHECK(named(vm) == "the button sea; no button, key jump land");
        vm.compiler.Detach("interface/test/stand_in.c");
        CHECK(named(vm) == "key fire sea; key jump land");
    }
    SECTION("one declared otherwise turns the segment off")
    {
        Vm vm(listed(R"({"NameOfKey": "TestButtonName"})"));
        vm.Start();
        CHECK_FALSE(vm.Loaded("interface/test/stand_in.c"));
        CHECK(log.Has("stand_in.c is off: TestButtonName is not declared as NameOfKey is"));
        CHECK(named(vm) == "key fire sea; key jump land");
    }
}

// Caribbean Legend's lessons name the buttons of the screen, not the keys bound to them.
TEST_CASE("the texts of the game's controls hold the signs of the screen's buttons")
{
    const Json signs = Json::parse(ReadText(Environment("STORM_MOBILE_UI") + "/design/signs.json"));
    const auto icons = signs.at("icons").get<std::vector<std::string>>();
    storm::ui_scripts::SetSigns(signs.at("first").get<uint32_t>(), icons);
    const auto sign = [&](const std::string &icon) {
        const size_t at = std::ranges::find(icons, icon) - icons.begin();
        REQUIRE(at < icons.size());
        char text[5]{};
        utf8::CodepointToUtf8(text, signs.at("first").get<uint32_t>() + static_cast<uint32_t>(at));
        return std::string(text);
    };
    Log log;
    Vm vm(PackList(), "game-cl");
    vm.Start();
    struct Asked
    {
        std::string key, image;
        bool hold;
    };
    const auto ask = [&](const std::string &control) {
        const auto global = [](const char *name) { return static_cast<VDATA *>(core.GetScriptVariable(name)); };
        global("AskedControl")->Set(control);
        std::string value;
        REQUIRE(vm.compiler.RunScriptFunction("AskKey", value));
        return Asked{global("AskedKey")->GetString(), global("AskedImage")->GetString(), vm.Integer("AskedHold") != 0};
    };
    const Asked parry = ask("ChrParry");
    CHECK(parry.key == sign("parry"));
    CHECK(parry.image == sign("parry"));
    CHECK_FALSE(parry.hold);
    CHECK(ask("QuestBook").key == sign("hero") + " " + sign("journal"));
    const Asked zoom = ask("WMapForward"); // no button: two fingers do it
    CHECK(zoom.key == "«WMapForward (ControlsNames.txt)»");
    CHECK(zoom.hold);
    // Every control the script knows has its sign, and every sign its control.
    const std::string script =
        ReadText(Environment("STORM_MOBILE_UI") + "/PROGRAM/interface/touch/lineages/cl/button_signs.c");
    std::string shown;
    for (size_t at = script.find("case \""); at != std::string::npos; at = script.find("case \"", at + 1))
    {
        const size_t name = at + 6;
        const std::string control = script.substr(name, script.find('"', name) - name);
        INFO(control);
        const std::string key = ask(control).key;
        CHECK(!key.empty());
        CHECK(key.find("«") == std::string::npos);
        shown += key;
    }
    for (const std::string &icon : icons)
    {
        INFO(icon);
        CHECK(shown.find(sign(icon)) != std::string::npos);
    }
    CHECK_FALSE(log.Has("the texts have no sign"));
}

// Caribbean Legend's lesson has a key for off and one for slower; the screen has one button, which goes round.
TEST_CASE("the lesson of the time acceleration is passed with one button")
{
    Log log;
    Vm vm(PackList(), "game-cl");
    vm.Start();
    const auto run = [&](const char *function) {
        std::string value;
        REQUIRE(vm.compiler.RunScriptFunction(function, value));
        return value;
    };
    const auto says = [&] {
        run("ReadLesson");
        return std::string(static_cast<VDATA *>(core.GetScriptVariable("LessonSays"))->GetString());
    };
    const auto off = [&] { return std::stoi(run("TouchAdpTimeLesson_SwitchOff")) != 0; };
    CHECK_FALSE(off()); // no lesson yet
    CHECK(says() == "first, last");
    run("LessonStep3"); // "press it again to switch off"
    CHECK(off());
    CHECK(says() == "first, last");
    run("LessonStep4"); // "press it for up to x6": round as ever
    CHECK_FALSE(off());
    run("LessonStep5"); // "press A for slower, or B"
    CHECK(off());
    CHECK(says() == "first, Tutorial_5");
}

// The compiled-script cache is the engine's own: one it cannot write or read whole is never an error of the scripts.
TEST_CASE("the touch scripts attach with a script cache that refuses writes or holds a cut entry")
{
    const fs::path cache = fs::temp_directory_path() / "ui-scripts-cache";
    fs::remove_all(cache);
    const auto lines = [](const Log &log, std::string_view text) {
        const auto all = log.sink->last_formatted();
        return std::count_if(all.begin(), all.end(),
                             [&](const std::string &line) { return line.find(text) != std::string::npos; });
    };
    SECTION("the storage refuses writes: compiled without the cache, said once with the system's reason")
    {
        Log log;
        Vm vm;
        vm.compiler.UseScriptCache(cache);
        rlimit before{};
        REQUIRE(getrlimit(RLIMIT_FSIZE, &before) == 0);
        std::signal(SIGXFSZ, SIG_IGN);
        const rlimit small{64, before.rlim_max}; // the cache's key file fits, no compiled segment does
        REQUIRE(setrlimit(RLIMIT_FSIZE, &small) == 0);
        vm.Start();
        REQUIRE(setrlimit(RLIMIT_FSIZE, &before) == 0);
        CHECK(vm.Loaded("interface/touch/core/core.c"));
        CHECK(Screen(vm, "rest").component == "s-rest");
        CHECK(lines(log, "Script cache: cannot write") == 1);
        CHECK(log.Has(std::generic_category().message(EFBIG)));
    }
    SECTION("an entry cut short is compiled again")
    {
        {
            Vm vm;
            vm.compiler.UseScriptCache(cache);
            vm.Start();
        }
        const fs::path entry = cache / "interface" / "touch" / "core" / "core.b";
        REQUIRE(fs::file_size(entry) > 64);
        fs::resize_file(entry, fs::file_size(entry) / 2);
        Log log;
        Vm vm;
        vm.compiler.UseScriptCache(cache);
        vm.Start();
        CHECK(vm.Loaded("interface/touch/core/core.c"));
        CHECK(Screen(vm, "rest").component == "s-rest");
        CHECK(log.Has("core.b' is damaged; recompiling"));
    }
    fs::remove_all(cache);
}

// Two adapter sets over the common one; the fixture game is of the legacy profile.
std::string Sets(const std::string &legacy, const std::string &provider)
{
    return R"({"sets": {"base": {}, )" + legacy + R"("other": {"base": "base"}}, "segments": [
                  {"file": "interface/touch/core/core.c", "core": true},
                  {"file": "interface/test/provider_one.c", "provides": ["adapter:test"],
                   "binds": [{"capability": "test", "interface": "tavernwait", "nodes": [["OK_BTN", "button", true]]}]},
                  )" +
           provider + R"(,
                  {"file": "interface/test/user.c", "uses": ["adapter:test"],
                   "screens": [{"capability": "test", "component": "s-rest"}]}]})";
}

TEST_CASE("the running game's adapter set decides the adapters once; its segment replaces the common one")
{
    const auto provider = [](const std::string &set) {
        return R"({"file": "interface/test/provider_two.c", "set": ")" + set + R"(",
            "replaces": "interface/test/provider_one.c", "provides": ["adapter:test"],
            "binds": [{"capability": "test", "interface": "tavernwait", "nodes": [["OK_BTN", "button", true]]}]})";
    };
    std::string value;
    {
        // Another game's set: the common adapter.
        Log log;
        Vm vm(Sets(R"("legacy": {"base": "base"}, )", provider("other")));
        vm.Start();
        CHECK(vm.Loaded("interface/test/provider_one.c"));
        CHECK_FALSE(vm.Loaded("interface/test/provider_two.c"));
        REQUIRE(vm.compiler.RunScriptFunction("TestUser", value));
        CHECK(value == "1");
        CHECK(log.Has("UI scripts: adapter set legacy (0 segments of its own replace the common ones)"));
    }
    {
        // The running game's set: its segment instead of the one it replaces, with its binding.
        Log log;
        Vm vm(Sets(R"("legacy": {"base": "base"}, )", provider("legacy")));
        vm.Start();
        CHECK_FALSE(vm.Loaded("interface/test/provider_one.c"));
        CHECK(vm.Loaded("interface/test/provider_two.c"));
        REQUIRE(vm.compiler.RunScriptFunction("TestUser", value));
        CHECK(value == "2");
        REQUIRE(vm.screens.size() == 1);
        CHECK(vm.screens[0].interface == "tavernwait");
        CHECK(log.Has("UI scripts: adapter set legacy (1 segments of its own replace the common ones)"));
    }
    {
        // A game without a set of its own: the common set, said.
        Log log;
        Vm vm(Sets("", provider("other")));
        vm.Start();
        CHECK(vm.Loaded("interface/test/provider_one.c"));
        CHECK(log.Has("UI scripts: no adapter set for legacy: the common set is used"));
    }
}

TEST_CASE("requirements check a window and choose nothing: a segment that fails them is off with its screens")
{
    Log log;
    Vm vm(List(R"({"file": "interface/test/provider_one.c", "requires": ["fn:Missing/0"], "provides": ["adapter:test"],
                   "binds": [{"capability": "test", "interface": "tavernwait", "nodes": [["OK_BTN", "button"]]}]},
                  {"file": "interface/test/user.c", "uses": ["adapter:test"],
                   "screens": [{"capability": "test", "component": "s-rest"}]},
                  {"file": "interface/test/inside.c", "provides": ["adapter:inside"], "requires": ["fn:Missing/0"],
                   "binds": [{"capability": "unbound", "interface": "tavernwait", "nodes": [["OK_BTN", "button"]]}]},
                  {"file": "interface/test/refer.c", "screens": [{"capability": "unbound", "component": "s-rest"}]})"));
    vm.Start();
    CHECK_FALSE(vm.Loaded("interface/test/provider_one.c"));
    CHECK_FALSE(vm.Loaded("interface/test/user.c"));
    CHECK(
        log.Has("UI script interface/test/provider_one.c is off: fn:Missing/0: Missing is not a function of the game"));
    CHECK(log.Has("UI script interface/test/user.c is off: adapter:test: no attached script provides it"));
    CHECK(log.Has("UI script interface/test/refer.c: screen unbound has no binding from an attached adapter"));
    CHECK(log.Has("capabilities offered: none; missing: test, unbound"));
}

TEST_CASE("a binding of a game's set binds only there; a screen the running set binds nowhere is not offered, unsaid")
{
    const auto list = [](const std::string &set) {
        return R"({"sets": {"base": {}, "legacy": {"base": "base"}, "other": {"base": "base"}}, "segments": [
                     {"file": "interface/touch/core/core.c", "core": true},
                     {"file": "interface/test/provider_two.c", "provides": ["adapter:test"], "binds": [
                         {"capability": "test", "interface": "tavernwait", "nodes": [["OK_BTN", "button", true]]},
                         {"capability": "own", "set": ")" +
               set + R"(", "interface": "tavernwait", "nodes": [["OK_BTN", "button", true]]}]},
                     {"file": "interface/test/user.c", "uses": ["adapter:test"], "screens": [
                         {"capability": "test", "component": "s-rest"}, {"capability": "own", "component": "s-rest"}]}]})";
    };
    {
        // Another game's window: the fixture game (legacy) is not offered its screen, and nothing is said of it.
        Log log;
        Vm vm(list("other"));
        vm.Start();
        REQUIRE(vm.screens.size() == 1);
        CHECK(vm.screens[0].capability == "test");
        CHECK_FALSE(log.Has("screen own"));
        CHECK(log.Has("capabilities offered: test; missing: none"));
    }
    {
        Log log;
        Vm vm(list("legacy"));
        vm.Start();
        REQUIRE(vm.screens.size() == 2);
        CHECK(vm.screens[1].capability == "own");
        CHECK(vm.screens[1].interface == "tavernwait");
    }
}

TEST_CASE("a binding the game cannot give is off alone; bindings share named node sets")
{
    Log log;
    Vm vm(R"({"nodeSets": {"ok": [["OK_BTN", "button", true]]}, "segments": [
                 {"file": "interface/touch/core/core.c", "core": true},
                 {"file": "interface/test/provider_two.c", "provides": ["adapter:test"], "binds": [
                     {"capability": "test", "interface": "tavernwait", "nodes": ["@ok", ["INFO_TEXT", "text"]],
                      "data": {"column": 3}},
                     {"capability": "gone", "interface": "missing", "nodes": ["@ok"]},
                     {"capability": "bare", "interface": "tavernwait", "nodes": [["NO_NODE", "button", true]]}]},
                 {"file": "interface/test/user.c", "uses": ["adapter:test"], "screens": [
                     {"capability": "test", "component": "s-rest"}, {"capability": "gone", "component": "s-rest"},
                     {"capability": "bare", "component": "s-rest"}]}]})");
    vm.Start();
    CHECK(vm.Loaded("interface/test/provider_two.c"));
    REQUIRE(vm.screens.size() == 1);
    CHECK(vm.screens[0].capability == "test");
    CHECK(vm.screens[0].nodes.size() == 2);
    REQUIRE(vm.screens[0].data.children.size() == 1);
    CHECK(vm.screens[0].data.children[0].value == "3");
    CHECK(log.Has("binding gone is off: missing is not an interface of the game"));
    CHECK(log.Has("binding bare is off: RESOURCE\\INI\\INTERFACES\\TavernWait.ini has no node NO_NODE"));
    CHECK(log.Has("capabilities offered: test; missing: gone, bare"));
}

TEST_CASE("a segment's optional contracts are told to its bindings; it attaches without them")
{
    Log log;
    Vm vm(R"({"segments": [
                 {"file": "interface/touch/core/core.c", "core": true},
                 {"file": "interface/test/provider_one.c", "requires": ["fn:Missing/0"], "provides": ["adapter:gone"]},
                 {"file": "interface/test/inside.c", "provides": ["adapter:here"]},
                 {"file": "interface/test/provider_two.c", "provides": ["adapter:test"],
                  "optional": ["adapter:here", "adapter:gone"],
                  "binds": [{"capability": "test", "interface": "tavernwait", "nodes": [["OK_BTN", "button", true]]}]},
                 {"file": "interface/test/user.c", "uses": ["adapter:test"],
                  "screens": [{"capability": "test", "component": "s-rest"}]}]})");
    vm.Start();
    CHECK(vm.Loaded("interface/test/provider_two.c"));
    REQUIRE(vm.screens.size() == 1);
    REQUIRE(vm.screens[0].data.children.size() == 1);
    const storm::ui::ViewTree &optional = vm.screens[0].data.children[0];
    CHECK(optional.name == "optional");
    REQUIRE(optional.children.size() == 2);
    CHECK((optional.children[0].name == "here" && optional.children[0].value == "1"));
    CHECK((optional.children[1].name == "gone" && optional.children[1].value == "0"));
    CHECK(log.Has("UI script interface/test/provider_two.c: adapter:gone is not provided"));
}

TEST_CASE("the segment list is checked when it is read")
{
    using storm::ui_scripts::ParseSegments;
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "requires": ["fn:Name"]}]})"),
                      Catch::Contains("is not fn:<name>/<arguments>"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "requires": ["fn:Name/x"]}]})"),
                      Catch::Contains("is not fn:<name>/<arguments>"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "requires": ["global:Name"]}]})"),
                      Catch::Contains("has an unknown kind"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "requires": ["node:a"]}]})"),
                      Catch::Contains("is not node:<interface>#<node>"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "core": true, "requires": ["var:A"]}]})"),
                      Catch::Contains("a core segment cannot have requirements"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "core": true, "provides": ["adapter:a"]}]})"),
                      Catch::Contains("a core segment cannot have requirements, contracts or a set"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "with": "g.c", "core": true}]})"),
                      Catch::Contains("a segment that comes with one of the game's cannot be core"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "uses": ["rest"]}]})"),
                      Catch::Contains("uses 'rest' is not adapter:<family>"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "provides": ["adapter:a"]},
                                                     {"file": "b.c", "provides": ["adapter:a"]}]})"),
                      Catch::Contains("adapter:a is provided by both a.c and b.c"));
    CHECK_THROWS_WITH(ParseSegments(R"({"sets": {"base": {}, "g": {"base": "base"}}, "segments": [
                                         {"file": "a.c", "provides": ["adapter:a"]},
                                         {"file": "b.c", "set": "g", "provides": ["adapter:a"]}]})"),
                      Catch::Contains("set g: adapter:a is provided by both a.c and b.c"));
    CHECK_THROWS_WITH(ParseSegments(R"({"sets": {"base": {}}, "segments": [{"file": "a.c", "set": "g"}]})"),
                      Catch::Contains("set g is not a game's set"));
    CHECK_THROWS_WITH(ParseSegments(R"({"sets": {"base": {}, "g": {"base": "base"}}, "segments": [
                                         {"file": "b.c", "set": "g", "replaces": "a.c"}, {"file": "a.c"}]})"),
                      Catch::Contains("replaces a.c, which is no segment of its set's bases listed before it"));
    CHECK_THROWS_WITH(ParseSegments(R"({"sets": {"g": {"base": "h"}, "h": {"base": "g"}}, "segments": []})"),
                      Catch::Contains("its bases run in a circle"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "screens": [{"capability": "c",
                      "component": "s-c", "interface": "i"}]}]})"),
                      Catch::Contains("interface and nodes come together"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "binds": [{"capability": "c", "interface": "i",
                      "nodes": ["@none"]}]}]})"),
                      Catch::Contains("no node set @none"));
    CHECK_THROWS_WITH(ParseSegments(R"({"sets": {"base": {}}, "segments": [{"file": "a.c", "binds": [
                                         {"capability": "c", "set": "base", "interface": "i", "nodes": []}]}]})"),
                      Catch::Contains("binding c: set base is not a game's set"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "screens": [{"capability": "c",
                      "component": "s-c"}]}]})"),
                      Catch::Contains("scripts.json segment a.c screen c: no segment binds it"));
    CHECK_THROWS_WITH(ParseSegments(R"({"segments": [{"file": "a.c", "screens": [{"capability": "c"}]}]})"),
                      Catch::Contains("scripts.json segment a.c"));
    CHECK(ParseSegments(PackList()).segments.size() == Json::parse(PackList()).at("segments").size());
}

TEST_CASE("the probe reads what the program offers")
{
    Vm vm;
    vm.Start();
    const auto started = std::chrono::steady_clock::now();
    const auto surface = storm::ui_scripts::Probe(vm.compiler, [](const std::string &) { return false; });
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    CHECK(surface.functions.at("gamefunction") == 2);
    CHECK(surface.functions.contains("uishow")); // a native the interface's core declares
    CHECK(surface.globals.contains("gamevalue"));
    CHECK(surface.globals.contains("uiscreens"));
    CHECK(surface.events.contains("gametick"));
    CHECK(surface.interfaces.at("tavernwait") == "RESOURCE\\INI\\INTERFACES\\TavernWait.ini");
    CHECK(surface.interfaces.contains("store"));
    WARN("probe of the test program: " << ms << " ms");
}

TEST_CASE("the globals of attached segments never enter a save")
{
    Log log;
    std::vector<char> raw;
    {
        Vm vm;
        vm.Start();
        REQUIRE(vm.compiler.BC_LoadSegment("interface/test/refer.c")); // a game segment, loaded after the attach
        std::string value;
        REQUIRE(vm.compiler.RunScriptFunction("ReferUi", value));
        raw = vm.compiler.SerializeState();
    }
    // A game global that refers to an attached one is saved empty: the attached one is not in the save.
    CHECK(log.Has("Ghost reference: 'ReferToUi'"));
    storm::save::LoadedState state;
    state.raw = raw;
    std::string error;
    REQUIRE(storm::save::parseState(raw.data(), raw.size(), state.ours, error));
    std::vector<std::string> names;
    for (const auto &variable : state.ours.variables)
        names.push_back(variable.name);
    CHECK(std::ranges::find(names, "GameValue") != names.end());
    CHECK(std::ranges::find(names, "UiScreens") == names.end());
    CHECK(std::ranges::find(names, "TouchRest") == names.end());

    Vm loaded;
    REQUIRE(loaded.compiler.LoadState(state));
    CHECK(loaded.Integer("GameValue") == 7);
    CHECK(loaded.Loaded("interface/touch/screens/rest.c")); // attached again after OnLoad
    CHECK(loaded.screens.size() == PackCapabilities().size());
    CHECK_FALSE(log.Has("'UiScreens' is not declared"));
    CHECK_FALSE(log.Has("'TouchRest' is not declared"));
}

TEST_CASE("a program replaced releases the attached screens and attaches them again")
{
    Vm vm;
    vm.Start();
    storm::save::LoadedState state;
    state.raw = vm.compiler.SerializeState();
    std::string error;
    REQUIRE(storm::save::parseState(state.raw.data(), state.raw.size(), state.ours, error));
    REQUIRE(vm.compiler.LoadState(state));
    CHECK(vm.released >= 1);
    CHECK(vm.screens.size() == PackCapabilities().size());
    CHECK(vm.attacher.Running() == &vm.compiler);
}

TEST_CASE("the rest screen's script gives the pack screen the props and actions of the recorded models")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("rest");
    const auto &screen = Screen(vm, "rest");
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/rest.json"));
    const auto before = GameState(vm);
    const int hours = vm.Integer("iHourWait");
    for (const Json &recorded : fixture.at("cases"))
    {
        INFO(recorded.at("name").get<std::string>());
        storm::ui::InterfaceModel model;
        REQUIRE(storm::ui::ParseInterfaceModel(recorded.at("model").dump(), model));
        SetGame(recorded);
        Calls calls(*spec);
        calls.widgets = model.widgets;
        port.Build(screen, calls.Admitted(screen), calls);
        CHECK(calls.props == recorded.at("props"));
        CHECK(calls.modals == std::vector<std::string>{"rest rest-close"});
        for (const Json &event : recorded.at("events"))
        {
            REQUIRE(calls.Binds(event[0], event[1]));
            calls.predicted.reset();
            const size_t made = calls.calls.size();
            port.Event(screen, event[0], event[1], event[2], calls);
            if (event[1] != "select")
                continue;
            // The span drawn at the tap is what the screen builds once the game has made its hours of the slider's
            // new position (or of the one it kept).
            REQUIRE(calls.predicted);
            Calls answered(*spec);
            answered.widgets = model.widgets;
            if (calls.calls.size() > made)
            {
                const std::string sent = calls.calls[calls.calls.size() - 2];
                for (auto &widget : answered.widgets)
                    if (widget.node == "HOURS_SLIDE")
                        widget.value = sent.substr(sent.rfind(' ') + 1);
            }
            if (calls.calls.size() > made)
            {
                // the frame the move was applied in: the game makes its hours of it in its next one
                answered.answer = "applied";
                port.Build(screen, answered.Admitted(screen), answered);
                CHECK(answered.calls == std::vector<std::string>{"await"});
                answered.calls.clear();
            }
            static_cast<VDATA *>(core.GetScriptVariable("iHourWait"))
                ->Set(static_cast<int32_t>(std::stoi(event[2].get<std::string>())));
            port.Build(screen, answered.Admitted(screen), answered);
            CHECK(answered.calls.empty());
            CHECK(answered.props == *calls.predicted);
            SetGame(recorded);
            port.Build(screen, calls.Admitted(screen), calls);
        }
        CHECK(calls.calls == recorded.at("calls").get<std::vector<std::string>>());
    }
    static_cast<VDATA *>(core.GetScriptVariable("iHourWait"))->Set(static_cast<int32_t>(hours));
    // The screen's scripts change nothing of the game's program: its globals save as they did.
    CHECK(GameState(vm) == before);
}

// A script screen on its recorded models (cases/<file>.json; a case of a screen of several capabilities names its own,
// else it is `capability`, and its modals are checked where it lists them): the props its view gives, the modals and
// back key it binds and what its events send, or the error its build gives ("fails").
void CheckCases(const char *folder, const std::string &file, const std::string &capability = "")
{
    // "fixture": the fixture game the file's models are of (default `game`).
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/" + file + ".json"));
    Vm vm(PackList(), fixture.value("fixture", std::string("game")));
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    for (const Json &recorded : fixture.at("cases"))
    {
        INFO(recorded.at("name").get<std::string>());
        storm::ui::InterfaceModel model;
        // "like": the model of that case of the file, with no row of the node "unmark" current.
        const Json &source =
            recorded.contains("like") ? fixture.at("cases").at(recorded.at("like").get<size_t>()) : recorded;
        // "with": widgets the game's window shows besides (a window of its own opened over it), in place of the model's
        // of the same node.
        Json window = source.at("model");
        const Json shown = recorded.value("with", Json::array());
        Json &widgets = window.at("widgets");
        std::erase_if(widgets.get_ref<Json::array_t &>(), [&](const Json &widget) {
            return std::ranges::any_of(shown, [&](const Json &added) { return added.at("node") == widget.at("node"); });
        });
        for (const Json &added : shown)
            widgets.push_back(added);
        REQUIRE(storm::ui::ParseInterfaceModel(window.dump(), model));
        if (recorded.contains("unmark"))
            for (auto &widget : model.widgets)
                if (widget.node == recorded.at("unmark").get<std::string>())
                    widget.value = "0";
        // "without": [[node, row id]...]: those rows of the model gone (a row the game's window always writes).
        for (const Json &gone : recorded.value("without", Json::array()))
            std::erase_if(model.widgets, [&](const storm::ui::Widget &w) {
                return w.node == gone.at(0).get<std::string>() && w.row_id == gone.at(1).get<std::string>();
            });
        // A screen of several pack screens names the case's own ("folder").
        const auto spec = PackScreen(recorded.value("folder", std::string(folder)).c_str());
        Calls calls(*spec);
        calls.widgets = model.widgets;
        // The notes waiting for the screen (UiTake): {screen: {field: value}}; the states of channels (UiState).
        const Json notes = recorded.value("notes", Json::object()), states = recorded.value("states", Json::object());
        for (const auto &[screen, fields] : notes.items())
        {
            storm::ui::ViewTree &note = calls.notes[screen];
            for (const auto &[name, value] : fields.items())
                note.children.push_back({name, value.is_string() ? value.get<std::string>() : value.dump(), {}});
        }
        for (const auto &[channel, state] : states.items())
            calls.states[channel] = state;
        // "pending": the presses still waiting for the game's answer (a busy button takes no second tap).
        calls.pending = recorded.value("pending", std::vector<std::string>{});
        // "offered": the amount set on the quantity control.
        if (recorded.contains("offered"))
            calls.offered = recorded.at("offered").get<int>();
        SetGame(recorded);
        const auto &screen = Screen(vm, recorded.value("capability", capability));
        // "fails": the build refuses the model with this error (a state the game's window never has).
        if (recorded.contains("fails"))
        {
            CHECK_THROWS_WITH(port.Build(screen, calls.Admitted(screen), calls),
                              Catch::Contains(recorded.at("fails").get<std::string>()));
            continue;
        }
        // The runtime draws no window that lacks a node its binding requires.
        std::string missing;
        const auto admitted = calls.Admitted(screen, &missing);
        CHECK(missing.empty());
        port.Build(screen, admitted, calls);
        // "stray": a tap of an id the build bound nothing to (a template's id the handler forgot) fails aloud.
        if (recorded.contains("stray"))
        {
            const std::string stray = recorded.at("stray").get<std::string>();
            CHECK_THROWS_WITH(port.Event(screen, stray, "click", "", calls), Catch::Contains("no tap of " + stray));
            continue;
        }
        CHECK(calls.props == recorded.at("props"));
        if (capability.empty() || recorded.contains("modals"))
            CHECK(calls.modals == recorded.at("modals").get<std::vector<std::string>>());
        // Built again on the same model (the game's window changed something the screen does not show): the same
        // picture, unless the first build asked the game for something.
        if (calls.calls.empty())
        {
            Calls again = calls;
            again.first = false;
            port.Build(screen, again.Admitted(screen), again);
            CHECK(again.props == calls.props);
        }
        for (const Json &event : recorded.at("events"))
        {
            // ["build"]: the screen built again, as the runtime does after a tap that asked for it (an amount set on
            // the screen binds the button that sends it).
            if (event.size() == 1 && event[0] == "build")
            {
                calls.first = false;
                port.Build(screen, calls.Admitted(screen), calls);
                continue;
            }
            // ["unmark", node]: the game's window forgot which row of that node was chosen.
            if (event.size() == 2 && event[0] == "unmark")
            {
                for (auto &widget : calls.widgets)
                    if (widget.node == event[1].get<std::string>())
                        widget.value = "0";
                continue;
            }
            // ["picture", node, image]: the game's window shows another picture of its atlas group there.
            if (event.size() == 3 && event[0] == "picture")
            {
                for (auto &widget : calls.widgets)
                    if (widget.node == event[1].get<std::string>())
                        widget.images.at(0).image = event[2].get<std::string>();
                continue;
            }
            // ["shows", widget]: the game's window shows one more widget.
            if (event.size() == 2 && event[0] == "shows")
            {
                Json one = window;
                one["widgets"] = Json::array({event[1]});
                storm::ui::InterfaceModel more;
                REQUIRE(storm::ui::ParseInterfaceModel(one.dump(), more));
                calls.widgets.push_back(more.widgets.at(0));
                continue;
            }
            // ["answer", what]: the build of the game's answer to the hold (UiAnswer), on the same model.
            if (event.size() == 2 && event[0] == "answer")
            {
                calls.first = false;
                calls.answer = event[1].get<std::string>();
                port.Build(screen, calls.Admitted(screen), calls);
                calls.answer.clear();
                continue;
            }
            REQUIRE(calls.Binds(event[0], event[1]));
            port.Event(screen, event[0], event[1], event[2], calls);
        }
        CHECK(calls.calls == recorded.at("calls").get<std::vector<std::string>>());
        // "leaves": {"Global.attribute": text}: what the game's own scripts find there once the events have run.
        const Json leaves = recorded.value("leaves", Json::object());
        for (const auto &[name, value] : leaves.items())
        {
            const size_t dot = name.find('.');
            auto *variable = static_cast<VDATA *>(core.GetScriptVariable(name.substr(0, dot).c_str()));
            REQUIRE(variable != nullptr);
            const ATTRIBUTES *at = variable->GetAClass()->FindAClass(variable->GetAClass(), name.c_str() + dot + 1);
            REQUIRE(at != nullptr);
            CHECK(std::string(at->GetThisAttr()) == value.get<std::string>());
        }
        // "after": the view a build of the same model gives once the events have run (a window a tap opened).
        if (recorded.contains("after"))
        {
            calls.first = false;
            port.Build(screen, calls.Admitted(screen), calls);
            CHECK(calls.props == recorded.at("after"));
        }
    }
}

// A row is tapped by its identity: a tap that arrives after the game's list changed (a row above it gone, the rest
// moved up) acts on the row the player tapped, not on whatever is now at its old place. Case `at` of `file` is
// built, row `gone` of the game's table `node` dropped (`renumber`: the rows after it move up, as the engine's tables
// do; else they keep their indices) and built again; then `tap` (its value or, for "<prefix>{}", its element
// id: what the first build drew for row `drawn` of the props list at `list` sends) runs: the calls it made.
std::vector<std::string> TapAfterRowGone(const char *file, const char *folder, const char *capability, const char *node,
                                         int gone, bool renumber, const char *list, size_t drawn, std::string id,
                                         const char *verb, size_t at = 0)
{
    // "fixture": the fixture game the file's models are of (default `game`).
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/" + file + ".json"));
    Vm vm(PackList(), fixture.value("fixture", std::string("game")));
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json &recorded = fixture.at("cases").at(at);
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(recorded.at("model").dump(), model));
    const auto spec = PackScreen(folder);
    SetGame(recorded);
    const auto &screen = Screen(vm, capability);
    Calls calls(*spec);
    calls.widgets = model.widgets;
    port.Build(screen, calls.Admitted(screen), calls);
    // What the templates send for the row: its id, its place without one.
    const Json &row = calls.props.at(Json::json_pointer(list)).at(drawn);
    const std::string tapped = row.contains("id") ? row.at("id").get<std::string>() : std::to_string(drawn);
    std::erase_if(calls.widgets, [&](const storm::ui::Widget &w) { return w.node == node && w.index == gone; });
    if (renumber)
        for (auto &widget : calls.widgets)
            if (widget.node == node && widget.index > gone)
                --widget.index;
    calls.first = false;
    port.Build(screen, calls.Admitted(screen), calls);
    calls.calls.clear();
    std::string value = tapped;
    if (const size_t at = id.find("{}"); at != std::string::npos)
        id.replace(at, 2, tapped), value.clear();
    port.Event(screen, id, verb, value, calls);
    return calls.calls;
}

TEST_CASE("a row tapped before the list changes acts on the row tapped")
{
    const auto store =
        TapAfterRowGone("trade_store", "trade", "trade_store", "TABLE_LIST", 0, true, "/list/rows", 2, "goods", "row");
    REQUIRE(!store.empty());
    CHECK(store.front() == "send TABLE_LIST#1 activate commerce:store:item:2:owner:1:role:0");
    // The other trade windows and the ship exchange: the engine's rows are the good or item, renumbered as rows go.
    for (const auto &[family, id] :
         std::vector<std::pair<const char *, std::string>>{{"trade_cannons", "cannons:item:37"},
                                                           {"trade_items", "itemstrade:item:3"},
                                                           {"trade_loot", "colonycapture:item:5"},
                                                           {"trade_contraband", "contraband:item:17"}})
    {
        INFO(family);
        const auto row =
            TapAfterRowGone(family, "trade", family, "TABLE_LIST", 0, true, "/list/rows", 2, "goods", "row");
        REQUIRE(!row.empty());
        CHECK(row.front() == "send TABLE_LIST#1 activate commerce:" + id + ":owner:1:role:0");
    }
    const auto cargo =
        TapAfterRowGone("transfer", "transfer", "transfer", "TABLE_LIST", 1, true, "/list/rows", 2, "goods", "row");
    CHECK(cargo == std::vector<std::string>{"send TABLE_LIST#1 select transfer:good:2", "hold"});
    const auto items = TapAfterRowGone("items", "items", "items", "TABLE_ITEMS", 0, false, "/rows", 2, "items", "row");
    REQUIRE(!items.empty());
    CHECK(items.front() == "send TABLE_ITEMS#2 select inventory:30:character:1:role:0");
    // The navigator's slot gone from the hero's people: the cannoner tapped is still the one picked.
    const auto person = TapAfterRowGone("character", "hero", "character", "CHARACTERS_SCROLL", 1, false,
                                        "/subject/rows", 2, "header-subject-{}", "click");
    CHECK(person == std::vector<std::string>{"rebuild", "send CHARACTERS_SCROLL#3 select 1:3", "hold"});
    // The guns' window: the 3 lb guns gone from the hold, the 6 lb tapped are still the ones fitted.
    const auto guns = TapAfterRowGone("ship", "ship", "ship", "CANNONS_TABLE", 0, false, "/sheet/calibres/rows", 1,
                                      "cannons-stock", "row", 5);
    CHECK(guns == std::vector<std::string>{"send CANNONS_TABLE#1 select ", "hold"});
    // The shipyard's captains: the first passenger gone, the third tapped is still the one chosen.
    const auto captain = TapAfterRowGone("shipyard", "shipyard", "shipyard", "PASSENGERSLIST", 0, false,
                                         "/sheet/candidates", 2, "{}", "click", 5);
    CHECK(captain == std::vector<std::string>{"send PASSENGERSLIST#2 select ", "hold"});
    // The journal's quests: the first one gone from the page, the one tapped (the second as the screen orders them) is
    // still the one opened.
    const auto quest =
        TapAfterRowGone("journal", "journal", "journal", "QUEST_TITLE", 0, true, "/list", 1, "entries", "row");
    CHECK(quest == std::vector<std::string>{"send QUEST_TITLE#1 open q_cargo", "hold"});
    // The maps carried: the first one gone, the one tapped is still the one shown.
    const auto map = TapAfterRowGone("map", "map", "map_atlas", "TABLE_MAPS", 1, false, "/maps", 2, "maps", "row");
    CHECK(map == std::vector<std::string>{"send TABLE_MAPS#3 select mapview:item:62"});
}

TEST_CASE("a deal held at the shipyard answers the game's question of its sum with the game's ok, another is shown")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/shipyard.json"));
    const auto spec = PackScreen("shipyard");
    const auto &screen = Screen(vm, "shipyard");
    // Case 1: an offer on the card, its buy button held; case 2: the game's question that follows.
    const auto asked = [&](const std::string &mode, const std::string &question = "") {
        SetGame(fixture.at("cases").at(1));
        Calls calls(*spec);
        storm::ui::InterfaceModel model;
        REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(1).at("model").dump(), model));
        calls.widgets = model.widgets;
        port.Build(screen, calls.Admitted(screen), calls);
        port.Event(screen, "primary", "click", "", calls);
        REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(2).at("model").dump(), model));
        calls.widgets = model.widgets;
        for (auto &widget : calls.widgets)
            if (widget.node == "MSG_WINDOW_TEXT" && !question.empty())
                widget.label = question;
        calls.first = false;
        calls.calls.clear();
        SetGame(Json{{"game", {{"sMessageMode", mode}}}});
        port.Build(screen, calls.Admitted(screen), calls);
        return std::pair{calls.calls, calls.props.at("sheet")};
    };
    const auto [answered, none] = asked("ShipBuy");
    CHECK(answered == std::vector<std::string>{"send MSG_OK press ", "await"});
    CHECK(none.is_null());
    // Another question, one of another sum than the button named (with our ship traded in or without), one of none.
    for (const auto &[mode, question] : std::vector<std::pair<std::string, std::string>>{
             {"RPG_Hint", ""}, {"ShipBuy", "Buy for 2 170 pesos?"}, {"ShipBuy", "Buy for 9 405?"}, {"ShipBuy", "Buy?"}})
    {
        INFO(mode << " " << question);
        const auto [shown, sheet] = asked(mode, question);
        CHECK(shown.empty());
        CHECK(sheet.value("kind", "") == "confirm");
    }
}

TEST_CASE("the trade screens' script gives the pack screen the props and actions of the recorded models")
{
    for (const std::string capability :
         {"trade_store", "trade_contraband", "trade_cannons", "trade_items", "trade_loot"})
    {
        INFO(capability);
        CheckCases("trade", capability, capability);
    }
    CheckCases("trade", "trade_chest", "trade_chest");
    CheckCases("trade", "trade_items_cl", "trade_items");
    CheckCases("trade", "trade_store_cl", "trade_store");
    CheckCases("trade", "trade_goods_cl", "trade_storage");
}

TEST_CASE("the nations screen's script gives the pack screen the props and actions of the recorded model")
{
    CheckCases("nations", "nations", "nations");
    CheckCases("nations", "nations_cl", "nations");
}

TEST_CASE("the crew hire's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("crew", "crew_hire", "crew_hire");
    CheckCases("crew", "crew_hire_cl", "crew_hire");
}

TEST_CASE("the sail emblem's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("sail-emblem", "sail_emblem", "sail_emblem");
}

TEST_CASE("the self repair's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("repair", "self_repair", "self_repair");
}

TEST_CASE("the reading screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("reading", "reading");
    CheckCases("reading", "reading_cl");
}

TEST_CASE("the menus' script gives the pack screens the props and actions of the recorded models")
{
    CheckCases("title", "menu");
    CheckCases("title", "title_cl");
    CheckCases("game-over", "menu_cl");
}

TEST_CASE("Caribbean Legend's own reading and exchange windows give the pack screens the props and actions of the "
          "recorded models")
{
    CheckCases("reading", "ship_trait_cl", "ship_trait");
    CheckCases("reading", "card_wages_cl", "card_wages");
    CheckCases("reading", "story_cl", "story");
    CheckCases("reading", "wardrobe_cl", "wardrobe");
    CheckCases("trade", "trade_exchange_cl");
    CheckCases("trade", "trade_body_cl");
}

// Another person: the game puts its lists on their first row but fills its amount window only for a row selected, so
// until the row is selected anew the window holds the last person's thing.
TEST_CASE("another person in the exchange: the row shown is selected anew before a deal on it is shown")
{
    Vm vm(PackList(), "game-cl");
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/trade_exchange_cl.json"));
    const Json &recorded = fixture.at("cases").at(0);
    SetGame(recorded);
    const auto people = [&](int current) {
        Json window = recorded.at("model");
        for (int k = 0; k < 2; k++)
            window.at("widgets").push_back({{"node", "CHARACTERS_SCROLL"},
                                            {"type", "choice"},
                                            {"label", "x"},
                                            {"value", k == current ? "1" : "0"},
                                            {"index", k},
                                            {"rowId", "1:" + std::to_string(k)},
                                            {"actions", {"select"}}});
        storm::ui::InterfaceModel model;
        REQUIRE(storm::ui::ParseInterfaceModel(window.dump(), model));
        return model.widgets;
    };
    const auto spec = PackScreen("trade");
    const auto &screen = Screen(vm, "trade_exchange");
    Calls calls(*spec);
    calls.widgets = people(0);
    port.Build(screen, calls.Admitted(screen), calls);
    calls.first = false;
    using Sent = std::vector<std::string>;
    const auto answered = [&](int current) {
        calls.widgets = people(current);
        calls.answer = "applied";
        calls.calls.clear();
        port.Build(screen, calls.Admitted(screen), calls);
        return calls.calls;
    };
    calls.calls.clear();
    port.Event(screen, "header", "next", "", calls);
    CHECK(calls.calls == Sent{"send CHARACTERS_SCROLL#1 select 1:1", "hold"});
    const auto has = [](const Sent &sent, const char *call) { return std::ranges::find(sent, call) != sent.end(); };
    CHECK(has(answered(1), "await"));
    const Sent anew = answered(1);
    CHECK(has(anew, "send TABLE_LIST#0 activate "));
    CHECK(has(anew, "await"));
    CHECK_FALSE(has(answered(1), "await"));
}

TEST_CASE("the colonies book's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("colonies", "colonies_cl");
}

TEST_CASE("the map screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("map", "map");
    CheckCases("map", "map_cl");
}

TEST_CASE("the character screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("hero", "character");
    CheckCases("hero", "character_cl");
}

// The game takes the list's current slot into its own (nCurScrollNum) a frame after a selection, and opens the post it
// holds: a post the list shows selected while the game holds another is selected again, never opened on the other.
TEST_CASE("a post is opened only once the game holds it")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/character.json"));
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(0).at("model").dump(), model));
    for (auto &widget : model.widgets)
        if (widget.node == "CHARACTERS_SCROLL")
            widget.value = widget.index == 2 ? "1" : "0"; // the free boatswain's post
    const auto spec = PackScreen("hero");
    const auto &screen = Screen(vm, "character");
    const auto tap = [&](int held) {
        SetGame(Json{{"game", {{"nCurScrollNum", held}}}});
        Calls calls(*spec);
        calls.widgets = model.widgets;
        port.Build(screen, calls.Admitted(screen), calls);
        port.Event(screen, "post-2", "", "", calls);
        return calls.calls;
    };
    // The game still holds the fighter's slot: opening now would show his dismissal.
    const auto early = tap(7);
    REQUIRE(!early.empty());
    CHECK(early.front() == "send CHARACTERS_SCROLL#2 select 1:2");
    const auto held = tap(2);
    REQUIRE(!held.empty());
    CHECK(held.front() == "send CHARACTERS_SCROLL#2 activate 1:2");
}

// The chooser likewise (nCurScrollOfficerNum): its button appoints the officer the game holds, whichever row the list
// shows chosen.
TEST_CASE("an officer is appointed only once the game holds them")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/character.json"));
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(4).at("model").dump(), model));
    const auto spec = PackScreen("hero");
    const auto &screen = Screen(vm, "character");
    Calls calls(*spec);
    const auto choose = [&](int row) {
        for (auto &widget : model.widgets)
            if (widget.node == "PASSENGERSLIST")
                widget.value = widget.index == row ? "1" : "0";
        calls.widgets = model.widgets;
    };
    const auto build = [&](int held, const char *answer) {
        SetGame(Json{{"game", {{"nCurScrollOfficerNum", held}}}});
        calls.calls.clear();
        calls.answer = answer;
        port.Build(screen, calls.Admitted(screen), calls);
        calls.first = false;
        return calls.calls;
    };
    const auto tap = [&] {
        calls.calls.clear();
        port.Event(screen, "candidate-31", "", "", calls);
        return calls.calls;
    };
    using Sent = std::vector<std::string>;
    choose(0);
    build(0, "");
    CHECK(tap() == Sent{"send PASSENGERSLIST#1 select ", "hold"});
    // The list shows the second chosen, the game still holds the first: the button would appoint the first.
    choose(1);
    CHECK(build(0, "applied") == Sent{"rebuild", "await"});
    CHECK(build(1, "applied") == Sent{"send ACCEPT_ADD_OFFICER press ", "await"});
    // Tapped while the list shows them and the game does not hold them yet: chosen again, not appointed.
    build(0, "");
    CHECK(tap() == Sent{"send PASSENGERSLIST#1 select ", "hold"});
    build(1, "");
    CHECK(tap() == Sent{"send ACCEPT_ADD_OFFICER press ", "hold"});
}

// The points put into a skill are those of the person who took them, whoever the window shows next; the arrows of the
// row the game holds are the game's own (it takes them away, and the model has no such node, at the last free point).
TEST_CASE("skill points: a person's own, and the arrows the game offers")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/character.json"));
    storm::ui::InterfaceModel parsed;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(0).at("model").dump(), parsed));
    const auto spec = PackScreen("hero");
    const auto &screen = Screen(vm, "character");
    Calls calls(*spec);
    // The game shows `person` with `free` points, holds the Rapiers row and offers the arrows named.
    const auto show = [&](const char *person, const char *free, bool up, bool down) {
        calls.widgets.clear();
        for (auto widget : parsed.widgets)
        {
            if (widget.node == "HERO_NAME")
                widget.label = person;
            if (widget.node == "FREE_SKILL")
                widget.label = free;
            if (widget.node == "TABLE_SKILL_1")
                widget.value = widget.row_id == "FencingL" ? "1" : "0";
            if (widget.node == "B_SKILLUP")
            {
                if (down)
                {
                    auto arrow = widget;
                    arrow.node = "B_SKILLDOWN";
                    calls.widgets.push_back(arrow);
                }
                if (!up)
                    continue;
            }
            calls.widgets.push_back(widget);
        }
        calls.calls.clear();
        port.Build(screen, calls.Admitted(screen), calls);
        calls.first = false;
    };
    const auto added = [&] {
        for (const Json &column : calls.props.at("skills").at("columns"))
            for (const Json &cell : column.at("cells"))
                if (cell.at("id") == "personal:FencingL")
                    return cell.at("added").get<std::string>();
        FAIL("the Rapiers are not shown");
        return std::string();
    };
    using Sent = std::vector<std::string>;
    show("Anne Bonny", "2", true, false);
    CHECK(calls.props.at("spend").at("up") == true);
    CHECK(calls.props.at("spend").at("down") == false);
    port.Event(screen, "skills", "row", "personal:FencingL", calls);
    calls.calls.clear();
    port.Event(screen, "skill-points", "inc", "", calls);
    CHECK(calls.calls == Sent{"send B_SKILLUP press ", "hold"});
    show("Anne Bonny", "1", true, true);
    CHECK(added() == "+1");
    CHECK(calls.props.at("spend").at("down") == true);
    // Another person's card has none of them; going back, the first person's are still there.
    show("Jack Rackham", "3", true, false);
    CHECK(added().empty());
    CHECK(calls.props.at("spend").at("down") == false);
    show("Anne Bonny", "1", true, true);
    CHECK(added() == "+1");
    // The last free point put in: the game offers no arrow, so the screen offers none and a tap sends nothing.
    show("Anne Bonny", "0", false, false);
    CHECK(added() == "+1");
    CHECK(calls.props.at("spend").at("up") == false);
    CHECK(calls.props.at("spend").at("down") == false);
    calls.calls.clear();
    port.Event(screen, "skill-points", "dec", "", calls);
    CHECK(calls.calls == Sent{"hold"});
}

// Goods sent past what the other hold takes: the game hides its arrow at the limit and refuses the presses after it,
// and the refusal is answered before the model that shows the goods moved ahead of it. How many moved is said once that
// model is here, and for what no goods moved at all nothing is.
TEST_CASE("goods sent past what the hold takes: the count waits for the goods moved before the refusal")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/transfer.json"));
    const Json &recorded = fixture.at("cases").at(1);
    storm::ui::InterfaceModel parsed;
    REQUIRE(storm::ui::ParseInterfaceModel(recorded.at("model").dump(), parsed));
    SetGame(recorded);
    const auto spec = PackScreen("transfer");
    const auto &screen = Screen(vm, "transfer");
    Calls calls(*spec);
    // The first row of the cargo (the cannonballs) holds `own` of ours.
    const auto hold = [&](const char *own) {
        calls.widgets = parsed.widgets;
        for (auto &widget : calls.widgets)
            if (widget.node == "TABLE_LIST" && widget.index == 0)
                widget.cells.at(0).text = own;
    };
    const auto build = [&](const char *answer) {
        calls.answer = answer;
        calls.calls.clear();
        port.Build(screen, calls.Admitted(screen), calls);
        calls.first = false;
    };
    const auto told = [&] {
        return std::ranges::any_of(
            calls.calls, [](const std::string &call) { return call.starts_with("toast <transfer.stopped>"); });
    };
    using Sent = std::vector<std::string>;
    hold("100");
    build("");
    port.Event(screen, "goods", "change", "145", calls);
    build("");
    calls.calls.clear();
    port.Event(screen, "primary", "click", "", calls);
    CHECK(calls.calls == Sent{"send B_LEFT press ", "send B_LEFT press ", "hold"});
    // The refusal of the press after the full hold is here, the model of the first one is not.
    build("refused");
    CHECK_FALSE(told());
    build("");
    CHECK_FALSE(told());
    // The model comes: one pack moved of the asked 45.
    hold("120");
    build("");
    CHECK(told());
    build("");
    CHECK_FALSE(told());
}

TEST_CASE("the trade book's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("tradebook", "tradebook");
}

TEST_CASE("the ship exchange's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("transfer", "transfer");
    CheckCases("transfer", "transfer_cl");
}

TEST_CASE("the journal's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("journal", "journal");
    CheckCases("journal", "journal_cl");
}

TEST_CASE("the new game's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("new-game", "new_game");
    CheckCases("new-game", "new_game_cl");
}

TEST_CASE("the save list's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("saves", "saves");
    CheckCases("saves", "saves_cl");
}

TEST_CASE("a load asked for from the title answers the game's question and keeps the list as it was")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/saves.json"));
    const auto spec = PackScreen("saves");
    const auto &screen = Screen(vm, "saves");
    Calls calls(*spec);
    calls.notes["saves"] = storm::ui::ViewTree{"", "", {{"from", "title", {}}}};
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(0).at("model").dump(), model));
    calls.widgets = model.widgets;
    port.Build(screen, calls.Admitted(screen), calls);
    port.Event(screen, "primary", "click", "", calls); // the chosen record, the one the question is about
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases").at(3).at("model").dump(), model));
    calls.widgets = model.widgets;
    calls.first = false;
    calls.calls.clear();
    port.Build(screen, calls.Admitted(screen), calls);
    CHECK(calls.calls == std::vector<std::string>{"send CONFIRM_YES press ", "await"});
}

TEST_CASE("the settings' script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("settings", "settings");
    CheckCases("settings", "settings_cl");
}

// The picture preview of the later game lies two buttons deep and hides the window's own buttons: one tap goes all the
// way in; there «done» keeps the preview, the way back drops it, and no other page is turned to before that.
TEST_CASE("the settings reach the picture preview by one tap; done keeps it, the way back drops it")
{
    Vm vm(PackList(), "game-cl");
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const Json cases = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/settings_cl.json")).at("cases");
    const auto widgets = [&](int at) {
        storm::ui::InterfaceModel model;
        REQUIRE(storm::ui::ParseInterfaceModel(cases.at(at).at("model").dump(), model));
        return model.widgets;
    };
    const auto button = [&](std::vector<storm::ui::Widget> window, const char *node) {
        const auto ok = std::find_if(window.begin(), window.end(), [](const auto &w) { return w.node == "BTN_OK"; });
        REQUIRE(ok != window.end());
        storm::ui::Widget added = *ok;
        added.node = node;
        window.push_back(added);
        return window;
    };
    const auto spec = PackScreen("settings");
    const auto &screen = Screen(vm, "settings");
    Calls calls(*spec);
    calls.states["appOptions"] = cases.at(0).at("states").at("appOptions");
    calls.widgets = widgets(0);
    port.Build(screen, calls.Admitted(screen), calls);
    calls.first = false;
    using Sent = std::vector<std::string>;
    const auto answered = [&](std::vector<storm::ui::Widget> window) {
        calls.widgets = std::move(window);
        calls.answer = "applied";
        calls.calls.clear();
        port.Build(screen, calls.Admitted(screen), calls);
        return calls.calls;
    };
    const auto tap = [&](const char *id, const char *verb, const char *value) {
        calls.answer.clear();
        calls.calls.clear();
        port.Event(screen, id, verb, value, calls);
        return calls.calls;
    };
    tap("tabs", "select", "2");
    CHECK(answered(widgets(0)) == Sent{"await"}); // the window has not turned yet: not pressed again
    calls.answer = "late";
    port.Build(screen, calls.Admitted(screen), calls); // it never did: the page as it is, with its two rows to open
    CHECK(tap("show-graphics", "click", "") == Sent{"send BTN_GRAPHICS press ", "hold"});
    const auto graphics = button(widgets(0), "BTN_IMAGE_SETTINGS");
    CHECK(answered(graphics) == Sent{"send BTN_IMAGE_SETTINGS press ", "await"});
    CHECK(answered(widgets(3)).empty());
    CHECK(calls.props["columns"].dump().find("ISLAND_FOLIAGE_DENSITY_SLIDE") != std::string::npos);
    CHECK(tap("done", "click", "") == Sent{"settings keep", "send BTN_GRAPHICS_APPLY press "});
    CHECK(tap("header-back", "click", "") == Sent{"settings drop", "back BTN_GRAPHICS_CANCEL"});
    CHECK(tap("tabs", "select", "0") == Sent{"rebuild"});
    calls.widgets = graphics;
    port.Build(screen, calls.Admitted(screen), calls);
    CHECK(tap("done", "click", "") == Sent{"settings keep", "send BTN_OK press "});
}

TEST_CASE("the items screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("items", "items", "items");
    CheckCases("items", "items_cl", "items");
}

TEST_CASE("the shipyard's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("shipyard", "shipyard");
    CheckCases("shipyard", "shipyard_cl");
}

TEST_CASE("every file of recorded cases is checked by a test here")
{
    const std::string tests = Environment("STORM_UI_TESTS");
    const std::string source = ReadText(tests + "/check.cpp");
    for (const auto &entry : fs::directory_iterator(tests + "/cases"))
    {
        INFO(entry.path().filename().string());
        CHECK(source.find('"' + entry.path().stem().string() + '"') != std::string::npos);
    }
}

TEST_CASE("the table games' script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("table-game", "table");
    CheckCases("table-game", "table_cl");
}

TEST_CASE("the ship screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("ship", "ship");
    CheckCases("ship", "ship_cl");
}

TEST_CASE("the generic layout and the Other sheet give their pack screens the props and actions of the models")
{
    CheckCases("generic", "generic");
}

TEST_CASE("the rest screen's script offers the kinds of rest a window has besides its hours")
{
    CheckCases("rest", "rest_cl");
}

TEST_CASE("the alchemy screen's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("alchemy", "alchemy");
    CheckCases("alchemy", "alchemy_cl");
}

TEST_CASE("the encyclopedia's script gives its sections, the articles found and the article read by its paragraphs")
{
    CheckCases("encyclopedia", "encyclopedia_cl");
}

TEST_CASE("a screen's script gets the admitted widgets in its object, a table's rows with their cells")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("rest");
    Calls calls(*spec);
    storm::ui::Widget gold{
        .node = "OUR_GOLD", .type = "text", .label = "1 500", .context = {{"currency", "doubloons"}}};
    storm::ui::Widget row{.node = "TABLE_LIST",
                          .type = "choice",
                          .label = "200\t1840",
                          .value = "1",
                          .index = 2,
                          .row_id = "goods:2",
                          .cells = {{.column = 3,
                                     .text = "Ядра",
                                     .color_argb = 0xffc4ffc4,
                                     .images = {{.kind = "atlas", .group = "GOODS", .image = "Balls"}}}},
                          .actions = {"select", "activate"},
                          .column_headers = {"В трюме", "В магазине", "", "Товар"}};
    storm::ui::Widget other = row;
    other.index = 3;
    other.enabled = false;
    other.cells.clear();
    calls.widgets = {gold, row, other};
    // A capability no script draws: the model is filled all the same, beside the other capabilities' objects.
    const storm::ui::ScriptScreen probe{.capability = "model", .interface = "store", .component = "s-rest"};
    port.Build(probe, calls.Admitted(probe), calls);
    ATTRIBUTES *screens = static_cast<VDATA *>(core.GetScriptVariable("UiScreens"))->GetAClass();
    ATTRIBUTES *model = screens->FindAClass(screens, "model.model");
    REQUIRE(model != nullptr);
    const auto at = [&](const char *path) {
        const ATTRIBUTES *found = model->FindAClass(model, path);
        return found && found->HasValue() ? std::string(found->GetValue()) : std::string("<none>");
    };
    CHECK(at("OUR_GOLD.label") == "1 500");
    CHECK(at("OUR_GOLD.context.currency") == "doubloons");
    CHECK(at("TABLE_LIST.headers.c3") == "Товар");
    CHECK(at("TABLE_LIST.rows.r2.id") == "goods:2");
    CHECK(at("TABLE_LIST.rows.r2.cells.c0.text") == "200"); // from the label's columns
    CHECK(at("TABLE_LIST.rows.r2.cells.c1.text") == "1840");
    CHECK(at("TABLE_LIST.rows.r2.cells.c3.text") == "Ядра");
    CHECK(at("TABLE_LIST.rows.r2.cells.c3.color") == "c4ffc4");
    CHECK(at("TABLE_LIST.rows.r2.cells.c3.images.i0.image") == "Balls");
    CHECK(at("TABLE_LIST.rows.r2.offers.activate") == "1");
    CHECK(at("TABLE_LIST.rows.r3.enabled") == "0");
    CHECK(at("TABLE_LIST.rows.r3.offers.activate") == "<none>"); // disabled: the engine takes nothing of it
    CHECK(model->GetAttributeClass("TABLE_LIST")->GetAttributeClass("rows")->GetAttributesNum() == 2);
    CHECK(model->GetAttributesNum() == 2); // one entry per node
}

TEST_CASE("script screen events are refused while a script runs; natives outside a screen and script errors fail")
{
    Log log;
    // inside.c is a segment of the touch interface here: its own runtime errors are ours.
    Json list = Json::parse(PackList());
    list["segments"].push_back({{"file", "interface/test/inside.c"}});
    Vm vm(list.dump());
    vm.Start();
    REQUIRE(vm.compiler.BC_LoadSegment("interface/test/inside.c"));
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("rest");
    Calls calls(*spec);
    insidePort = &port;
    insideScreen = &Screen(vm, "rest");
    insideCall = &calls;
    std::string value;
    REQUIRE(vm.compiler.RunScriptFunction("BuildInside", value));
    CHECK(value == "1");
    CHECK(calls.calls.empty());

    vm.compiler.RunScriptFunction("ShowOutside", value);
    CHECK(log.Has("UiShow: called outside a UI script screen's build or event"));

    // A native that fails inside a build fails the build.
    const storm::ui::ScriptScreen bad{.capability = "bad", .interface = "bad", .component = "s-rest"};
    CHECK_THROWS_WITH(port.Build(bad, {}, calls),
                      Catch::Contains("script screen bad: UiShow: view nope: is not a prop"));
    // So does a runtime error of the script.
    const storm::ui::ScriptScreen fault{.capability = "fault", .interface = "fault", .component = "s-rest"};
    CHECK_THROWS_WITH(port.Build(fault, {}, calls), Catch::Contains("script screen fault: a script error in UiBuild"));
    const storm::ui::ScriptScreen ours{.capability = "ourfault", .interface = "ourfault", .component = "s-rest"};
    CHECK_THROWS_WITH(port.Build(ours, {}, calls),
                      Catch::Contains("script screen ourfault: a script error in UiBuild"));
    // A runtime error inside a function of the game's own scripts is the game's: logged, named once, the build stands.
    port.Build({.capability = "gamefault", .interface = "gamefault", .component = "s-rest"}, {}, calls);
    CHECK(vm.Integer("InsideRead") == 7);
    CHECK(log.Has("script screen gamefault: the game's scripts reported 1 script errors in UiBuild (seadogs.c)"));

    // The game's whole numbers by name: a global, an attribute of an object and of a reference; absent or of another
    // type, the native fails the build.
    static_cast<VDATA *>(core.GetScriptVariable("iHourWait"))->Set(static_cast<int32_t>(4));
    port.Build({.capability = "gameint", .interface = "gameint", .component = "s-rest"}, {}, calls);
    CHECK(vm.Integer("InsideRead") == 412);
    static_cast<VDATA *>(core.GetScriptVariable("iHourWait"))->Set(static_cast<int32_t>(0));
    // Its texts the same way; an empty value is "", told apart from an absent attribute, which fails.
    port.Build({.capability = "gametexts", .interface = "gametexts", .component = "s-rest"}, {}, calls);
    const char *text = nullptr;
    REQUIRE(static_cast<VDATA *>(core.GetScriptVariable("InsideText"))->Get(text));
    CHECK(std::string(text) == "kept|1||");
    // A game's text a script reads itself comes without the pads of the game's font; without such a font only the
    // lines of a lone "~" go, a paragraph's mark.
    for (const auto &[pads, shown] : {std::pair{"~", "Coin|Copper. Shines|Rope. Holds\n\nlong|"},
                                      std::pair{"", "~~Coin ~|Copper. ~Shines|Rope. ~Holds\n\nlong|"}})
    {
        storm::game_text::SetPads(pads);
        port.Build({.capability = "pads", .interface = "pads", .component = "s-rest"}, {}, calls);
        storm::game_text::SetPads({});
        REQUIRE(static_cast<VDATA *>(core.GetScriptVariable("InsideText"))->Get(text));
        CHECK(std::string(text) == shown);
    }
    for (const auto &[capability, failure] :
         {std::pair{"textint", "UiGameText: the game's iHourWait is not a string"},
          std::pair{"textpath", "UiGameText: the game has no GameInterface.TABLE_LIST.nothing"},
          std::pair{"nogame", "UiGameInt: the game has no global NoSuchGlobal"},
          std::pair{"gametext", "UiGameInt: the game's GameName is not an int"},
          std::pair{"gamepath", "UiGameInt: the game has no GameInterface.TABLE_LIST.nothing"},
          // A command the engine has no kind for, or with a field its kind does not read.
          std::pair{"command", "UiCommand: no command kind 'nosuch'"},
          std::pair{"commandfield", "UiCommand: no field extra is known"}})
        CHECK_THROWS_WITH(
            port.Build({.capability = capability, .interface = capability, .component = "s-rest"}, {}, calls),
            Catch::Contains(failure));
    CHECK(vm.Integer("InsideRead") == 412);

    vm.compiler.Release();
    CHECK(vm.attacher.Running() == nullptr);
    CHECK_THROWS_WITH(port.Build(*insideScreen, {}, calls), Catch::Contains("no script program runs"));
}

// A build that brings no new model (UiRebuild, a hold) writes nothing of the screen's object: a mark left on its
// model survives it. A changed widget writes its node again, and only that node.
TEST_CASE("a build without a new model rewrites nothing of the screen's model")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("rest");
    const auto &screen = Screen(vm, "rest");
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/rest.json"));
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases")[0].at("model").dump(), model));
    Calls calls(*spec);
    calls.widgets = model.widgets;
    port.Build(screen, calls.Admitted(screen), calls);
    ATTRIBUTES *ui = static_cast<VDATA *>(core.GetScriptVariable("UiScreens"))->GetAClass()->GetAttributeClass("rest");
    REQUIRE(ui);
    const auto node = [&](const char *name) { return ui->GetAttributeClass("model")->GetAttributeClass(name); };
    node("INFO_TEXT")->SetAttribute("mark", "1");
    node("OK_BTN")->SetAttribute("mark", "1");
    port.Build(screen, calls.Admitted(screen), calls);
    CHECK(node("INFO_TEXT")->GetAttributeClass("mark"));
    CHECK(node("OK_BTN")->GetAttributeClass("mark"));
    const auto info = std::ranges::find(calls.widgets, std::string("INFO_TEXT"), &storm::ui::Widget::node);
    REQUIRE(info != calls.widgets.end());
    info->label += " changed";
    port.Build(screen, calls.Admitted(screen), calls);
    CHECK_FALSE(node("INFO_TEXT")->GetAttributeClass("mark"));
    CHECK(std::string(node("INFO_TEXT")->GetAttribute("label")) == info->label);
    CHECK(node("OK_BTN")->GetAttributeClass("mark"));
}

TEST_CASE("cost of a screen build and of a tap in script, in the script work digest")
{
    Vm vm;
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("rest");
    const auto &screen = Screen(vm, "rest");
    const Json fixture = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/rest.json"));
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(fixture.at("cases")[0].at("model").dump(), model));
    Calls calls(*spec);
    calls.widgets = model.widgets;
    constexpr int kRuns = 2000;
    const auto time = [](auto &&run) {
        const auto started = std::chrono::steady_clock::now();
        for (int n = 0; n < kRuns; n++)
            run();
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count() / kRuns;
    };
    const double build = time([&] { port.Build(screen, calls.Admitted(screen), calls); });
    const double tap = time([&] { port.Event(screen, "hours", "select", "6", calls); });
    WARN("rest screen in script, per call over " << kRuns << " (ASan -O1 build): build " << build << " us, tap " << tap
                                                 << " us");
    CHECK(calls.props.at("hours").size() == 5);
    // The periodic digest names them with their cost per call, however rare they are; the game's own events stay in
    // its list by their share of the frame.
    Log log;
    core.Event("GameTick");
    vm.compiler.ReportScriptWork();
    CHECK(log.Has("interface scripts (ms per call): "));
    CHECK(log.Has("UiBuild@"));
    CHECK(log.Has("UiTap@"));
    CHECK_FALSE(log.Has("GameTick@other:1x avg"));
}

// A real game's program ($STORM_GAME_DIR, its main segment compiled as script_check does): what the probe costs there.
// Main does not run here, so the interface table is empty (it adds some 60 rows on a running game).
TEST_CASE("cost of the probe on a game", "[game]")
{
    const char *game = std::getenv("STORM_GAME_DIR");
    if (!game)
        std::exit(77); // NOT_RUN: no game
    for (auto *c : __STORM_CLASSES_REGISTRY)
        c->SetHash(MakeHashValue(c->GetName()));
    fs::current_path(game);
    storm::storage::select({.game = fs::current_path()});
    fio->ScanResourcePaths();
    std::string program_name;
    for (const auto &entry : fs::directory_iterator("."))
        if (entry.is_directory() && storm::AsciiLower(entry.path().filename().string()) == "program")
            program_name = entry.path().filename().string();
    REQUIRE(!program_name.empty());
    std::vector<std::string> diagnostics;
    COMPILER compiler;
    core_internal.Compiler = &compiler;
    compiler.ConfigureCompileCheck(&diagnostics, false);
    compiler.SetProgramDirectory(program_name.c_str());
    storm::gameProfile(); // detected from the game before the compile, as script_check does
    REQUIRE(compiler.BC_LoadSegment("seadogs.c"));
    double best = 1e9;
    storm::ui_scripts::GameSurface surface;
    for (int n = 0; n < 20; n++)
    {
        const auto started = std::chrono::steady_clock::now();
        surface = storm::ui_scripts::Probe(compiler, [](const std::string &) { return false; });
        best = std::min(best,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
    }
    WARN("probe of " << game << ": " << surface.functions.size() << " functions, " << surface.globals.size()
                     << " globals, " << surface.events.size() << " events, " << surface.interfaces.size()
                     << " interfaces in " << best << " ms (best of 20, ASan -O1 build)");
    CHECK(surface.functions.size() > 1000);
    // Every name of the interface's scripts is Touch and more (the pack's build checks it): the game must have none
    // (one game has a global `touch` itself).
    for (const auto &[name, arguments] : surface.functions)
        if (name.starts_with("touch") && name != "touch")
            FAIL_CHECK("the game has a function " << name);
    for (const std::string &name : surface.globals)
        if (name.starts_with("touch") && name != "touch")
            FAIL_CHECK("the game has a global " << name);
    compiler.Release();
    core_internal.Compiler = nullptr;
}

TEST_CASE("the dialogue's script gives the pack screen the props and actions of the engine's dialogue models")
{
    CheckCases("dialogue", "dialogue");
    CheckCases("dialogue", "dialogue_cl");
}

TEST_CASE("the purchase list's script gives the pack screen the props and actions of the recorded models")
{
    CheckCases("goods-order", "goods_order", "goods_order");
}

TEST_CASE("the death screen waits for a choice: the game's timer does not take it down")
{
    const Json cases = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/menu.json")).at("cases");
    const auto death = std::ranges::find_if(cases, [](const Json &c) { return c.value("folder", "") == "game-over"; });
    REQUIRE(death != cases.end());
    storm::ui::InterfaceModel model;
    REQUIRE(storm::ui::ParseInterfaceModel(death->at("model").dump(), model));
    Vm vm(PackList(), "game");
    vm.Start();
    const auto play = [&vm] {
        for (int frame = 0; frame < 4; ++frame)
            vm.compiler.ProcessFrame(2000);
    };
    core_internal.PostEvent("PictureAsVideoBreak", 5300, nullptr);
    play();
    REQUIRE(vm.Integer("PicturesEnded") == 1);

    core_internal.PostEvent("PictureAsVideoBreak", 5300, nullptr);
    storm::ui_scripts::VmPort port(vm.attacher);
    const auto spec = PackScreen("game-over");
    SetGame(*death);
    const auto &screen = Screen(vm, "menu_game_over");
    Calls calls(*spec);
    calls.widgets = model.widgets;
    port.Build(screen, calls.Admitted(screen), calls);
    play();
    CHECK(vm.Integer("PicturesEnded") == 1);
    core_internal.Event("PictureAsVideoBreak");
    CHECK(vm.Integer("PicturesEnded") == 2);
}

TEST_CASE("under the game's question the save's detail keeps the buttons it had")
{
    const Json cases = Json::parse(ReadText(Environment("STORM_UI_TESTS") + "/cases/saves.json")).at("cases");
    Vm vm(PackList(), "game");
    vm.Start();
    storm::ui_scripts::VmPort port(vm.attacher);
    storm::ui::InterfaceModel list, asked;
    REQUIRE(storm::ui::ParseInterfaceModel(cases.at(0).at("model").dump(), list));
    REQUIRE(storm::ui::ParseInterfaceModel(cases.at(3).at("model").dump(), asked));
    const auto spec = PackScreen("saves");
    SetGame(cases.at(0));
    const auto &screen = Screen(vm, "saves");
    Calls calls(*spec);
    calls.widgets = list.widgets;
    port.Build(screen, calls.Admitted(screen), calls);
    const Json before = calls.props.at("detail");
    REQUIRE(before.at("delete") == true);
    // the question over the same list: the game takes nothing of the list while it is open
    for (auto &widget : calls.widgets)
        widget.actions.clear();
    for (const auto &widget : asked.widgets)
        if (widget.node.starts_with("CONFIRM"))
            calls.widgets.push_back(widget);
    calls.first = false;
    port.Build(screen, calls.Admitted(screen), calls);
    REQUIRE(calls.props.contains("confirm"));
    CHECK(calls.props.at("detail").at("delete") == before.at("delete"));
    CHECK(calls.props.at("detail").at("disabled") == before.at("disabled"));
}
