// What the HUD scene checks share: the synthetic states, a bench for a scene alone (Bench) and the whole
// runtime with fakes.h's renderer that draws nothing and the small synthetic pack of tests/pack (Runtime).
#pragma once

#include "fakes.h"

using namespace storm::ui;
using namespace storm::ui::hud;

// The elements each layout scene may show (src/hud/layout-elements.json, the contract the pack
// build checks the pack's hud-layout.json against): a scene showing anything else fails here,
// not as the error toast of a device.
inline const Layout &DeclaredLayout()
{
    static const Layout layout = [] {
        Layout out;
        std::ifstream file(states_directory + "/../../src/hud/layout-elements.json", std::ios::binary);
        const Json declared = Json::parse(file, nullptr, false);
        Expect(declared.is_object() && declared.contains("scenes"), "src/hud/layout-elements.json is read");
        if (declared.is_object() && declared.contains("scenes"))
            for (const auto &scene : declared["scenes"].items())
                for (const Json &id : scene.value())
                {
                    LayoutElement element;
                    element.id = id.get<std::string>();
                    out[scene.key()].push_back(std::move(element));
                }
        return out;
    }();
    return layout;
}

// --- the scene alone --------------------------------------------------------------------

struct Bench
{
    FakeMount mount;
    Hud hud{mount};
    QuietSurface surface;
    screens::Router router{surface};

    Bench()
    {
        mount.marked_texts = false;
        mount.check = [](const View &view) {
            const std::string problem = CheckView(DeclaredLayout(), view);
            return problem.empty() ? problem : problem + " (src/hud/layout-elements.json)";
        };
        router.AttachHud(&hud);
        Feed("presentation", "presentation-game");
    }
    void Feed(const std::string &channel, const std::string &file)
    {
        Set(channel, State(file));
    }
    // A view that only followed the state (Scene::Follow) is the one a build for it gives.
    void Set(const std::string &channel, const Json &state)
    {
        router.SetState(channel, state);
        const int shows = mount.shows;
        hud.Tick();
        if (!mount.visible || mount.shows != shows)
            return;
        const View followed = mount.shown;
        hud.Rebuild();
        hud.Tick();
        Expect(mount.shown == followed, "the " + channel + " followed into the view shown is what a build gives");
    }
    void Explore()
    {
        Feed("gameplay", "gameplay-explore");
        Feed("combat", "combat-explore");
        Feed("vitals", "vitals");
        Feed("worldInfo", "world-info");
        Feed("landCommands", "land-commands-idle");
    }
    void Melee()
    {
        Feed("gameplay", "gameplay-melee");
        Feed("combat", "combat-melee");
        Feed("vitals", "vitals");
        Feed("landCommands", "land-commands-idle");
    }
    // A frame: timed work, then the drawn-frame notice.
    void Frame(double seconds = 0.0)
    {
        mount.now += seconds;
        surface.now = mount.now;
        hud.Tick();
        hud.Drawn(true);
    }
    void Press(const std::string &id, const std::string &verb = "click", const std::string &value = {})
    {
        hud.OnEvent({id, verb, value});
        hud.Tick();
    }
    // The engine's answer to the HUD's last request (Hud::Request): applied and shown by `revision` of its
    // channel, or refused.
    void Answer(bool applied, uint64_t revision = 0)
    {
        router.Answer(router.Requests().Next() - 1, applied, applied ? "" : "refused in the check", revision);
        hud.Tick();
    }
};

// --- the whole runtime ------------------------------------------------------------------

struct Runtime
{
    std::unique_ptr<FileSource> files;
    NoBackend backend;
    std::unique_ptr<Host> host;
    std::vector<std::string> commands;
    double clock = 0.0;

    explicit Runtime(const std::string &pack)
    {
        files = DirectoryFiles(pack);
        Config config = CheckConfig(*files, backend, clock);
        config.verify_unchanged =
            true; // Frame reports a frame Prepare wrongly called unchanged (FrameStats::mispredicted)
        config.on_action = [this](const Action &action) { commands.push_back(to_string(action)); };
        std::string error;
        host = Host::Create(config, &error);
        Expect(host != nullptr, "the runtime starts with the test pack: " + error);
    }
    void Feed(const std::string &channel, const std::string &file)
    {
        Expect(host->SetState(channel, Text(file)), "state " + file + " is accepted");
    }
    void Frame(double seconds = 1.0 / 60.0)
    {
        clock += seconds;
        host->Frame();
        Expect(!host->LastFrameStats().mispredicted,
               "a frame Prepare called unchanged draws the same as the frame shown");
        Expect(!host->LastFrameStats().mislaid, "a layout kept from an earlier one is what a new one gives");
    }
    void Explore()
    {
        Feed("presentation", "presentation-game");
        Feed("gameplay", "gameplay-explore");
        Feed("combat", "combat-explore");
        Feed("vitals", "vitals");
        Feed("worldInfo", "world-info");
        Feed("contextAction", "context-door");
        Feed("landCommands", "land-commands-idle");
        Frame();
        Frame();
    }
    bool Sent(const std::string &command) const
    {
        return ::Sent(commands, command);
    }
    std::string Last() const
    {
        return commands.empty() ? std::string() : commands.back();
    }
};
