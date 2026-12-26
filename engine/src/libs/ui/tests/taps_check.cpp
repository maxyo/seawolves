// Host check: every tap a game interface's screen draws is one its screen maps (Host CheckTaps over
// Behavior::Taps and Router::Maps). An unmapped tap is reported when it is drawn, once, not first when the
// player makes it (and then only as "no mapping for event", the tap doing nothing).
// The case is the shipyard's captain picker (shipyard-captain.json): its rows were drawn with one fixed id
// and the row index as their `action` (an icon name: the crossed "missing icon" box), so no tap on a
// candidate reached the screen's candidate-N bindings and no captain could be chosen. With the test pack
// plus <s-shipyard> reduced to that sheet, drawn by the shipyard's script screen; no GL context, no game data.
#include "fakes.h"
#include "../tools/script_game.h"
#include "../src/screens/screen.h"
#include "storm_ui/ui.h"

#include <RmlUi/Core.h>

#include <cstdio>
#include <unistd.h>

using namespace storm::ui;
namespace fs = std::filesystem;

// The test pack plus a list row (press, as C-ListRow: the whole row, an action part when `action` names an
// icon) and the shipyard screen drawing its sheet's candidates with `row` as each row's attributes.
static fs::path MakePack(const fs::path &base, const fs::path &font, const fs::path &app_pack, const std::string &row)
{
    const fs::path pack = CopyPack(base, "taps", font);
    Json components = Json::parse(Read(pack / "components.json"));
    components["components"].push_back(Json::parse(R"({
        "tag": "c-row", "behaviors": ["press", "columns"],
        "props": {"title": {"type": "text", "default": ""}, "action": {"type": "text", "default": ""}},
        "template": "<div style=\"display: block; height: 40dp;\">{{title}}<t-if test=\"action\"><div data-action=\"action\" data-value=\"{{action}}\" style=\"display: block; width: 40dp; height: 40dp;\"></div></t-if></div>"})"));
    Json screen = {
        {"tag", "s-shipyard"},
        {"props", Json::object()},
        {"template", "<div style=\"position: absolute; left: 0; top: 0; right: 0; bottom: 0; font-family: LatoLatin;\">"
                     "<t-if test=\"opt(sheet)\"><t-for each=\"sheet.candidates\" as=\"o\"><c-row " +
                         row +
                         " title=\"{{o.title}}\" style=\"display: block; width: 600dp; height: 40dp;\"/></t-for></t-if>"
                         // A row that only shows something (pointer-events: none) offers no tap.
                         "<c-row title=\"fact\" style=\"display: block; pointer-events: none;\"/></div>"}};
    // The props of the application's s-shipyard, whose shapes its script screen's view is read by.
    const Json app = Json::parse(Read(app_pack / "components.json"));
    Json generic = {{"tag", "s-generic"}, {"props", Json::object()}, {"template", "<div>window</div>"}};
    for (const Json &component : app.at("components"))
        for (Json *drawn : {&screen, &generic})
            if (component.at("tag") == drawn->at("tag"))
                (*drawn)["props"] = component.at("props");
    components["components"].push_back(screen);
    components["components"].push_back(generic);
    std::ofstream(pack / "components.json") << components.dump();
    return pack;
}

// The attached scripts, whose handler fails at the first tap.
class FailingPort final : public ScriptPort
{
  public:
    void Build(const ScriptScreen &screen, const std::vector<const Widget *> &widgets, ScriptCall &call) override
    {
        ScriptGame::Get().Port().Build(screen, widgets, call);
    }
    void Event(const ScriptScreen &, const std::string &, const std::string &, const std::string &,
               ScriptCall &) override
    {
        throw std::runtime_error("bad row in a handler");
    }
};

struct Result
{
    std::vector<std::string> errors, actions, taps;
};

// Opens the captain picker with rows drawn as `row`, then taps the second candidate.
static Result Run(const fs::path &base, const fs::path &font, const fs::path &models, const fs::path &app_pack,
                  const std::string &row, bool drawn = true, ScriptPort &port = ScriptGame::Get().Port())
{
    Result result;
    const fs::path pack = MakePack(base, font, app_pack, row);
    std::unique_ptr<FileSource> files = DirectoryFiles(pack.string());
    NoBackend backend;
    double clock = 0.0;
    Config config = CheckConfig(*files, backend, clock);
    config.check_taps = true; // the contract checks: a tap that maps to nothing
    config.log_taps = true;   // the tap map of device crawls (tools/ui_crawl)
    config.on_log = [&result](LogLevel level, const std::string &line) {
        if (level == LogLevel::Error && line.rfind("screen ", 0) == 0) // the reduced pack has no strings of its own
            result.errors.push_back(line);
        if (line.rfind("taps ", 0) == 0)
            result.taps.push_back(line);
    };
    config.on_action = [&result](const Action &action) {
        if (action.screen == "shipyard") // the game's widgets (not the click sound, not the host's own)
            result.actions.push_back(action.node + " " + std::to_string(action.index) + " " + action.verb);
    };
    std::string error;
    std::unique_ptr<Host> host = Host::Create(config, &error);
    Expect(host != nullptr, "the runtime starts: " + error);
    if (!host)
        return result;
    const auto frames = [&](double seconds) {
        for (double t = 0.0; t < seconds; t += 1.0 / 60.0)
        {
            clock += 1.0 / 60.0;
            host->Frame();
        }
    };
    host->SetScriptScreens(ScriptGame::Get().Screens(), &port);
    host->ExpectInterface();
    host->SetInterface(Load(models.string(), "shipyard-captain.json"));
    frames(0.2);
    Rml::ElementList rows;
    if (Rml::Context *context = Rml::GetContext(0))
        context->GetRootElement()->QuerySelectorAll(rows, "c-row[id]");
    if (drawn)
        Expect(rows.size() == 3, "three candidates are drawn: " + std::to_string(rows.size()));
    if (rows.size() >= 2)
    {
        const Rml::Vector2f at = rows[1]->GetAbsoluteOffset(Rml::BoxArea::Border) + Rml::Vector2f(100.0f, 20.0f);
        host->Touch(TouchPhase::Down, 1, at.x, at.y, clock);
        host->Touch(TouchPhase::Down, 2, at.x, at.y + 40.0f, clock); // another finger on the next row
        frames(1.0 / 60.0);
        host->Touch(TouchPhase::Up, 1, at.x, at.y, clock);
        if (&port != &ScriptGame::Get().Port()) // the row under it is gone with its screen
            host->Touch(TouchPhase::Up, 2, at.x, at.y + 40.0f, clock);
        else
            host->Touch(TouchPhase::Cancel, 2, at.x, at.y + 40.0f, clock);
        frames(0.1);
    }
    host.reset();
    fs::remove_all(pack);
    return result;
}

int main(int argc, char **argv)
{
    if (argc < 5)
    {
        std::fprintf(stderr, "usage: storm_ui_taps_unit <tests/models> <tests/pack> <font.ttf> <app-pack>\n");
        return 2;
    }
    const fs::path models = argv[1], base = argv[2], font = argv[3];
    const fs::path app_pack = argv[4];

    // The rows as the pack drew them: one id for all, the index as the action icon.
    const Result broken = Run(base, font, models, app_pack, "id=\"candidates\" action=\"{{o_i}}\"");
    const std::vector<std::string> expected = {
        "screen shipyard: c-row candidates action is drawn with no mapping: a tap on it does nothing",
        "screen shipyard: c-row candidates click is drawn with no mapping: a tap on it does nothing",
        "screen shipyard: no mapping for event candidates click "};
    Expect(broken.errors == expected,
           "a row whose taps map to nothing is reported when drawn, once: " + List(broken.errors));
    Expect(broken.actions.empty(), "and its tap reaches nothing: " + List(broken.actions));

    // Each row with the id the screen binds (candidate-N): drawn without an error, the tap selects that candidate.
    const Result bound = Run(base, font, models, app_pack, "id=\"{{o.id}}\"");
    Expect(bound.errors.empty(), "rows whose taps are mapped: no errors: " + List(bound.errors));
    Expect(bound.actions == std::vector<std::string>{"PASSENGERSLIST 1 select"},
           "a tap on the second candidate selects it in the game's list: " + List(bound.actions));

    // The tap map (Config::log_taps): one block, a line per candidate row with the point a tap there uses, reached
    // by that row; the row that only shows something is not in it.
    int rows = 0, begins = 0;
    for (const std::string &line : bound.taps)
    {
        begins += line.rfind("taps begin ", 0) == 0;
        if (line.find(" shipyard c-row ") != std::string::npos && line.find(" click ") != std::string::npos)
            rows += line.find(" reach=1 dis=0 ") != std::string::npos && line.find(" at=-") == std::string::npos;
        Expect(line.find("\"fact") == std::string::npos,
               "a row with pointer-events: none is not in the tap map: " + line);
    }
    Expect(begins >= 1 && rows == 3, "the tap map lists the three candidate rows, reachable: " + List(bound.taps));

    // A row its template cannot draw (a field its shape has and this view leaves out, read without opt()): the
    // screen's opening is failed once, as a throw in its build, not drawn half bound.
    const Result unbound = Run(base, font, models, app_pack, "id=\"{{o.id}}\" action=\"{{sheet.text}}\"", false);
    Expect(unbound.errors.size() == 1 &&
               unbound.errors[0].find("threw in its view: Component <s-shipyard>") != std::string::npos &&
               unbound.errors[0].find("'sheet.text' is not defined") != std::string::npos,
           "a screen its components cannot draw fails its opening, once: " + List(unbound.errors));

    // A handler that throws: the generic layout takes the screen's place in the middle of the tap, whose component
    // lives until the tap is over.
    FailingPort failing;
    const Result thrown = Run(base, font, models, app_pack, "id=\"{{o.id}}\"", true, failing);
    Expect(thrown.errors.size() == 1 && thrown.errors[0].find("bad row in a handler") != std::string::npos,
           "a tap whose handler throws fails the opening once, the other finger's tap reaches nothing: " +
               List(thrown.errors));
    Expect(thrown.actions.empty(), "and sends nothing: " + List(thrown.actions));

    if (failures)
    {
        std::fprintf(stderr, "%d tap check(s) failed\n", failures);
        return 1;
    }
    std::printf("taps: a screen's drawn tap with no mapping is reported when drawn; the captain picker's rows select "
                "their candidate; a screen its components cannot draw fails its opening\n");
    return 0;
}
