// The keyboard (Host::Press) on the application's launcher: what Enter does after the keys before it, which is where
// the ring was.
#include "fakes.h"
#include "storm_ui/ui.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace storm::ui;
using Json = nlohmann::json;

namespace
{
struct Screen
{
    std::unique_ptr<FileSource> files;
    NoBackend backend;
    double now = 0.0;
    std::vector<std::string> actions, problems;
    std::unique_ptr<Host> host;

    Screen(const std::string &pack, const std::string &state, int width = 900) : files(DirectoryFiles(pack))
    {
        Config config;
        config.files = files.get();
        config.backend = &backend;
        config.width = width;
        config.height = 480;
        config.game_hud = false;
        config.clock = [this] { return now; };
        config.on_action = [this](const Action &action) {
            actions.push_back(action.verb + (action.value.empty() ? "" : " " + action.value));
        };
        config.on_log = [this](LogLevel level, const std::string &line) {
            if (level == LogLevel::Error)
                problems.push_back(line);
        };
        std::string error;
        host = Host::Create(config, &error);
        Expect(host != nullptr, "the host starts: " + error);
        Expect(host && host->SetState("launcher", state), "the launcher's state is taken");
        Draw();
    }

    void Draw()
    {
        for (int frame = 0; frame < 30; ++frame)
        {
            now += 1.0 / 60.0;
            host->Frame();
        }
    }

    Screen &Press(std::initializer_list<Key> keys)
    {
        for (const Key key : keys)
        {
            host->Press(key);
            Draw();
        }
        return *this;
    }

    void Tap(float x, float y)
    {
        host->Touch(TouchPhase::Down, 0, x, y);
        host->Touch(TouchPhase::Up, 0, x, y);
        Draw();
    }

    // What the player's keys did since the last call.
    std::string Done()
    {
        std::string all;
        for (const std::string &action : std::exchange(actions, {}))
            all += (all.empty() ? "" : ", ") + action;
        for (const std::string &problem : std::exchange(problems, {}))
            Expect(false, problem);
        return all;
    }
};
} // namespace

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    const std::string states = argv[1], pack = argv[2];
    const std::string three = Read(states + "/launcher-games-three.json");
    using enum Key;
    {
        Screen screen(pack, three);
        ExpectEqual(screen.Press({Enter}).Done(), "", "the first key only shows the ring");
        ExpectEqual(screen.Press({Enter}).Done(), "play", "the ring starts on the main button");
    }
    {
        Screen screen(pack, three);
        // Up from «Играть» is the lowest row, up again the one above it.
        ExpectEqual(screen.Press({Up, Up, Enter}).Done(), "select 2", "up: the last row");
        ExpectEqual(screen.Press({Up, Enter}).Done(), "select 1", "up again: the row above");
        ExpectEqual(screen.Press({Up, Enter, Up, Enter}).Done(), "select 0, select 0", "at the top up stays");
        ExpectEqual(screen.Press({Down, Enter}).Done(), "select 1", "down");
        ExpectEqual(screen.Press({Next, Next, Enter}).Done(), "select 2", "Tab goes through a row's sign to the next");
        ExpectEqual(screen.Press({Previous, Previous, Enter}).Done(), "select 1", "Shift+Tab goes back");
    }
    {
        Screen screen(pack, three, 600); // the sign is over the dangerous answer
        screen.Press({Up, Up, Up, Right, Enter});
        ExpectEqual(screen.Done(), "", "a row's sign asks first");
        ExpectEqual(screen.Press({Enter}).Done(), "", "the question's ring is not on the dangerous answer");
    }
    {
        Screen screen(pack, three);
        screen.Press({Up, Up, Up, Right, Enter, Next, Enter});
        ExpectEqual(screen.Done(), "delete-game 1", "the question's other answer");
    }
    {
        Screen screen(pack, three);
        screen.Press({Up});
        screen.Tap(450.0f, 300.0f); // on nothing
        screen.Done();
        ExpectEqual(screen.Press({Enter}).Done(), "", "a tap takes the ring away: the next key shows it");
    }
    {
        // Below a list's edge: the ring scrolls it.
        Json state = Json::parse(Read(states + "/launcher-games-browse.json"));
        Json &folders = state["launcher"]["browse"]["folders"];
        folders = Json::array();
        for (int i = 0; i < 30; ++i)
            folders.push_back({{"id", std::to_string(i)}, {"name", "Folder " + std::to_string(i)}});
        Screen screen(pack, state.dump());
        screen.Press({Next, Right});
        for (int i = 0; i < 40; ++i)
            screen.Press({Down});
        ExpectEqual(screen.Press({Enter}).Done(), "enter 29", "down to the end of a long list");
    }
    {
        // A folder is entered and its list comes: the ring stays by where it was, not at the header.
        Json state = Json::parse(Read(states + "/launcher-games-browse.json"));
        Screen screen(pack, state.dump());
        ExpectEqual(screen.Press({Next, Right, Right, Down, Down, Enter}).Done(), "enter 1", "a folder");
        state["launcher"]["browse"]["folders"] = Json::array();
        screen.host->SetState("launcher", state.dump());
        screen.Draw();
        ExpectEqual(screen.Press({Enter}).Done(), "up", "the row that is left");
    }
    return Finish("keys");
}
