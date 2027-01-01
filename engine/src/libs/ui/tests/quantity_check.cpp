// Host check: the quantity control's targets (−, + and «Все») stay inside the control and beside each other on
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

// The controls `model` draws at `width` dp, their targets checked; `narrowest`: the least width of one so far.
size_t Check(Host &host, const std::string &model, int width, float &narrowest)
{
    Rml::ElementList controls;
    Rml::GetContext(0)->GetRootElement()->QuerySelectorAll(controls, "c-quantity");
    for (Rml::Element *control : controls)
    {
        const std::string where = model + " at " + std::to_string(width) + " dp, " + control->GetId();
        const Box place = BoxOf(control, Rml::BoxArea::Content);
        Rml::ElementList targets;
        control->QuerySelectorAll(targets, ".key, .all");
        Expect(targets.size() >= 2, where + ": the control has its − and +");
        std::vector<Box> boxes;
        for (Rml::Element *target : targets)
        {
            const Box box = BoxOf(target, Rml::BoxArea::Border);
            const std::string what = where + ": '" + target->GetClassNames() + "' " + Text(box);
            const float least = target->IsClassSet("key") ? 52.0f : 48.0f;
            narrowest = std::min(narrowest, box.right - box.left);
            Expect(box.left >= place.left - kRounding && box.right <= place.right + kRounding &&
                       box.top >= place.top - kRounding && box.bottom <= place.bottom + kRounding,
                   what + " leaves its place " + Text(place));
            Expect(box.bottom - box.top >= least - kRounding && box.right - box.left >= least - kRounding,
                   what + " is a finger's target, " + std::to_string(int(least)) + " dp both ways");
            for (const Box &other : boxes)
                Expect(box.left >= other.right - kRounding || box.right <= other.left + kRounding ||
                           box.top >= other.bottom - kRounding || box.bottom <= other.top + kRounding,
                       what + " lies on " + Text(other));
            boxes.push_back(box);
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

// The application's files and one page that is only `body`.
class BodyPage final : public FileSource
{
  public:
    BodyPage(FileSource &pack, std::string body) : pack_(pack), body_(std::move(body))
    {
    }
    bool Read(const std::string &path, std::vector<uint8_t> &out) override
    {
        if (path.find("body.rml") == std::string::npos)
            return pack_.Read(path, out);
        const std::string page = "<rml><head><link type=\"text/rcss\" href=\"kit.rcss\"/><style>body { font-family: "
                                 "Lato; width: 100%; height: 100%; }</style>"
                                 "</head><body>" +
                                 body_ + "</body></rml>";
        out.assign(page.begin(), page.end());
        return true;
    }

  private:
    FileSource &pack_;
    std::string body_;
};

// A deal over what both sides hold shows what our side will hold with it: the number follows the key's sign, the word
// over it says the deal, and an end with nothing to move takes no tap.
void Deals(FileSource &pack)
{
    struct Case
    {
        const char *what;
        int origin, value, max;
        const char *word, *number, *face;
        bool less_dim, more_dim;
    };
    // An end stands where it does whatever is held: a deal's two ends and their place do not change from row to row.
    for (const Case &at : {Case{"nothing set", 116, 116, 137, "Hold", "116", "", false, false},
                           Case{"one sold", 116, 115, 137, "Sell 1", "115", "less", false, false},
                           Case{"all bought", 116, 137, 137, "Buy 21", "137", "more", false, true},
                           Case{"all sold, nothing to buy", 116, 0, 116, "Sell 116", "0", "less", true, true},
                           Case{"nothing held", 0, 0, 137, "Hold", "0", "", true, false}})
    {
        Json props = {
            {"value", at.value},   {"min", 0},           {"max", at.max},   {"zones", true},  {"origin", at.origin},
            {"lessLabel", "Sell"}, {"moreLabel", "Buy"}, {"label", "Hold"}, {"summary", "-"}, {"all", true}};
        BodyPage files(pack, "<c-quantity id=\"amount\" props='" + props.dump() + "'/>");
        NoBackend backend;
        double clock = 0.0;
        std::string error;
        std::unique_ptr<Host> host = Host::Create(CheckConfig(files, backend, clock), &error);
        Expect(host && host->LoadDocument("body.rml"), "the amount alone loads: " + error);
        if (!host)
            return;
        for (int i = 0; i < 3; ++i)
        {
            clock += 1.0 / 60.0;
            host->Frame();
        }
        Rml::Element *root = Rml::GetContext(0)->GetRootElement();
        const auto part = [&](const char *selector) { return root->QuerySelector(selector); };
        const std::string what = std::string("a deal, ") + at.what + ": ";
        Rml::Element *face = part("c-quantity .face"), *word = part("c-quantity .cap"),
                     *number = part("c-quantity .num"), *less = part("c-quantity .all.less"),
                     *more = part("c-quantity .all.more");
        Expect(face && word && number && less && more, what + "the control is drawn");
        if (!face || !word || !number || !less || !more)
            return;
        ExpectEqual(word->GetInnerRML(), at.word, what + "the word");
        ExpectEqual(number->GetInnerRML(), at.number, what + "the number");
        ExpectEqual(face->GetAttribute<Rml::String>("data-value", ""), at.number, what + "what the keypad starts from");
        Expect(face->IsClassSet("less") == (std::string(at.face) == "less") &&
                   face->IsClassSet("more") == (std::string(at.face) == "more"),
               what + "the colour of the deal");
        Expect(less->IsClassSet("dim") == at.less_dim && less->HasAttribute("data-disabled") == at.less_dim,
               what + "the end that sells");
        Expect(more->IsClassSet("dim") == at.more_dim && more->HasAttribute("data-disabled") == at.more_dim,
               what + "the end that buys");
    }
}

// A game's five categories beside two prices are all in sight on the narrowest phone, each a finger's target.
void Categories(FileSource &pack)
{
    Json filters = Json::array(), cols = Json::array();
    for (int k = 0; k < 5; ++k)
        filters.push_back({{"label", "Category"}, {"icon", "chest"}, {"selected", k == 0}});
    for (const char *label : {"Hold", "Shop", "Verkauf", "Kaufen"})
        cols.push_back({{"icon", ""}, {"iconTone", ""}, {"label", label}, {"sort", ""}, {"sortable", true}});
    const Json row = {
        {"id", "a"}, {"name", "Musket"}, {"image", {{"kind", "item"}}}, {"cells", {"20", "4", "1670", "340"}}};
    BodyPage files(pack, "<c-trade-list id=\"goods\" dock=\"1\" dense=\"1\" filters='" + filters.dump() + "' cols='" +
                             cols.dump() + "' rows='" + Json::array({row}).dump() + "'/>");
    for (const int width : {640, 700, 701, 760, 761, 780, 915})
    {
        NoBackend backend;
        double clock = 0.0;
        Config config = CheckConfig(files, backend, clock);
        config.width = width;
        config.height = 360;
        std::string error;
        std::unique_ptr<Host> host = Host::Create(config, &error);
        Expect(host && host->LoadDocument("body.rml"), "the list alone loads: " + error);
        if (!host)
            return;
        for (int i = 0; i < 4; ++i)
        {
            clock += 1.0 / 60.0;
            host->Frame();
        }
        Rml::Element *root = Rml::GetContext(0)->GetRootElement();
        Rml::ElementList chips;
        root->QuerySelectorAll(chips, "c-trade-list .tl-chip");
        const std::string where = "five categories at " + std::to_string(width) + " dp: ";
        Rml::Element *strip = root->QuerySelector("c-trade-list .tl-chips");
        Expect(strip && chips.size() == 5, where + "all are drawn");
        if (!strip)
            return;
        const Box place = BoxOf(strip, Rml::BoxArea::Border);
        for (Rml::Element *chip : chips)
        {
            const Box box = BoxOf(chip, Rml::BoxArea::Border);
            Expect(box.left >= place.left - kRounding && box.right <= place.right + kRounding,
                   where + Text(box) + " is out of sight of " + Text(place));
            Expect(box.right - box.left >= 48.0f - kRounding, where + Text(box) + " is a finger's target");
        }
    }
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
    Deals(*files);
    Categories(*files);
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
    std::printf("quantity: the keys fit their place on every screen; the narrowest is %.1f dp\n", narrowest);
    return 0;
}
