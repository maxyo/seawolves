// Host check: the quantity control's steps («−−− −− − + ++ +++») stay inside the control and beside each other on
// every screen that draws one, at the widths of common phones. The whole runtime lays the application's pack out for
// each recorded model that shows an amount; no GL context, no game data.
#include "../tools/script_game.h"
#include "fakes.h"
#include "storm_ui/ui.h"

#include <RmlUi/Core.h>

#include <cstdio>
#include <map>
#include <set>

using namespace storm::ui;
namespace fs = std::filesystem;

namespace
{
constexpr float kRounding = 0.5f; // layout rounds to whole pixels; density 1: pixels are dp

struct Box
{
    float left, right, top, bottom;
};

Box BoxOf(Rml::Element *element, Rml::BoxArea area)
{
    const Rml::Vector2f at = element->GetAbsoluteOffset(area), size = element->GetBox().GetSize(area);
    return {at.x, at.x + size.x, at.y, at.y + size.y};
}

std::string Text(const Box &box)
{
    char text[80];
    std::snprintf(text, sizeof(text), "%.1f..%.1f x %.1f..%.1f", box.left, box.right, box.top, box.bottom);
    return text;
}

// The controls `model` draws at `width` dp, their steps checked; `narrowest`: the least width of a step so far.
size_t Check(Host &host, const std::string &model, int width, float &narrowest)
{
    Rml::ElementList controls;
    Rml::GetContext(0)->GetRootElement()->QuerySelectorAll(controls, "c-quantity");
    for (Rml::Element *control : controls)
    {
        const std::string where = model + " at " + std::to_string(width) + " dp, " + control->GetId();
        const Box place = BoxOf(control, Rml::BoxArea::Content);
        Rml::ElementList steps;
        control->QuerySelectorAll(steps, ".step");
        Expect(!steps.empty(), where + ": the control has steps");
        float end = place.left;
        for (Rml::Element *step : steps)
        {
            const Box box = BoxOf(step, Rml::BoxArea::Border);
            narrowest = std::min(narrowest, box.right - box.left);
            Expect(box.left >= end - kRounding && box.right <= place.right + kRounding,
                   where + ": step '" + step->GetInnerRML() + "' " + Text(box) + " leaves its place " + Text(place) +
                       " or lies on the step before it (ends at " + std::to_string(end) + ")");
            Expect(box.bottom - box.top >= 48.0f - kRounding && box.right - box.left >= 48.0f - kRounding,
                   where + ": a step is a finger's target, 48 dp both ways: " + Text(box));
            end = box.right;
        }
        // The control itself inside every box that clips it.
        for (Rml::Element *parent = control->GetParentNode(); parent; parent = parent->GetParentNode())
            if (parent->GetComputedValues().overflow_x() != Rml::Style::Overflow::Visible)
            {
                const Box clip = BoxOf(parent, Rml::BoxArea::Padding);
                Expect(place.left >= clip.left - kRounding && place.right <= clip.right + kRounding,
                       where + ": " + Text(place) + " is cut by <" + parent->GetTagName() + " class=\"" +
                           parent->GetClassNames() + "\"> " + Text(clip));
            }
    }
    return controls.size();
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: storm_ui_quantity_unit <tests/models> <app-pack>\n");
        return 2;
    }
    const fs::path models = argv[1];
    std::unique_ptr<FileSource> files = DirectoryFiles(argv[2]);
    std::map<std::string, InterfaceModel> recorded; // by file; the states of the engine's own screens do not parse
    for (const fs::directory_entry &entry : fs::directory_iterator(models))
        if (InterfaceModel model; ParseInterfaceModel(Read(entry.path()), model, nullptr))
            recorded[entry.path().stem().string()] = std::move(model);
    std::set<std::string> screens;
    float narrowest = 1e9f;
    for (const int width : {780, 800, 853, 915})
        for (auto at = recorded.begin(); at != recorded.end();)
        {
            const auto &[name, model] = *at;
            NoBackend backend;
            double clock = 0.0;
            Config config = CheckConfig(*files, backend, clock);
            config.width = width;
            config.height = 400;
            std::string error;
            std::unique_ptr<Host> host = Host::Create(config, &error);
            Expect(host != nullptr, "the runtime starts: " + error);
            if (!host)
                return 1;
            host->SetScriptScreens(ScriptGame::Get().Screens(), &ScriptGame::Get().Port());
            host->ExpectInterface();
            host->SetInterface(model);
            for (int i = 0; i < 12; ++i)
            {
                clock += 1.0 / 60.0;
                host->Frame();
            }
            if (Check(*host, name, width, narrowest))
            {
                screens.insert(model.screen);
                ++at;
            }
            else
                at = recorded.erase(at); // no amount on it: not laid out at the other widths
        }
    // The screens with an amount: one missing is one this check no longer reaches.
    for (const char *screen :
         {"alchemy", "cannons", "colonycapture", "contraband", "goodstransfer", "hirecrew", "itemsbox", "itemstrade",
          "repair", "ship", "shipyard", "storage", "store", "transfer_main"})
        Expect(screens.contains(screen), std::string("an amount is drawn on ") + screen);
    if (failures)
    {
        std::fprintf(stderr, "%d quantity check(s) failed\n", failures);
        return 1;
    }
    std::printf("quantity: the steps fit their place on every screen; the narrowest is %.1f dp\n", narrowest);
    return 0;
}
