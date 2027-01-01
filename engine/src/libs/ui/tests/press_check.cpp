// Host checks for the press behaviour with the whole runtime (a renderer that draws
// nothing, the synthetic pack tests/pack plus one row component and a real font, so text
// is measured): a long press on a row whose title was cut to fit opens the tooltip with
// the full text and sends nothing; on a row whose title fits it is a plain press, also
// when it fits only stepped down to its min-size. The
// panzoom behaviour (c-map-view) reports taps in the picture's units through pan and zoom. A full-screen
// game video (state channel "video") hides the screen and passes every touch to the game.
// A tap on what is not laid out yet waits for its first frame: a document tapped before it was
// drawn, an interface the game opens (ExpectInterface) before its model arrived, and a tap
// made while the game is in no gameplay mode (title load, scene change): the next interface
// gets it, gameplay drops it.
// No GL context, no game data.
#include "../tools/script_game.h"
#include "fakes.h"
#include "storm_ui/host_tools.h"
#include "storm_ui/ui.h"

#include <algorithm>
#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Transform.h>
#include <RmlUi/Core/TransformPrimitive.h>

#include <nlohmann/json.hpp>
#include "../src/components.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <unistd.h>

using namespace storm::ui;
using Json = nlohmann::json;
namespace fs = std::filesystem;

static int probe_ticks = 0;
static bool probe_active = true;

// A second independent owner must keep running after press/reveal/columns finish.
class TickProbe final : public Behavior
{
    void Rebuilt(ComponentElement &self) override
    {
        self.RequestTicks(*this, probe_active);
    }
    void Tick(ComponentElement &self, double) override
    {
        ++probe_ticks;
        if (!probe_active)
            self.RequestTicks(*this, false);
    }
};
static std::unique_ptr<Behavior> MakeTickProbe()
{
    return std::make_unique<TickProbe>();
}

// The pack's header row (six sections, the title, the free room) at 24 screen densities: the title's box is shrunk to
// fit it, and the fractional edges leave float error in its width (313.99997 for 314 px).
static std::string TitlesInHeaders()
{
    std::string rows;
    for (int i = 0; i < 24; ++i)
    {
        const float ratio = 1.0f + 0.05f * static_cast<float>(i);
        const auto px = [&](float dp) { return std::to_string(dp * ratio) + "px"; };
        rows += "<div style=\"position: absolute; left: 0; top: 390dp; width: " + px(600) +
                "; height: 5dp; box-sizing: border-box; display: flex; gap: " + px(6) + "; padding: 0 " + px(12) +
                " 0 " + px(2) + "; font-size: " + px(21) + ";\"><div style=\"flex: 0 0 auto; width: " + px(48) +
                ";\"/><div style=\"flex: 0 0 auto; display: flex;\">";
        for (int section = 0; section < 6; ++section)
            rows += "<div style=\"width: " + px(46) + ";\"/>";
        rows += "</div><div style=\"display: flex; gap: " + px(10) + "; min-width: 0; flex: 0 1 auto; padding: 0 " +
                px(8) + " 0 " + px(4) +
                ";\"><ui-clamp class=\"boxed\" style=\"flex: 0 1 auto; min-width: 0;\" lines=\"2\" min-size=\"6\" "
                "text=\"Relations\"/></div><div style=\"flex: 1 1 0; min-width: 0;\"/></div>";
    }
    return rows;
}

// The row, label, toast, pan-zoom, menu, header, hold-to-confirm and column components of the press checks.
static void AddRowComponents(Json &components)
{
    components["components"].push_back(Json::parse(R"({
        "tag": "c-row", "behaviors": ["press"],
        "props": {"title": {"type": "text", "default": ""}, "hold": {"type": "bool", "default": false}, "tip": {"type": "text", "default": ""}},
        "constants": {"holdMode": "tooltip"},
        "template": "<ui-clamp lines=\"2\" text=\"{{title}}\" style=\"display: block; width: 100%;\"/>"})"));
    // A one-line label that fits only when stepped down (ui-clamp min-size), and the same label
    // without a step-down: cut, so its long press is the tooltip.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-fit", "behaviors": ["press"],
        "props": {"title": {"type": "text", "default": ""}, "least": {"type": "int", "default": 0}, "hold": {"type": "bool", "default": false}, "tip": {"type": "text", "default": ""}},
        "constants": {"holdMode": "tooltip"},
        "template": "<ui-clamp lines=\"1\" min-size=\"{{least}}\" text=\"{{title}}\" style=\"display: block; width: 100%; white-space: nowrap;\"/>"})"));
    // The toast the host shows: it comes in and goes out with an animation (as the pack's C-Notice).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-notice", "behaviors": ["toast"],
        "props": {"text": {"type": "text", "default": ""}, "variant": {"type": "text", "default": ""}, "place": {"type": "text", "default": ""},
                  "tone": {"type": "text", "default": ""}, "compact": {"type": "bool", "default": false}, "leaving": {"type": "bool", "default": false}},
        "template": "<div data-toast=\"toast\" style=\"height: 30dp;\">{{text}}</div>"})"));
    components["components"].push_back(Json::parse(R"({
        "tag": "c-pz", "behaviors": ["panzoom"],
        "props": {"base": {"type": "json", "default": [1000, 500], "shape": ["number"]}, "view": {"type": "json", "default": [], "shape": ["number"]},
                  "markers": {"type": "json", "default": [], "shape": [{"id": "text", "x": "number", "y": "number", "target": "bool"}]},
                  "home": {"type": "text", "default": ""}, "focus": {"type": "text", "default": ""}, "cover": {"type": "int", "default": 0}, "points": {"type": "bool", "default": true}},
        "template": "<div data-panzoom=\"1\" data-points?=\"{{points}}\" style=\"position: absolute; left: 0; top: 0; right: 0; bottom: 0;\"><div data-plane=\"1\" style=\"position: absolute;\"></div><div data-zoom=\"in\" style=\"position: absolute; right: 0; top: 0; width: 40dp; height: 40dp;\"></div></div>"})"));
    // The pause menu's screen component, reduced to its «Продолжить» (id "resume") as a row.
    components["components"].push_back(Json::parse(R"({
        "tag": "s-game-menu",
        "props": {"hero": {"type": "text", "default": ""}, "line": {"type": "text", "default": ""},
                  "front": {"type": "json", "default": {}, "shape": {
                      "main": [{"id": "text", "label": "text", "variant": "text", "icon": "text", "disabled": "bool", "reason": "text", "busy": "bool"}],
                      "pairs": [{"id": "text", "label": "text", "variant": "text", "disabled": "bool", "reason": "text", "busy": "bool", "hold": "bool"}],
                      "rare": [{"id": "text", "label": "text", "variant": "text", "disabled": "bool", "reason": "text", "busy": "bool"}]}},
                  "confirm": {"type": "json", "default": null, "shape": {"$null": {"preset": "text", "title": "text", "text": "text", "yes": "text", "no": "text"}}}, "extras": {"type": "json", "default": [], "shape": {}}},
        "template": "<div style=\"font-family: LatoLatin;\"><c-row id=\"resume\" style=\"display: block; position: absolute; left: 0; top: 0; width: 200dp; height: 48dp;\" title=\"Resume\"/></div>"})"));
    // Icon-only table headers: tap sorts, long press explains without sorting.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-head", "behaviors": ["press", "columns", "reveal"], "constants": {"pressRoot": false},
        "props": {"show": {"type": "bool", "default": true}},
        "template": "<div t-if=\"show\" data-action=\"sort\" data-value=\"2\" data-tip=\"Buy price\" style=\"width: 60dp; height: 40dp;\">icon</div><div data-action=\"\" data-tip=\"Our stock\" style=\"width: 60dp; height: 40dp;\">icon</div>"})"));
    // A hold-to-confirm part (C-Setting's «Очистить»): a hold sends, an early release shakes it.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-confirm", "behaviors": ["press"], "constants": {"pressRoot": false},
        "template": "<div id=\"confirm-part\" data-action=\"clear\" data-hold=\"\" style=\"display: block; width: 100dp; height: 48dp;\"></div>"})"));
    // A card that takes the class `roomy` (four times wider) when its text is cut in its own width (C-HeroCard).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-roomy", "behaviors": ["fit"],
        "props": {"text": {"type": "text", "default": ""}},
        "template": "<div>{{text}}</div>"})"));
    // Column sizing must preserve the design minimum even when the headers are tiny icons.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-cols", "behaviors": ["press", "columns", "reveal", "tick-probe"], "constants": {"colMin": 56},
        "template": "<div data-columns-head=\"\" style=\"display: flex;\"><div style=\"flex: 1 1 0;\"></div><div id=\"h0\" data-col=\"0\" style=\"min-width: 56dp; min-height: 44dp; display: flex; align-items: flex-start;\"><span>x</span></div><div id=\"h1\" data-col=\"1\" style=\"min-width: 56dp; min-height: 44dp; display: flex; align-items: flex-start;\"><span>x</span></div></div><div data-columns-body=\"\" style=\"height: 30dp; overflow-y: auto;\"><div style=\"display: flex;\"><div style=\"flex: 1 1 0;\"></div><div id=\"v0\" data-col=\"0\" style=\"min-width: 56dp; display: flex; align-items: flex-start;\"><span>1</span></div><div id=\"v1\" data-col=\"1\" style=\"min-width: 56dp; display: flex; align-items: flex-start;\"><span>2</span></div></div><div style=\"height: 100dp;\"></div></div>"})"));
}

// The documents the row checks load: broken marks, the overlay, the rows and the column layouts.
static void WriteRowDocuments(const fs::path &pack)
{
    // A broken component (an unknown tag) and an icon not in the pack, under the pack's rule for the
    // inline marks (base.rcss: `.ui-debug .ui-error`, the stripes).
    Write(pack / "marks.rml",
          "<rml><head><style>body { width: 100%; height: 100%; } .ui-unknown { display: block; }"
          " .ui-debug .ui-error { min-width: 24dp; min-height: 24dp; }</style></head>"
          "<body><c-nope id=\"broken\"/><ui-icon id=\"lost\" name=\"nothing-here\" size=\"24\"/></body></rml>");
    // Icons of colours, sizes, fades and shadows never drawn before, one-colour, with an accent and full-colour.
    Write(pack / "icons.rml",
          "<rml><head><style>body { width: 100%; height: 100%; } ui-icon { display: block; }</style></head><body>"
          "<ui-icon name=\"close\" size=\"24\" style=\"color: #ff0000;\"/>"
          "<ui-icon name=\"close\" size=\"31\" style=\"color: #00ff00; opacity: 0.4;\"/>"
          "<ui-icon name=\"back\" size=\"17\" style=\"color: #0000ff; opacity: 0.7; icon-shadow: #000000 0dp 1dp "
          "1dp;\"/><ui-icon name=\"potion\" size=\"40\"/><ui-icon name=\"c-ruby\" size=\"20\"/></body></rml>");
    Write(pack / "overlay.rml",
          "<rml><head><style>body { font-family: LatoLatin; width: 100%; height: 100%; pointer-events: none; z-index: "
          "1000; } #tooltip { display: none; } #tooltip.open { display: block; position: absolute; } #toasts { "
          "position: absolute; left: 0; right: 0; top: 0; display: flex; flex-direction: column; } @keyframes in { "
          "from { opacity: 0; } to { opacity: 1; } } @keyframes out { from { opacity: 1; max-height: 30dp; } to { "
          "opacity: 0; max-height: 0dp; } } c-notice { display: block; width: 100%; animation: 0.18s cubic-out in; } "
          "c-notice [data-toast] { display: block; pointer-events: auto; } c-notice.leaving { opacity: 0; max-height: "
          "0dp; animation: 0.22s cubic-out out; }</style></head><body><div id=\"tooltip\"></div><div "
          "id=\"toasts\"></div></body></rml>");
    Write(
        pack / "rows.rml",
        "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; } c-row { "
        "display: block; position: absolute; left: 0; width: 200dp; height: 48dp; } c-fit { display: block; "
        "position: absolute; left: 0; width: 72dp; height: 40dp; }</style></head><body><c-cols id=\"columns\" "
        "style=\"display: block; position: absolute; left: 220dp; top: 100dp; width: 160dp; height: "
        "100dp;\"/><c-head id=\"headers\" style=\"display: flex; position: absolute; left: 220dp; top: 0; width: "
        "120dp; height: 40dp;\"/><c-row id=\"short\" style=\"top: 0;\" hold=\"1\" title=\"Short\"/><c-row "
        "id=\"long\" style=\"top: 100dp;\" hold=\"1\" title=\"A reply far too long to fit in two lines of a narrow "
        "column, so it is cut and ends in an ellipsis\"/><c-row id=\"double\" style=\"left: 400dp; top: 100dp;\" "
        "hold=\"1\" title=\"Hohenzollern-Sigmaringen-Haigerloch\"/><c-fit id=\"fit\" style=\"top: 200dp;\" hold=\"1\" "
        "least=\"11\" title=\"Mannschaft\"/><c-fit id=\"cut\" style=\"top: 300dp;\" hold=\"1\" "
        "title=\"Mannschaft\"/><c-pz id=\"pz\" style=\"display: block; position: absolute; left: 400dp; top: 200dp; "
        "width: 400dp; height: 200dp;\"/><c-confirm id=\"confirm\" style=\"display: block; position: absolute; left: "
        "600dp; top: 0; width: 100dp; height: 48dp;\"/><div id=\"fill-box\" style=\"position: absolute; left: 700dp; "
        "top: 60dp; width: 90dp; height: 50dp; line-height: 20dp;\"><ui-clamp id=\"fill\" lines=\"fill\" "
        "style=\"display: "
        "block; height: 100%;\" text=\"a text of far more words than the lines its low box has room "
        "for\"/></div><div style=\"position: absolute; left: 700dp; top: 20dp; width: 90dp; "
        "display: flex; line-height: 20dp;\"><ui-clamp id=\"caption\" lines=\"2\" natural=\"2\" "
        "text=\"Num-ber\"/></div><div style=\"position: absolute; left: 500dp; top: 20dp; display: flex; "
        "font-size: 20.95px;\"><ui-clamp id=\"fraction\" lines=\"2\" min-size=\"6\" "
        "text=\"Character\"/></div><div style=\"position: absolute; left: 500dp; top: 50dp; width: 180dp; display: "
        "flex;\"><div id=\"late-box\" style=\"display: flex; flex: 0 1 auto; min-width: 0; width: 0;\"><ui-clamp "
        "id=\"late\" style=\"flex: 0 1 auto; min-width: 0;\" lines=\"2\" natural=\"1\" min-size=\"6\" "
        "text=\"The pillage\"/></div></div>" +
            TitlesInHeaders() + "</body></rml>");
    Write(pack / "roomy.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16px; line-height: 20px; width: 100%; height: "
          "100%; } c-roomy { display: block; position: absolute; left: 0; top: 0; width: 100px; height: 60px; "
          "overflow: hidden; } c-roomy.roomy { width: 400px; }</style></head><body><c-roomy id=\"roomy\" "
          "text=\"one two\"/></body></rml>");
    Write(pack / "columns-only.rml",
          "<rml><head><style>body { font-family: LatoLatin; width: 100%; height: 100%; }</style></head>"
          "<body><div style=\"display: flex; width: 100%;\"><c-cols id=\"columns\" style=\"display: block; flex: 1 1 "
          "0; min-width: 0; height: 100dp;\"/>"
          "<div id=\"sibling\" style=\"width: 80px; height: 100dp; flex: 0 0 80px;\"/></div></body></rml>");
    Write(pack / "columns-auto.rml", "<rml><head><style>body { font-family: LatoLatin; width: 100%; height: 100%; "
                                     "}</style></head><body><c-cols id=\"columns\" style=\"display: block; width: "
                                     "60%;\"/><div id=\"following\" style=\"height: 32px;\"/></body></rml>");
}

// The store-like components: the list with its deal, a screen passing the deal on, a sized box.
static void AddStoreComponents(Json &components)
{
    // A store-like component: a list of 20 rows, the deal's amount, its total and the buy button.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-store",
        "props": {"rows": {"type": "json", "default": [], "shape": [{"id": "text", "name": "text", "held": "int", "sel": "bool"}]}, "amount": {"type": "int", "default": 0}, "total": {"type": "text", "default": ""}},
        "template": "<div id=\"list\"><t-for each=\"rows\" as=\"r\"><div class=\"row{{ r.sel ? ' sel' : '' }}\" data-value=\"{{r.id}}\"><span class=\"name\">{{r.name}}</span><span class=\"held\">{{r.held}}</span></div></t-for></div><div id=\"amount\">{{amount}}</div><div id=\"total\">{{total}}</div><c-row id=\"buy\" title=\"{{total}}\" style=\"display: block; width: 200dp; height: 48dp;\"/>"})"));
    // A screen that passes its deal on: the amount goes to the store whole, the label is its own text.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-outer",
        "props": {"deal": {"type": "json", "default": null, "shape": {"$null": {"amount": "int", "total": "text"}}}, "rows": {"type": "json", "default": [], "shape": [{"id": "text", "name": "text", "held": "int", "sel": "bool"}]}, "label": {"type": "text", "default": ""}},
        "template": "<div class=\"label\">{{label}}</div><t-if test=\"deal\"><c-store id=\"inner\" rows=\"{{ json(rows) }}\" props=\"{{ json(deal) }}\"/></t-if>"})"));
    // Rows with identity: each row's element lives while its key does; a scrolling box inside it.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-keyed", "behaviors": ["press"],
        "props": {"rows": {"type": "json", "default": [], "shape": [{"key": "text", "name": "text"}]}},
        "template": "<div id=\"keyed\"><t-for each=\"rows\" as=\"r\" key=\"r.key\"><div class=\"krow\" data-action=\"row\" data-value=\"{{r.key}}\" style=\"display: block; height: 40dp;\"><div class=\"kbox\" style=\"display: block; height: 30dp; overflow-y: scroll;\"><div style=\"display: block; height: 200dp;\">{{r.name}}</div></div></div></t-for></div>"})"));
    // constants.boxSize: the size prop is the box (an icon measured without formatting its content).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-sized", "constants": {"boxSize": "size"},
        "props": {"size": {"type": "int", "default": 24}},
        "template": "<div style=\"display: inline-block; width: 10dp; height: 10dp;\"></div>"})"));
}

// The sliders and the list whose open row reveals its amount, with their documents.
static void AddSliders(const fs::path &pack, Json &components)
{
    // A slider (behaviour range): the template places the knob at the value.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-slide", "behaviors": ["range"],
        "props": {"value": {"type": "int", "default": 0}, "min": {"type": "int", "default": 0}, "max": {"type": "int", "default": 100},
                  "active": {"type": "bool", "default": false}},
        "template": "<div data-range=\"value\" style=\"position: absolute; left: 100dp; top: 100dp; width: 400dp; height: 40dp;\"><div id=\"knob\" data-range-knob=\"\" style=\"position: absolute; left: {{ (value - min) / (max - min) * 100 }}%; top: 0; width: 0; height: 40dp;\"></div></div>"})"));
    Write(pack / "slide.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: "
                              "400dp; }</style></head><body>"
                              "<c-slide id=\"coarse\" max=\"4\"/></body></rml>");
    // A slider that shows its value and, above the middle, a mark: a drag move runs only what reads the value.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-live-slide", "behaviors": ["range"],
        "props": {"value": {"type": "int", "default": 0}, "min": {"type": "int", "default": 0}, "max": {"type": "int", "default": 100},
                  "active": {"type": "bool", "default": false}},
        "template": "<div><div data-range=\"value\" style=\"position: absolute; left: 100dp; top: 100dp; width: 400dp; height: 40dp;\"><div id=\"live-knob\" data-range-knob=\"\" style=\"position: absolute; left: {{value}}%; top: 0; width: 0; height: 40dp;\"></div></div><div id=\"live-num\">{{value}}</div><t-if test=\"value > 50\"><div id=\"live-high\">high</div></t-if></div>"})"));
    Write(pack / "live-slide.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                                   "height: 400dp; }</style></head><body>"
                                   "<c-live-slide id=\"live\" value=\"10\"/></body></rml>");
    // A deal's slider: the origin (what is held) in the middle, each half going its way to the floor and the ceiling.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-deal-slide", "behaviors": ["range"],
        "props": {"value": {"type": "int", "default": 0}, "min": {"type": "int", "default": 0}, "max": {"type": "int", "default": 100},
                  "zones": {"type": "bool", "default": false}, "origin": {"type": "int", "default": 0},
                  "floor": {"type": "json", "default": null, "shape": {"$null": "int"}},
                  "ceiling": {"type": "json", "default": null, "shape": {"$null": "int"}},
                  "active": {"type": "bool", "default": false}},
        "template": "<div data-range=\"value\" style=\"position: absolute; left: 100dp; top: 100dp; width: 400dp; height: 40dp;\"><div id=\"deal-knob\" data-range-knob=\"\" style=\"position: absolute; left: {{ along(value, min, max, floor, ceiling, zones ? origin : null) * 100 }}%; top: 0; width: 0; height: 40dp;\"></div></div>"})"));
    // held 40 of 0…140, of which the purse allows 100 and all 40 may be sold
    Write(pack / "deal-slide.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
          "height: 400dp; }</style></head><body><c-deal-slide id=\"deal\" value=\"40\" max=\"140\" "
          "zones=\"1\" origin=\"40\" ceiling=\"100\"/></body></rml>");
    // nothing to sell: held 40 is the least, and the most
    Write(pack / "deal-slide-one-way.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
          "height: 400dp; }</style></head><body><c-deal-slide id=\"deal\" value=\"40\" "
          "max=\"140\" zones=\"1\" origin=\"40\" floor=\"40\" ceiling=\"100\"/></body></rml>");
    // The slider on a page that scrolls vertically (a settings page).
    Write(pack / "slide-list.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                                   "height: 400dp; }</style></head><body>"
                                   "<div id=\"page\" style=\"display: block; position: absolute; left: 0; top: 0; "
                                   "width: 800dp; height: 300dp; overflow-y: auto;\">"
                                   "<div style=\"display: block; position: relative; height: 1000dp;\"><c-slide "
                                   "id=\"listed-slide\" max=\"4\"/></div></div></body></rml>");
    Write(pack / "slide-fine.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                                   "height: 400dp; }</style></head><body>"
                                   "<c-slide id=\"fine\" max=\"4000\"/></body></rml>");
    // The two ends of an amount (press, data-repeat): − and + with the strides of a hold, a + without an amount of its
    // own, and the number, which asks the keypad (data-ask).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-ends", "behaviors": ["press"], "constants": {"pressRoot": false},
        "props": {"value": {"type": "int", "default": 0}, "min": {"type": "int", "default": 0}, "max": {"type": "int", "default": 100},
                  "ceiling": {"type": "json", "default": null, "shape": {"$null": "int"}}},
        "template": "<div data-action=\"change\" data-step=\"-1\" data-repeat=\"1,10,100\" data-disabled?=\"{{ value <= min }}\" data-reason=\"least\" style=\"position: absolute; left: 0; top: 0; width: 60dp; height: 60dp;\"></div><div data-action=\"change\" data-ask=\"\" data-value=\"{{ value }}\" style=\"position: absolute; left: 60dp; top: 0; width: 80dp; height: 60dp;\">{{value}}</div><div id=\"ends-plus\" data-action=\"change\" data-step=\"1\" data-repeat=\"1,10,100\" data-disabled?=\"{{ value >= or(ceiling, max) }}\" data-reason=\"most\" style=\"position: absolute; left: 140dp; top: 0; width: 60dp; height: 60dp;\"></div><div data-action=\"inc\" data-repeat=\"\" style=\"position: absolute; left: 240dp; top: 0; width: 60dp; height: 60dp;\"></div>"})"));
    Write(pack / "ends.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: "
                             "400dp; }</style></head><body><div id=\"ends-page\" style=\"display: block; position: "
                             "absolute; left: 0; top: 0; width: 800dp; height: 300dp; overflow-y: auto;\"><div "
                             "style=\"display: block; position: relative; height: 1000dp;\"><c-ends id=\"ends\" "
                             "value=\"5\" max=\"2000\" ceiling=\"1234\"/></div></div></body></rml>");
    // A note that is a button only while its text is cut.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-cut-note", "behaviors": ["press"], "constants": {"pressCut": true},
        "props": {"text": {"type": "text", "default": ""}},
        "template": "<ui-clamp style=\"display: block;\" lines=\"1\" text=\"{{text}}\"/>"})"));
    Write(pack / "cut-notes.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; } c-cut-note "
          "{ display: block; width: 200dp; height: 60dp; }</style></head><body><c-cut-note id=\"whole\" text=\"In "
          "order\"/><c-cut-note id=\"cut\" text=\"A text far too long for the one line it is given here\"/>"
          "</body></rml>");
    // The amount two components deep, as the trade screen passes its deal on (screen, list, amount).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-ends-list", "props": {"deal": {"type": "json", "default": null, "shape": {"$null": {"value": "int", "max": "int"}}}},
        "template": "<div><c-ends id=\"deep-ends\" props=\"{{ json(deal) }}\"/></div>"})"));
    components["components"].push_back(Json::parse(R"({
        "tag": "c-ends-screen", "props": {"dock": {"type": "json", "default": null, "shape": {"$null": {"deal": {"value": "int", "max": "int"}}}}},
        "template": "<div><c-ends-list deal=\"{{ json(dock.deal) }}\"/></div>"})"));
    Write(pack / "deep-ends.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                                  "height: 400dp; }</style></head><body><c-ends-screen id=\"deep\" "
                                  "dock='{\"deal\": {\"value\": 0, \"max\": 21}}'/></body></rml>");
    // A list whose open row shows its amount under itself (C-TradeList): behaviour reveal.
    components["components"].push_back(Json::parse(R"({
        "tag": "c-open-list", "behaviors": ["reveal"],
        "props": {"open": {"type": "int", "default": -1}, "amount": {"type": "int", "default": 0}},
        "template": "<div id=\"olist\" style=\"position: absolute; left: 0; top: 0; width: 400dp; height: 200dp; overflow-y: auto;\"><t-for each=\"range(20)\" as=\"r\"><t-if test=\"r == open\"><div data-reveal=\"{{r}}\" style=\"display: block; height: 108dp;\">{{r}} {{amount}}</div><t-else/><div style=\"display: block; height: 48dp;\">{{r}}</div></t-if></t-for></div>"})"));
    Write(pack / "open-list.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; }"
          " .scroll-fade { position: absolute; left: 0; right: 0; height: 26dp; display: none; } .scroll-below > "
          ".scroll-fade { display: block; }"
          "</style></head><body><c-open-list id=\"opener\"/></body></rml>");
    // A row of tabs that scrolls sideways (C-TradeList's filters).
    components["components"].push_back(Json::parse(R"({
        "tag": "c-side-row", "behaviors": ["reveal"], "props": {"chosen": {"type": "int", "default": 0}},
        "template": "<div id=\"side\" style=\"display: flex; flex-direction: row; width: 400dp; height: 48dp; overflow-x: auto; overflow-y: hidden;\"><t-for each=\"range(10)\" as=\"r\"><div data-reveal?=\"{{ r == chosen ? str(r) : '' }}\" style=\"flex: 0 0 auto; width: 100dp; height: 40dp;\">{{r}}</div></t-for></div>"})"));
    Write(pack / "side-row.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                                 "height: 400dp; }</style></head><body><c-side-row id=\"sider\"/></body></rml>");
    // Text on a painted sheet.
    Write(pack / "sheet.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; }"
          " .scroll-fade { position: absolute; left: 0; right: 0; height: 26dp; }</style></head><body>"
          "<div style=\"position: absolute; left: 20dp; top: 20dp; width: 400dp; height: 200dp;\"><ui-paper "
          "style=\"display: block; position: absolute; left: 0; top: 0; right: 0; bottom: 0;\"/><div id=\"page\" "
          "style=\"display: block; height: 200dp; overflow-y: auto;\"><div style=\"display: block; height: "
          "600dp;\">text</div></div></div></body></rml>");
}

// The store, the bar of layout boundaries and the screen that passes its deal on.
static void WriteStoreDocuments(const fs::path &pack)
{
    Json rows = Json::array();
    for (int i = 0; i < 20; ++i)
        rows.push_back({{"id", i}, {"name", "Goods " + std::to_string(i)}, {"held", i * 10}, {"sel", i == 3}});
    Write(pack / "store.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; "
          "}</style></head><body><c-store id=\"store\" amount=\"1\" total=\"Buy 1\" rows='" +
              rows.dump() + "'/><div style=\"display: flex;\"><c-sized id=\"sized\" size=\"20\"/></div></body></rml>");
    Write(pack / "keyed.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                              "height: 400dp; }</style></head><body><c-keyed id=\"keyed-list\" "
                              "rows='[{\"key\": \"a\", \"name\": \"A\"}, {\"key\": \"b\", \"name\": \"B\"}, "
                              "{\"key\": \"c\", \"name\": \"C\"}]'/></body></rml>");
    Write(pack / "bar.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; "
          "}</style></head><body><div id=\"bar\" rmlui-layout-boundary=\"\" style=\"display: flex; flex-direction: "
          "row; width: 800dp; height: 40dp;\"><div id=\"stat\" rmlui-layout-boundary=\"\" style=\"flex: 0 0 "
          "auto;\">189</div><div id=\"rest\" style=\"flex: 1 1 0;\">rest</div>"
          // a figure under its caption, as the header's: a boundary that alone fills the row its box is in
          "<div id=\"labelled\" rmlui-layout-boundary=\"\" style=\"display: flex; flex-direction: column; align-items: "
          "flex-end; flex: 0 0 auto;\"><div>Hold</div><div style=\"display: flex; flex-direction: row; align-items: "
          "center;\"><div id=\"figure\" rmlui-layout-boundary=\"\" style=\"white-space: nowrap;\">0 / 5 "
          "000</div></div></div>"
          "</div></body></rml>");
    Write(pack / "outer.rml", "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; "
                              "height: 400dp; }</style></head><body><c-outer id=\"outer\" label=\"Store\" "
                              "deal='{\"amount\": 1, \"total\": \"Buy 1\"}' rows='" +
                                  rows.dump() + "'/></body></rml>");
}

// The dialogue panel and the growing dialogue sheet.
static void WriteDialogueDocuments(const fs::path &pack)
{
    // The dialogue panel's layout (C-DialoguePanel): the speech box stops 44 dp above the
    // bottom for the «Дальше ›» line, the replies (data-reserve) reach the bottom and take that
    // line's place on the final page.
    Write(pack / "pages.rml",
          "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; } .panel { "
          "position: absolute; left: 0; top: 0; width: 400dp; height: 200dp; } ui-pages { display: block; position: "
          "absolute; left: 0; top: 0; right: 0; bottom: 44dp; line-height: 26dp; white-space: nowrap; overflow: "
          "hidden; } .replies { position: absolute; left: 0; right: 0; bottom: 0; } .replies c-row { display: block; "
          "height: 48dp; } ui-pages.more ~ .replies { visibility: hidden; pointer-events: none; } .next { position: "
          "absolute; right: 0; bottom: 0; width: 80dp; height: 44dp; } ui-pages.last ~ .next { display: none; "
          "}</style></head><body><div class=\"panel\"><ui-pages text=\"Welcome aboard, captain! The yard has timber, "
          "pitch and canvas in plenty, and my men have been idle since the storm. What will it be today?\" page=\"0\" "
          "mode=\"paged\"/><div class=\"replies\" data-reserve=\"1\"><c-row id=\"reply\" title=\"Repair my "
          "ship\"/><c-row id=\"leave\" title=\"Goodbye\"/></div><c-row id=\"next\" class=\"next\" "
          "title=\"Next\"/></div></body></rml>");
    // The dialogue sheet (s-dialogue): it grows (data-grow) up to its max-height before the
    // speech pages; here 200 dp high in a 400 dp screen, at most 88 % (352 dp).
    const std::string sheet =
        "<rml><head><style>body { font-family: LatoLatin; font-size: 16dp; width: 800dp; height: 400dp; } .sheet { "
        "position: absolute; left: 0; bottom: 0; width: 400dp; height: 200dp; max-height: 88%; } ui-pages { display: "
        "block; position: absolute; left: 0; top: 0; right: 0; bottom: 44dp; line-height: 26dp; white-space: nowrap; "
        "overflow: hidden; } .replies { position: absolute; left: 0; right: 0; bottom: 0; } .replies c-row { display: "
        "block; height: 48dp; } ui-pages.more ~ .replies { visibility: hidden; pointer-events: none; } .next { "
        "position: absolute; right: 0; bottom: 0; width: 80dp; height: 44dp; } ui-pages.last ~ .next { display: none; "
        "}</style></head><body><div class=\"sheet\" data-grow=\"1\"><ui-pages text=\"TEXT\" page=\"0\" "
        "mode=\"paged\"/><div class=\"replies\" data-reserve=\"1\"><c-row id=\"reply\" title=\"Repair my "
        "ship\"/><c-row id=\"leave\" title=\"Goodbye\"/></div><c-row id=\"next\" class=\"next\" "
        "title=\"Next\"/></div></body></rml>";
    const auto with = [&](const std::string &text) {
        std::string doc = sheet;
        doc.replace(doc.find("TEXT"), 4, text);
        return doc;
    };
    const std::string greeting =
        "Welcome aboard, captain! The yard has timber, pitch and canvas in plenty, and my men have been idle since "
        "the storm. We can mend the hull, change the sails and rigging, or sell you a sloop or a brig that "
        "stand at the pier. What will it be today?";
    Write(pack / "grow.rml", with(greeting));
    std::string story;
    for (int i = 0; i < 8; ++i)
        story += greeting + " ";
    Write(pack / "grow-long.rml", with(story));
    // Ten replies that may take half of the sheet, or what the speech leaves of it, and scroll in that.
    std::string many = with("Welcome aboard, captain!");
    std::string rows;
    for (int i = 0; i < 10; ++i)
        rows += "<c-row title=\"Reply\"/>";
    const std::string open = "<div class=\"replies\" data-reserve=\"1\">";
    many.replace(many.find(open), open.size(), "<div class=\"replies\" id=\"replies\" data-reserve=\"0.5\">" + rows);
    many.replace(many.find("bottom: 0; } .replies c-row"), 11, "bottom: 0; overflow-y: auto; }");
    Write(pack / "grow-many.rml", many);
}

// The test pack with one more component: a row like C-ListRow (title cut to two lines,
// long press = tooltip) and an overlay document with the tooltip layer.
static fs::path MakePack(const fs::path &base, const fs::path &font)
{
    const fs::path pack = CopyPack(base, "press", font);
    Json manifest = Json::parse(Read(pack / "pack.json"));
    manifest["overlay"] = "overlay.rml";
    Write(pack / "pack.json", manifest.dump());
    Json components = Json::parse(Read(pack / "components.json"));
    AddRowComponents(components);
    Write(pack / "components.json", components.dump());
    WriteRowDocuments(pack);
    AddStoreComponents(components);
    AddSliders(pack, components);
    Write(pack / "components.json", components.dump());
    WriteStoreDocuments(pack);
    WriteDialogueDocuments(pack);
    return pack;
}

// The runtime under test and what it reported. One host for all the steps: each goes on from the state the step
// before left (the document loaded, the clock, the last clicks).
struct PressRun
{
    fs::path tests_; // the fixtures' tests/pack: ../states and ../models beside it
    fs::path pack;
    std::unique_ptr<FileSource> files;
    NoBackend backend;
    std::vector<std::string> clicks;
    int sounds = 0; // the interface clicks a press start asked for (Action screen "sound")
    double clock = 0.0;
    Config config;
    std::vector<std::pair<LogLevel, std::string>> logged;
    std::string error;
    std::vector<std::string> asked_faces; // the languages the system was asked a font for
    std::unique_ptr<Host> host;

    // False (reported) when the runtime does not start.
    bool Start(const char *tests, const char *font)
    {
        tests_ = tests;
        pack = MakePack(tests, font);
        files = DirectoryFiles(pack.string());
        config.files = files.get();
        config.backend = &backend;
        config.width = 800;
        config.height = 400;
        config.clock = [this] { return clock; };
        config.on_log = [this](LogLevel level, const std::string &line) { logged.emplace_back(level, line); };
        config.on_action = [this](const Action &action) {
            if (action.screen == "sound")
            {
                ++sounds;
                return;
            }
            clicks.push_back(action.node + " " + action.verb + (action.value.empty() ? "" : " " + action.value));
        };
        config.system_face = [this](const std::string &tag) {
            asked_faces.push_back(tag);
            return tag == "ko" ? SystemFace{} : SystemFace{(pack / "font.ttf").string(), 0};
        };
        host = Host::Create(config, &error);
        Expect(host != nullptr, "the runtime starts: " + error);
        if (!host)
            return false;
        Expect(host->LoadDocument("rows.rml"), "the rows document loads");
        return true;
    }
    void Frames(double seconds)
    {
        for (double t = 0.0; t < seconds; t += 1.0 / 60.0)
        {
            clock += 1.0 / 60.0;
            host->Frame();
        }
    }
    void Hold(float y, float x = 100)
    {
        clicks.clear();
        host->Touch(TouchPhase::Down, 1, x, y);
        Frames(1.0);
        host->Touch(TouchPhase::Up, 1, x, y);
        Frames(0.1);
    }
    void Tap(float x, float y)
    {
        clicks.clear();
        host->Touch(TouchPhase::Down, 1, x, y);
        host->Touch(TouchPhase::Up, 1, x, y);
        Frames(0.05);
    }
    static Rml::Element *Tooltip()
    {
        Rml::Context *context = Rml::GetContext("storm-ui");
        for (int i = 0; context && i < context->GetNumDocuments(); ++i)
            if (auto *tip = context->GetDocument(i)->GetElementById("tooltip"))
                return tip;
        return nullptr;
    }
    // Every Prepare in [from, to) s asks for a frame at once.
    bool Drawing(double from, double to)
    {
        bool all = true;
        for (double t = from; t < to; t += 1.0 / 60.0)
        {
            double next = 1.0;
            all = host->Prepare(next) && next == 0.0 && all;
            host->Frame();
            clock += 1.0 / 60.0;
        }
        return all;
    }
    bool WasLogged(LogLevel level, const std::string &line) const
    {
        return std::find(logged.begin(), logged.end(), std::make_pair(level, line)) != logged.end();
    }

    // A second tick owner keeps running after press, reveal and columns finish.
    void TickOwners()
    {
        const int before_release = probe_ticks;
        host->Touch(TouchPhase::Down, 1, 230, 110);
        host->Touch(TouchPhase::Up, 1, 230, 110);
        Frames(0.1);
        Expect(probe_ticks >= before_release + 5, "press release and column completion cannot stop another tick owner");
        probe_active = false;
        Frames(0.05);
        const int stopped = probe_ticks;
        Frames(0.05);
        Expect(probe_ticks == stopped, "the last tick owner stops independently");
    }

    // A hold released early sends nothing; icon columns keep their minimum and align.
    void HeldParts()
    {
        {
            Rml::Element *part = nullptr;
            Rml::Context *context = Rml::GetContext("storm-ui");
            for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                if (Rml::Element *found = context->GetDocument(i)->GetElementById("confirm-part"))
                    part = found;
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, 640, 20);
            Frames(0.2);
            host->Touch(TouchPhase::Up, 1, 640, 20);
            Frames(0.05);
            Expect(part && clicks.empty() && part->IsClassSet("shake"),
                   "a hold released early sends nothing and shakes its part");
            Frames(1.0);
            Expect(part && !part->IsClassSet("shake"), "the shake ends");
            Hold(20, 640);
            Expect(clicks.size() == 1 && clicks[0] == "confirm clear",
                   "a full hold sends: " + (clicks.empty() ? std::string() : clicks[0]));
        }
        {
            Rml::Element *table = nullptr;
            Rml::Context *context = Rml::GetContext("storm-ui");
            for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                if (Rml::Element *found = context->GetDocument(i)->GetElementById("columns"))
                    table = found;
            const auto column = [table](const char *id) {
                return table ? table->QuerySelector(std::string("#") + id) : nullptr;
            };
            for (const auto &[head, value] : {std::pair{"h0", "v0"}, std::pair{"h1", "v1"}})
            {
                Rml::Element *h = column(head), *v = column(value);
                Expect(h && v && h->GetBox().GetSize(Rml::BoxArea::Border).x >= 56.f &&
                           h->GetBox().GetSize(Rml::BoxArea::Border).y >= 44.f &&
                           std::abs(h->GetBox().GetSize(Rml::BoxArea::Border).x -
                                    v->GetBox().GetSize(Rml::BoxArea::Border).x) < 0.01f &&
                           std::abs(h->GetAbsoluteLeft() - v->GetAbsoluteLeft()) < 0.01f,
                       "icon columns retain 56dp minimum and aligned numeric cells");
            }
        }
        Expect(host->LoadDocument("columns-only.rml"), "isolated columns document loads without unrelated text clamps");
        Frames(0.2);
    }

    void Resize()
    {
        // Resize the same mounted component: pixel measurements must not survive a
        // viewport/density change, and shrinking must release the old larger minima.
        {
            Rml::Context *context = Rml::GetContext("storm-ui");
            Rml::Element *table = nullptr;
            for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                if (Rml::Element *found = context->GetDocument(i)->GetElementById("columns"))
                    table = found;
            Expect(table != nullptr, "resize keeps the mounted columns fixture");
            if (table)
            {
                table->SetProperty("width", "60%");
                Rml::Element *original_head = table->QuerySelector("#h0");
                const auto check = [&](int width, int height, float density) {
                    host->Resize(width, height, density);
                    host->Frame();
                    Expect(table->QuerySelector("#h0") == original_head, "resize preserves column element identity");
                    Rml::Element *sibling = table->GetParentNode()->QuerySelector("#sibling");
                    Expect(sibling && std::abs(sibling->GetClientWidth() - 80.f) < 0.01f &&
                               std::abs(table->GetClientWidth() + 80.f - table->GetParentNode()->GetClientWidth()) <
                                   0.01f &&
                               std::abs(sibling->GetAbsoluteLeft() - table->GetAbsoluteLeft() -
                                        table->GetBox().GetSize(Rml::BoxArea::Border).x) < 0.01f,
                           "column relayout preserves flex allocation and the sibling box");
                    Rml::Element *head = table->QuerySelector("[data-columns-head]");
                    Rml::Element *body = table->QuerySelector("[data-columns-body]");
                    Expect(head && body && std::abs(head->GetClientWidth() - body->GetClientWidth()) < 0.01f,
                           "resized header matches current scrolling body viewport");
                    for (const auto &[h_id, v_id] : {std::pair{"h0", "v0"}, std::pair{"h1", "v1"}})
                    {
                        Rml::Element *h = table->QuerySelector(std::string("#") + h_id);
                        Rml::Element *v = table->QuerySelector(std::string("#") + v_id);
                        Expect(h && v &&
                                   std::abs(h->GetBox().GetSize(Rml::BoxArea::Border).x - 56.f * density) < 0.01f &&
                                   std::abs(h->GetAbsoluteLeft() - v->GetAbsoluteLeft()) < 0.01f,
                               "live resize remeasures 56dp columns and keeps header/body alignment");
                    }
                };
                check(1280, 720, 1.5f);
                check(780, 360, 1.f);
                check(1280, 720, 1.5f);
                check(1280, 720, 1.f); // density-only, unchanged pixel viewport
                // Natural text can exceed the minimum too: a density-only shrink must
                // not measure the previous frame's larger glyphs and retain that width.
                Rml::Element *value = table->QuerySelector("#v0");
                value->GetChild(0)->SetInnerRML("123456789012345");
                table->SetProperty("height", "100px");
                table->SetProperty("width", "500px");
                Frames(0.1);
                for (float density : {1.5f, 1.f})
                {
                    host->Resize(1280, 720, density);
                    host->Frame();
                    const float natural = value->GetChild(0)->GetBox().GetSize(Rml::BoxArea::Border).x;
                    Expect(natural > 56.f * density &&
                               std::abs(value->GetBox().GetSize(Rml::BoxArea::Border).x - std::ceil(natural)) < 0.01f,
                           "density-only resize remeasures current natural glyph width");
                }
                const float widest = value->GetBox().GetSize(Rml::BoxArea::Border).x;
                value->GetChild(0)->SetInnerRML("1");
                Frames(0.1);
                Expect(std::abs(value->GetBox().GetSize(Rml::BoxArea::Border).x - widest) < 0.01f,
                       "shorter figures of the same table do not move its columns");
                // A column the width of the screen hides takes no part: the others are measured without it.
                for (const char *hidden : {"#h1", "#v1"})
                {
                    table->QuerySelector(hidden)->SetProperty("display", "none");
                    table->QuerySelector(hidden)->SetInnerRML("<span>9</span>"); // never laid out, without a box
                }
                value->GetChild(0)->SetInnerRML("12345678901234567890");
                Frames(0.1);
                Rml::Element *caption = table->QuerySelector("#h0");
                Expect(value->GetBox().GetSize(Rml::BoxArea::Border).x > widest + 1.f &&
                           std::abs(caption->GetBox().GetSize(Rml::BoxArea::Border).x -
                                    value->GetBox().GetSize(Rml::BoxArea::Border).x) < 0.01f &&
                           std::abs(caption->GetAbsoluteLeft() - value->GetAbsoluteLeft()) < 0.01f,
                       "beside a hidden column a caption stays over its figures");
                host->Resize(800, 400, 1.f);
                table->SetProperty("width", "160dp");
                table->SetProperty("height", "100dp");
                Frames(0.2);
            }
        }
        Expect(host->LoadDocument("columns-auto.rml"), "automatic-height columns document loads");
        Frames(0.2);
    }

    // A row title that fits (stepped down or not) is a plain press; a cut one opens the tooltip.
    void RowLabels()
    {
        for (float density : {1.5f, 1.f})
        {
            host->Resize(800, 400, density);
            host->Frame();
            Rml::Element *table = nullptr, *following = nullptr;
            auto *context = Rml::GetContext("storm-ui");
            for (int i = 0; i < context->GetNumDocuments(); ++i)
            {
                if (auto *found = context->GetDocument(i)->GetElementById("columns"))
                    table = found;
                if (auto *found = context->GetDocument(i)->GetElementById("following"))
                    following = found;
            }
            Expect(table && following &&
                       std::abs(following->GetAbsoluteTop() - table->GetAbsoluteTop() -
                                table->GetBox().GetSize(Rml::BoxArea::Border).y) < 0.01f,
                   "automatic-height column relayout keeps the following sibling in normal flow on its first frame");
        }
        host->Resize(800, 400, 1.f);
        Expect(host->LoadDocument("rows.rml"), "rows document returns after isolated resize checks");
        Frames(0.2);
        Hold(124);
        Expect(clicks.empty(), "a long press on a cut title opens its tooltip and sends nothing");
        Hold(24);
        Expect(clicks.size() == 1 && clicks[0] == "short click", "a long press on a title that fits is a plain press");
        Hold(220, 30);
        Expect(clicks.size() == 1 && clicks[0] == "fit click",
               "the same label with min-size steps down and fits: a plain press");
        Hold(320, 30);
        Expect(clicks.empty(), "a label too wide for its box without a step-down is cut (tooltip)");
        // A word too wide for a line breaks after a hyphen inside it, drawn as two lines in the box.
        Hold(124, 500);
        Expect(clicks.size() == 1 && clicks[0] == "double click", "a hyphenated word wraps at its hyphens, not cut");
        Rml::Element *double_name = nullptr;
        auto *context = Rml::GetContext("storm-ui");
        for (int i = 0; i < context->GetNumDocuments() && !double_name; ++i)
            if (Rml::Element *row = context->GetDocument(i)->GetElementById("double"))
                double_name = row->QuerySelector("ui-clamp");
        Expect(double_name && double_name->GetScrollWidth() <= double_name->GetClientWidth() + 0.5f &&
                   double_name->GetScrollHeight() <= double_name->GetParentNode()->GetClientHeight() + 0.5f,
               "the break inside the word is drawn: the name stays in its box");
        // natural="2": the width asked for keeps a hyphenated word whole.
        Rml::Element *caption = nullptr;
        for (int i = 0; i < context->GetNumDocuments() && !caption; ++i)
            caption = context->GetDocument(i)->GetElementById("caption");
        Expect(caption && caption->GetClientHeight() > 0.0f &&
                   caption->GetClientHeight() < 1.5f * caption->GetLineHeight(),
               "a caption of one hyphenated word stands on one line");
        // A font size with a fraction (21 dp at 1.95): the box is as wide as the text drawn, so the text stays whole.
        Rml::Element *fraction = nullptr;
        for (int i = 0; i < context->GetNumDocuments() && !fraction; ++i)
            fraction = context->GetDocument(i)->GetElementById("fraction");
        Expect(fraction && fraction->GetInnerRML() == "Character" && fraction->GetComputedValues().font_size() > 20.9f,
               "a text at a size of 20.95 px keeps its size and its letters: " +
                   (fraction
                        ? fraction->GetInnerRML() + " at " + std::to_string(fraction->GetComputedValues().font_size())
                        : std::string("none")));
        // natural="1" in a row box as wide as its content (the header's title): shown with no room first, whole once it
        // has room.
        Rml::Element *late = nullptr;
        for (int i = 0; i < context->GetNumDocuments() && !late; ++i)
            late = context->GetDocument(i)->GetElementById("late");
        if (Expect(late != nullptr, "a title in a box of its content's width"); !late)
            return;
        late->GetParentNode()->SetProperty("width", "auto");
        Frames(0.2);
        Expect(late->GetInnerRML() == "The pillage" && late->GetClientHeight() < 1.5f * late->GetLineHeight(),
               "a title that had no room is whole on one line once it has: '" + late->GetInnerRML() + "', " +
                   std::to_string(late->GetClientWidth()) + " px wide");
        Rml::ElementList boxed;
        for (int i = 0; i < context->GetNumDocuments(); ++i)
            context->GetDocument(i)->GetElementsByClassName(boxed, "boxed");
        const auto whole = [](Rml::Element *text) {
            return text->GetInnerRML() == "Relations" && text->GetComputedValues().font_size() > 20.9f;
        };
        Expect(boxed.size() == 24 && std::all_of(boxed.begin(), boxed.end(), whole),
               "a title in a box shrunk to fit it stays whole at every density (" +
                   std::to_string(std::count_if(boxed.begin(), boxed.end(), whole)) + " of " +
                   std::to_string(boxed.size()) + ")");
        // lines="fill": the whole lines the box has room for, more once it grows, none where not one fits.
        Rml::Element *box = nullptr;
        for (int i = 0; i < context->GetNumDocuments() && !box; ++i)
            box = context->GetDocument(i)->GetElementById("fill-box");
        Expect(box, "the filled box is there");
        if (!box)
            return;
        const auto shown = [&](const char *height) {
            box->SetProperty("height", height);
            Frames(0.1);
            Rml::Element *text = box->GetElementById("fill");
            Expect(text->GetScrollHeight() <= text->GetClientHeight() + 0.5f,
                   std::string("a filling text stays in ") + height);
            return text->GetInnerRML().size();
        };
        const size_t two = shown("50dp"), three = shown("65dp"), none = shown("12dp");
        Expect(none == 0 && two > 12 && three > two + 5,
               "a filling text has the whole lines of its box: " + std::to_string(two) + " " + std::to_string(three) +
                   " " + std::to_string(none));
        // A line break of the text begins a line where the style draws it; the words after it wrap by their own line.
        Rml::Element *text = box->GetElementById("fill");
        box->SetProperty("width", "160dp");
        text->SetAttribute("text", "Tea.\nYellow-grey corn sold");
        const auto drawn = [&](const char *space, const char *height) {
            text->SetProperty("white-space", space);
            shown(height);
            return text->GetInnerRML();
        };
        Expect(drawn("pre-line", "65dp") == "Tea.\nYellow-grey corn sold",
               "a word after a line break stays whole: " + text->GetInnerRML());
        Expect(drawn("pre-line", "25dp") == "Tea…", "a line break counts as a line: " + text->GetInnerRML());
        Expect(drawn("normal", "65dp") == "Tea. Yellow-grey corn sold",
               "elsewhere it is a space: " + text->GetInnerRML());
        // Spaces around a text (the games' captions have them) are not drawn: they take no part in its fit either.
        text->SetAttribute("text", "  Tea  ");
        Expect(drawn("normal", "50dp") == "Tea",
               "a text is fitted without the spaces around it: '" + text->GetInnerRML() + "'");
    }

    void IconHeaders()
    {
        // Panzoom: the 1000 x 500 picture fills the 400 x 200 viewport (0.4 px per unit).
        Hold(20, 240);
        Expect(clicks.empty(), "holding a sortable icon header explains it without sorting");
        Tap(240, 20);
        Expect(clicks.size() == 1 && clicks[0] == "headers sort 2", "a short tap still sorts the icon header");
        Hold(20, 300);
        Expect(clicks.empty(), "holding a non-sortable icon header sends no action");
        Tap(300, 20);
        Expect(clicks.empty(), "a tooltip-only header has no tap action");
    }

    void TooltipAnchor()
    {
        // A list rebuild can remove the tooltip anchor while the finger is still down.
        for (double held : {0.6, 0.1})
        {
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, 240, 20);
            Frames(held);
            Expect(Tooltip() && Tooltip()->IsClassSet("open") == (held > 0.4), "tooltip opens only after its delay");
            Expect(storm::ui::tools::SetProps(*host, "headers", R"({"show": false})"),
                   "rebuild removes the pressed tooltip anchor");
            Frames(0.6);
            Expect(Tooltip() && !Tooltip()->IsClassSet("open"),
                   "rebuild closes an open tooltip and cancels a pending tooltip");
            host->Touch(TouchPhase::Up, 1, 240, 20);
            Expect(clicks.empty(), "removed tooltip anchor cannot activate on release");
            Expect(storm::ui::tools::SetProps(*host, "headers", R"({"show": true})"),
                   "tooltip anchor can be mounted again");
            Frames(0.1);
        }
        Tap(500, 300);
        Expect(clicks.size() == 1 && clicks[0] == "pz point 250.0,250.0", "a tap reports the picture point under it");
        Tap(780, 220); // the zoom-in part: ×1.6 around the centre, nothing sent
        Expect(clicks.empty(), "the zoom part zooms locally and sends nothing");
        Tap(600, 300);
        Expect(clicks.size() == 1 && clicks[0] == "pz point 500.0,250.0",
               "the centre stays under the centre after zooming");
        clicks.clear();
        host->Touch(TouchPhase::Down, 1, 600, 300);
        host->Touch(TouchPhase::Move, 1, 650, 300);
        host->Touch(TouchPhase::Move, 1, 664, 300);
        host->Touch(TouchPhase::Up, 1, 664, 300);
        Frames(0.05);
        Expect(clicks.empty(), "a drag pans and sends nothing");
        Tap(600, 300);
        Expect(clicks.size() == 1 && clicks[0] == "pz point 400.0,250.0",
               "after a 64 px pan the centre shows a point 100 units left");
    }

    void PanCoast()
    {
        // A quick pan (1200 px/s, a sample every 1/120 s, a frame every second one): the picture
        // follows 1:1 with nothing laid out, then coasts on, frame by frame, to the right edge
        // of the zoomed picture (640 px wide in the 400 px viewport).
        {
            double t = clock;
            float x = 700.0f;
            int layouts = 0, coasting = 0;
            host->Touch(TouchPhase::Down, 1, x, 300, t);
            for (int i = 1; i <= 12; ++i)
            {
                t += 1.0 / 120.0;
                x -= 10.0f;
                host->Touch(TouchPhase::Move, 1, x, 300, t);
                if (i % 2 == 0)
                {
                    clock = t;
                    host->Frame();
                    layouts += i > 2 ? host->LastFrameStats().layout_passes : 0;
                }
            }
            host->Touch(TouchPhase::Up, 1, x, 300, t);
            double next = 1.0;
            while (coasting < 120 && host->Prepare(next) && next == 0.0)
            {
                clock += 1.0 / 60.0;
                host->Frame();
                layouts += host->LastFrameStats().layout_passes;
                ++coasting;
            }
            Expect(layouts == 0, "a pan and its coast lay nothing out (" + std::to_string(layouts) + " layout passes)");
            Expect(coasting >= 3 && coasting < 120,
                   "the released picture coasts on frame by frame and stops (" + std::to_string(coasting) + " frames)");
            Tap(600, 300);
            Expect(clicks.size() == 1 && clicks[0] == "pz point 687.5,250.0",
                   "it came to rest at the right edge of the picture (" +
                       (clicks.empty() ? std::string("-") : clicks[0]) + ")");
        }
    }

    void MapMarkers()
    {
        // A square picture in the 400 x 200 viewport: whole at 0.2 px per unit, over all of it at 0.4.
        const auto props = [&](const char *focus, int cover) {
            Expect(storm::ui::tools::SetProps(*host, "pz",
                                              std::string(R"({"base": [1000, 1000], "home": "ship", "focus": ")") +
                                                  focus + R"(", "cover": )" + std::to_string(cover) +
                                                  R"(, "markers": [{"id": "ship", "x": 500, "y": 500, "target": false},
                                            {"id": "near", "x": 560, "y": 500, "target": true},
                                            {"id": "far", "x": 900, "y": 900, "target": true}]})"),
                   "the map's markers are set");
            Frames(0.1);
        };
        const auto taps = [&](float x, float y, const std::string &answer, const char *what) {
            Tap(x, y);
            Expect(clicks.size() == 1 && clicks[0] == answer,
                   std::string(what) + " (" + (clicks.empty() ? std::string("-") : clicks[0]) + ")");
        };
        props("", 0);
        taps(590, 300, "pz point 475.0,500.0", "the picture opens over the whole view, the home marker in its middle");
        taps(605, 300, "pz marker near", "a tap within a finger's reach of a marker is the marker's");
        taps(600, 326, "pz point 500.0,565.0", "a marker without target takes no tap, one out of reach neither");
        // A sheet over the right half: the marker chosen under it comes to the middle of the free half.
        props("near", 200);
        taps(500, 300, "pz marker near", "a sheet opens: the chosen marker stands in the free part");
        props("far", 200);
        taps(560, 360, "pz marker far", "the chosen marker at the picture's corner comes as far as the picture goes");
        props("far", 0);
        taps(760, 360, "pz marker far", "without the sheet the picture covers the view again");
        // A picture only to look at: a tap on it is nobody's, its markers still answer.
        Expect(storm::ui::tools::SetProps(*host, "pz", R"({"points": false})"), "the picture takes no points");
        Frames(0.1);
        Tap(500, 300);
        Expect(clicks.empty(), "a tap on a picture without points sends nothing");
        taps(760, 360, "pz marker far", "its marker still takes the tap");
    }

    void Video()
    {
        // A full-screen game video (channel "video") hides what the UI shows and gives every touch
        // to the game; the screen comes back as it was when the video ends.
        Expect(host->WantsTouch(100, 24) && host->InterfaceActive(), "a document takes the touches");
        Expect(host->SetState("video", R"({"fullscreen":true})"), "the video state is accepted");
        Frames(0.05);
        Expect(!host->WantsTouch(100, 24) && !host->InterfaceActive() && !host->WantsBack(),
               "during a full-screen video the touches and the back key go to the game");
        Hold(24);
        Expect(clicks.empty(), "nothing of the hidden screen is pressed during the video");
        Expect(host->SetState("video", "null"), "the video end is accepted");
        Frames(0.05);
        Expect(host->WantsTouch(100, 24) && host->InterfaceActive(),
               "after the video the screen takes the touches again");
        Expect(!host->SetState("video", R"({"fullscreen":"yes"})"), "a malformed video state is refused aloud");
    }

    void Toasts()
    {
        // A toast animates in, stays (hud::ToastSeconds: 3 s for a short one), animates out (toastLeave) and goes:
        // frames keep coming while an animation runs, and stop once everything has settled.
        Frames(0.5);
        double delay = 0.0;
        Expect(!host->Prepare(delay) && delay > 0.2, "an idle screen asks for no frame");
        host->Toast("Saved", "ok");
        Expect(Drawing(0.0, 0.15), "the toast's entrance keeps frames coming");
        Frames(0.2);
        Expect(!host->Prepare(delay) && delay > 2.5 && delay < 2.7,
               "a shown toast asks for no frame, only a wake-up when it is due");
        // a finger on it stops its time; lifting it gives back what was left
        Expect(host->WantsTouch(10, 8), "the toast takes a finger");
        host->Touch(TouchPhase::Down, 1, 10, 8);
        Frames(5.0);
        Expect(!host->Prepare(delay) && delay > 3.0,
               "held: no wake-up is due while the finger stays: " + std::to_string(delay));
        host->Touch(TouchPhase::Up, 1, 10, 8);
        Frames(0.05);
        Expect(!host->Prepare(delay) && delay > 2.4 && delay < 2.7,
               "released: the time it had left runs on: " + std::to_string(delay));
        Frames(2.6);
        Expect(Drawing(0.0, 0.18), "its exit keeps frames coming");
        Frames(0.2);
        Expect(!host->Prepare(delay) && delay > 0.2, "after the exit has run the toast is gone and frames stop");
    }

    void Logged()
    {
        // Nothing reaches the screen without a line in the log (Config::on_log: the engine's log files), with where
        // it came from; what is shown as an error is logged as one (error.log).
        Expect(WasLogged(LogLevel::Info, "shown ok (toast): Saved"), "a toast is logged");
        host->Toast("Cannot save", "danger");
        host->Toast("Gone", "warn");
        host->GameMessage("Gold +100", "items", {});
        host->AlertString("press.alert");
        Expect(WasLogged(LogLevel::Error, "shown danger (toast): Cannot save"), "a danger toast is an error line");
        Expect(WasLogged(LogLevel::Warning, "shown warn (toast): Gone"), "a warning toast is a warning line");
        Expect(host->InterfaceActive() &&
                   WasLogged(LogLevel::Info, "held for the HUD (game log over a window): Gold +100") &&
                   !WasLogged(LogLevel::Info, "shown info (game log, opens items): Gold +100"),
               "a game log line written over a game window waits for the HUD: it is not shown over the window");
        Expect(WasLogged(LogLevel::Error, "shown danger (alert press.alert): press.alert"),
               "an alert of a string names its key");
        Frames(8.0);
    }

    void EarlyTap()
    {
        // A document opened by the platform and tapped before any frame laid it out: the tap
        // waits for that layout and then presses what is under it.
        Expect(host->LoadDocument("rows.rml"), "the rows document loads again");
        Tap(100, 24);
        Expect(clicks.size() == 1 && clicks[0] == "short click",
               "a tap before the document's first frame presses it after that frame");
    }

    void DialoguePages()
    {
        // A greeting that fits beside the replies stays on one page: the replies show at once (the
        // pager measures the part of the speech box they cover, not their whole height).
        Expect(host->LoadDocument("pages.rml"), "the paged speech loads");
        Frames(0.2);
        Tap(40, 130);
        Expect(clicks.size() == 1 && clicks[0] == "reply click",
               "a three-line greeting and two replies: one page, the replies answer at once: " +
                   (clicks.empty() ? std::string("nothing") : clicks[0]));
        Tap(360, 180);
        Expect(clicks.size() == 1 && clicks[0] == "leave click",
               "the last reply sits where «Дальше» would be, and it is not there");

        // A greeting too long for the designed sheet beside its replies: the sheet grows and it
        // stays one page; a speech longer than even the tallest sheet pages.
        Expect(host->LoadDocument("grow.rml"), "the growing sheet loads");
        Frames(0.3);
        Tap(40, 330);
        Expect(clicks.size() == 1 && clicks[0] == "reply click",
               "the sheet grew: the greeting and its replies on one page: " +
                   (clicks.empty() ? std::string("nothing") : clicks[0]));
        Expect(host->LoadDocument("grow-long.rml"), "the long speech loads");
        Frames(0.3);
        Tap(360, 380);
        Expect(clicks.size() == 1 && clicks[0] == "next click",
               "a speech beyond the tallest sheet pages: «Дальше» is there");
        Tap(40, 330);
        Expect(clicks.empty(), "… and the replies wait");
        const auto height = [](const char *query) {
            Rml::Context *context = Rml::GetContext("storm-ui");
            for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                if (Rml::Element *found = context->GetDocument(i)->QuerySelector(query))
                    return found->GetBox().GetSize(Rml::BoxArea::Border).y;
            return -1.0f;
        };
        const float page = height(".sheet"); // 88 % of 400 dp holds eleven lines of 26 dp over the 44 dp of «Дальше»
        Expect(page > 200.0f && page < 331.0f && std::fabs(std::remainder(page - 44.0f, 26.0f)) < 1.0f,
               "a page is as tall as its lines, no taller: " + std::to_string(page));
        Expect(host->LoadDocument("grow-many.rml"), "a speech with many replies loads");
        Frames(0.3);
        Expect(std::fabs(height("#replies") - 326.0f) < 1.5f && std::fabs(height(".sheet") - 352.0f) < 1.5f,
               "ten replies take what one line of speech leaves of the tallest sheet, and scroll in it: " +
                   std::to_string(height("#replies")) + " of " + std::to_string(height(".sheet")));
    }

    // A second runtime: taps while the game is between scenes, then one trembling tap.
    bool BetweenScenes()
    {
        host.reset();
        host = Host::Create(config, &error);
        Expect(host != nullptr, "a second runtime starts: " + error);
        if (!host)
            return false;
        // The pause menu is the menus' script screen, its component this pack's reduced one.
        host->SetScriptScreens(ScriptGame::Get().Screens(), &ScriptGame::Get().Port());
        Frames(0.05);
        clicks.clear();
        const fs::path states = fs::path(tests_) / "../states";
        const std::string explore = Read(states / "gameplay-explore.json");
        Json blocked = Json::parse(explore);
        blocked["mode"] = "unknown"; // what the engine publishes while it loads or changes scene
        blocked["blocked"] = "loading";
        blocked["revision"] = 8;
        blocked["capabilities"] = Json::array();

        // Before the game is in any gameplay mode (the title load, a scene change) nothing on the
        // screen can be used: the UI owns the touches and holds them. Gameplay coming next drops them.
        Expect(!host->WantsTouch(700, 350), "before any gameplay state nothing is decided: the game keeps the touches");
        Expect(host->SetState("gameplay", blocked.dump()), "the engine loads (mode unknown, blocked loading)");
        Expect(host->WantsTouch(700, 350), "while the game loads the touches are the UI's");
        Tap(700, 350);
        Frames(0.5);
        Expect(host->SetState("gameplay", explore), "gameplay starts");
        Frames(0.05);
        Expect(clicks.empty() && !host->WantsTouch(700, 350),
               "gameplay drops the held tap and the game gets the touches again");

        // A scene change (no gameplay mode again), then the interface the game opens: a tap made
        // in between waits for it and presses it.
        blocked["revision"] = 9;
        Expect(host->SetState("gameplay", blocked.dump()), "the game leaves gameplay");
        Expect(host->WantsTouch(700, 350), "between scenes the touches are the UI's again");
        Tap(100, 24);
        Frames(0.5);
        Expect(clicks.empty(), "nothing receives the tap between scenes");
        host->ExpectInterface();
        const InterfaceModel first_menu = Load((fs::path(tests_) / "../models").string(), "game-menu.json");
        host->SetInterface(first_menu); // the game menu model arrives after the scene change
        Frames(0.05);
        Expect(clicks.size() == 1 && clicks[0] == " back",
               "the tap made between scenes presses the menu that came next: " +
                   (clicks.empty() ? std::string("nothing") : clicks[0]));
        clicks.clear();
        host->CloseInterface();
        Expect(host->SetState("gameplay", explore), "gameplay again");
        Frames(0.05);

        Expect(!host->WantsTouch(700, 350), "nothing of the UI over the game: its touches go to the game");
        host->ExpectInterface();
        Expect(host->WantsTouch(700, 350) && host->WantsTouch(100, 24),
               "an interface being opened owns every touch at once");
        Tap(100, 24);
        Frames(0.5);
        Expect(clicks.empty(), "the tap waits while the model is still to come");
        const InterfaceModel menu = Load((fs::path(tests_) / "../models").string(), "game-menu.json");
        host->SetInterface(menu); // the game menu model arrives
        Frames(0.05);
        // «Продолжить» resumes through the engine's back (the menus' script).
        Expect(clicks.size() == 1 && clicks[0] == " back", "then the held tap presses the screen's «Продолжить»: " +
                                                               (clicks.empty() ? std::string("nothing") : clicks[0]));
        clicks.clear();
        host->CloseInterface();
        Frames(0.05);
        host->ExpectInterface();
        Tap(100, 24);
        host->CloseInterface();
        Frames(0.05);
        Expect(clicks.empty() && !host->WantsTouch(700, 350),
               "an opening withdrawn before its model drops its held tap and gives the touches back");

        // One tap whose finger trembles (the platform delivers every sample with its time, the
        // historical ones of a batched move too): one press, one click, one action. On a game
        // interface the press start asks for the interface's click; a plain document (the
        // launcher's screens) has none.
        const auto trembling_tap = [&](float x, float y, int samples) {
            clicks.clear();
            sounds = 0;
            double t = clock;
            host->Touch(TouchPhase::Down, 1, x, y, t);
            for (int i = 0; i < samples; ++i)
                host->Touch(TouchPhase::Move, 1, x + float(i % 3), y + float(i % 2), t += 0.004);
            Frames(1.0 / 60.0);
            host->Touch(TouchPhase::Up, 1, x + 1, y, t + 0.004);
            Frames(0.05);
        };
        host->ExpectInterface();
        host->SetInterface(menu); // the game menu opens again
        Frames(0.05);
        trembling_tap(100, 24, 12);
        Expect(sounds == 1 && clicks.size() == 1 && clicks[0] == " back",
               "a tap with 12 move samples on a game interface: one click, one action (" + std::to_string(sounds) +
                   " clicks, " + std::to_string(clicks.size()) + " actions)");
        host->CloseInterface();
        Frames(0.05);
        Expect(host->LoadDocument("rows.rml"), "the rows document loads for the trembling tap");
        Frames(0.05);
        trembling_tap(100, 24, 12);
        Expect(sounds == 0 && clicks.size() == 1 && clicks[0] == "short click",
               "a tap with 12 move samples on a plain document: one action, no click (" +
                   std::to_string(clicks.size()) + " actions)");
        return true;
    }

    void ValueChanges()
    {
        // One value changes, only what shows it changes: a new amount sets the amount's text, the
        // total's text and the button's title (which rebuilds the button), not one of the 20 rows.
        Expect(host->LoadDocument("store.rml"), "the store document loads");
        Frames(0.1);
        {
            Rml::Element *list = nullptr;
            std::vector<Rml::Element *> rows_before;
            const auto rows_of = [&] {
                std::vector<Rml::Element *> rows;
                if (list)
                    for (int i = 0; i < list->GetNumChildren(); ++i)
                        rows.push_back(list->GetChild(i));
                return rows;
            };
            const auto find = [](const char *id) -> Rml::Element * {
                Rml::Context *context = Rml::GetContext("storm-ui");
                for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                    if (Rml::Element *found = context->GetDocument(i)->GetElementById(id))
                        return found;
                return nullptr;
            };
            list = find("list");
            Expect(list && list->GetNumChildren() == 20, "the store lists 20 rows");
            rows_before = rows_of();
            Expect(storm::ui::tools::SetProps(*host, "store", R"({"amount": 2, "total": "Buy 2"})"),
                   "the amount changes");
            clock += 1.0 / 60.0;
            host->Frame();
            const FrameStats changed = host->LastFrameStats();
            Expect(changed.touched > 0 && changed.touched <= 4,
                   "a new amount touches the amount, the total and the button only (" +
                       std::to_string(changed.touched) + " elements)");
            Expect(find("list") == list && rows_of() == rows_before, "the rows are the same elements");
            Json rows = Json::array();
            for (int i = 0; i < 20; ++i)
                rows.push_back({{"id", i},
                                {"name", "Goods " + std::to_string(i)},
                                {"held", i == 3 ? 32 : i * 10},
                                {"sel", i == 3}});
            Expect(storm::ui::tools::SetProps(*host, "store", Json{{"rows", rows}}.dump()), "one row's hold changes");
            clock += 1.0 / 60.0;
            host->Frame();
            const FrameStats row = host->LastFrameStats();
            Expect(row.touched == 1 && rows_of() == rows_before,
                   "one row's figure touches that figure only (" + std::to_string(row.touched) + " elements)");
            // The same values again: the render is the shown one, nothing to draw.
            Expect(storm::ui::tools::SetProps(*host, "store", R"({"amount": 2, "total": "Buy 2"})"),
                   "the same amount again");
            double delay = 0.0;
            clock += 1.0 / 60.0;
            host->Prepare(delay);
            host->Frame();
            Expect(host->LastFrameStats().touched == 0 && host->LastFrameStats().laid_out == 0,
                   "the same values touch and lay out nothing");
            Rml::Element *sized = find("sized");
            Expect(sized && std::abs(sized->GetBox().GetSize(Rml::BoxArea::Border).x - 20.0f) < 0.01f &&
                       std::abs(sized->GetBox().GetSize(Rml::BoxArea::Border).y - 20.0f) < 0.01f,
                   "constants.boxSize makes the size prop the box: 20 x 20");
            Expect(storm::ui::tools::SetProps(*host, "sized", R"({"size": 32})"), "the size changes");
            Frames(0.05);
            Expect(std::abs(sized->GetBox().GetSize(Rml::BoxArea::Border).x - 32.0f) < 0.01f,
                   "… and the box follows: 32");
        }
    }

    void KeyedRows()
    {
        // A keyed list reorders, loses a row and gains one: every row that stays keeps its element, the scroll
        // offset inside it and its pressed part; the one that is new is made, the one that is gone removed.
        Expect(host->LoadDocument("keyed.rml"), "the keyed document loads");
        Frames(0.1);
        Rml::Context *context = Rml::GetContext("storm-ui");
        Rml::Element *list = nullptr;
        for (int i = 0; context && i < context->GetNumDocuments() && !list; ++i)
            list = context->GetDocument(i)->GetElementById("keyed");
        const auto rows = [&] {
            std::map<std::string, Rml::Element *> by_key;
            std::string order;
            for (int i = 0; list && i < list->GetNumChildren(); ++i)
            {
                const std::string key = list->GetChild(i)->GetAttribute<Rml::String>("data-value", "");
                by_key[key] = list->GetChild(i);
                order += key;
            }
            return std::make_pair(by_key, order);
        };
        const auto [before, first_order] = rows();
        Expect(list && first_order == "abc", "the keyed rows are shown in order: " + first_order);
        if (!list || first_order != "abc")
            return;
        Rml::Element *box_a = before.at("a")->GetChild(0);
        box_a->SetScrollTop(25.0f);
        Rml::Element *row_c = before.at("c");
        const Rml::Vector2f at = row_c->GetAbsoluteOffset(Rml::BoxArea::Border) + Rml::Vector2f(5.0f, 5.0f);
        host->Touch(TouchPhase::Down, 1, at.x, at.y, clock);
        Frames(1.0 / 60.0);
        Expect(row_c->IsClassSet("pressed"), "the row under the finger is pressed");
        Expect(storm::ui::tools::SetProps(*host, "keyed-list",
                                          R"({"rows": [{"key": "c", "name": "C"}, {"key": "a", "name": "A2"},
                                                       {"key": "d", "name": "D"}]})"),
               "the rows reorder");
        clock += 1.0 / 60.0;
        host->Frame();
        const FrameStats changed = host->LastFrameStats();
        const auto [after, order] = rows();
        Expect(order == "cad", "the rows follow the new order: " + order);
        Expect(after.count("a") && after.at("a") == before.at("a") && after.count("c") && after.at("c") == row_c,
               "the rows that stay keep their elements");
        Expect(after.count("a") && after.at("a")->GetChild(0) == box_a &&
                   std::abs(box_a->GetScrollTop() - 25.0f) < 0.5f,
               "a kept row keeps the scroll offset inside it (" + std::to_string(box_a->GetScrollTop()) + ")");
        Expect(row_c->IsClassSet("pressed"), "the pressed row stays pressed where it went");
        // c moves, b goes, d comes (its four elements), A2 is the one text that changed.
        Expect(changed.touched <= 7, "the reorder touches what moved, went, came and changed (" +
                                         std::to_string(changed.touched) + " elements)");
        host->Touch(TouchPhase::Up, 1, at.x, at.y, clock);
        Frames(0.5);
    }

    void ContentSizedBoundary()
    {
        // A boundary sized by its contents in a flex row (a header's figure): a text of the same width
        // lays out only it; a wider one changes the row around it, which is laid out again.
        Expect(host->LoadDocument("bar.rml"), "the bar document loads");
        Frames(0.1);
        {
            Rml::Context *context = Rml::GetContext("storm-ui");
            const auto find = [context](const char *id) -> Rml::Element * {
                for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                    if (Rml::Element *found = context->GetDocument(i)->GetElementById(id))
                        return found;
                return nullptr;
            };
            Rml::Element *stat = find("stat"), *rest = find("rest");
            const float narrow = stat ? stat->GetBox().GetSize().x : 0.f,
                        rest_at = rest ? rest->GetAbsoluteLeft() : 0.f;
            Expect(stat && rest && narrow > 0.f, "the bar is laid out");
            if (stat && rest)
            {
                stat->SetInnerRML("WWWWWWW 1 514");
                Frames(0.05);
                Expect(stat->GetBox().GetSize().x > narrow + 10.f && rest->GetAbsoluteLeft() > rest_at + 10.f,
                       "a wider figure widens its box and moves what follows (" +
                           std::to_string(stat->GetBox().GetSize().x) + ")");
                stat->SetInnerRML("189");
                Frames(0.05);
                Expect(std::abs(stat->GetBox().GetSize().x - narrow) < 0.01f &&
                           std::abs(rest->GetAbsoluteLeft() - rest_at) < 0.01f,
                       "back to the first figure: back to the first layout");
            }
            Rml::Element *labelled = find("labelled"), *figure = find("figure");
            Expect(labelled && figure, "the captioned figure is laid out");
            if (labelled && figure)
            {
                const float was = labelled->GetBox().GetSize().x;
                figure->SetInnerRML("1 000 / 5 000");
                Frames(0.05);
                const float right = figure->GetAbsoluteLeft() + figure->GetBox().GetSize().x;
                Expect(labelled->GetBox().GetSize().x > was + 10.f && right < 800.01f,
                       "a wider figure under a caption widens its box too (" + std::to_string(was) + " to " +
                           std::to_string(labelled->GetBox().GetSize().x) + ", ends at " + std::to_string(right) + ")");
            }
        }
    }

    void PassedOnValue()
    {
        // A value a screen only passes on (a drag of the deal's amount): the screen hands the deal to the store as
        // it is, the store touches the amount, the total and the button only.
        Expect(host->LoadDocument("outer.rml"), "the outer document loads");
        Frames(0.1);
        {
            Expect(storm::ui::tools::SetProps(*host, "outer", R"({"deal": {"amount": 2, "total": "Buy 2"}})"),
                   "the deal's amount changes");
            clock += 1.0 / 60.0;
            host->Frame();
            const FrameStats moved = host->LastFrameStats();
            Expect(moved.rebuilds == 3 && moved.touched <= 6 && moved.laid_out <= 30,
                   "a passed-on value: the screen, the store and its button update (" + std::to_string(moved.rebuilds) +
                       " updates), " + std::to_string(moved.touched) + " elements touched, " +
                       std::to_string(moved.laid_out) + " boxes");
            Expect(storm::ui::tools::SetProps(*host, "outer", R"({"label": "Shop"})"), "the screen's own text changes");
            clock += 1.0 / 60.0;
            host->Frame();
            const FrameStats own = host->LastFrameStats();
            Expect(own.rebuilds == 1 && own.touched == 1, "its own text: the screen updates it, the store nothing");
            Expect(storm::ui::tools::SetProps(*host, "outer", R"({"deal": {"amount": 3, "total": "Buy 3"}})"),
                   "the amount after the screen rendered");
            clock += 1.0 / 60.0;
            host->Frame();
            Rml::Context *context = Rml::GetContext("storm-ui");
            Rml::Element *amount = nullptr;
            for (int i = 0; context && i < context->GetNumDocuments() && !amount; ++i)
                amount = context->GetDocument(i)->GetElementById("amount");
            Expect(amount && amount->GetInnerRML() == "3", "the store shows the amount passed on last");
            Expect(storm::ui::tools::SetProps(*host, "outer", R"({"deal": null})"), "the deal closes");
            Frames(0.05);
            amount = nullptr;
            for (int i = 0; context && i < context->GetNumDocuments() && !amount; ++i)
                amount = context->GetDocument(i)->GetElementById("amount");
            Expect(!amount, "a deal whose truth changed renders the screen: the store is gone");
        }
    }

    void SliderKnob()
    {
        // A slider's knob stays under the finger: the value has steps (0…4 over 400 px: 100 px each),
        // the finger has none. The template places the knob at the value; the behaviour moves it on
        // to the finger with a transform and takes that away on release.
        // The live slider: each drag move updates the control once and changes its number and knob only; the
        // middle shows its mark.
        Expect(host->LoadDocument("live-slide.rml"), "the live slider loads");
        Frames(0.1);
        {
            Rml::Context *context = Rml::GetContext("storm-ui");
            const auto find = [context](const char *id) -> Rml::Element * {
                for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                    if (Rml::Element *found = context->GetDocument(i)->GetElementById(id))
                        return found;
                return nullptr;
            };
            // 400 px track at 100..500 (density 1): value 10 at 140, 30 at 220.
            host->Touch(TouchPhase::Down, 1, 140, 120, clock);
            Frames(1.0 / 60.0);
            int renders = 0;
            double worst = 0.0;
            int moves = 0, touched = 0, most_laid_out = 0, most_passes = 0, most_geometry = 0;
            for (float x = 150; x <= 300; x += 10) // values 12 … 50: below the middle
            {
                host->Touch(TouchPhase::Move, 1, x, 120, clock);
                clock += 1.0 / 60.0;
                host->Frame();
                const FrameStats moved = host->LastFrameStats();
                ++moves;
                renders += moved.rebuilds;
                touched += moved.touched;
                most_laid_out = std::max(most_laid_out, moved.laid_out);
                most_passes = std::max(most_passes, moved.layout_passes);
                most_geometry = std::max(most_geometry, moved.geometry);
                worst = std::max(worst, moved.update_ms);
            }
            Rml::Element *num = find("live-num");
            Expect(renders <= moves, "a drag below the middle updates the control at most once a move (" +
                                         std::to_string(renders) + " updates in " + std::to_string(moves) + " moves)");
            Expect(num && num->GetInnerRML() == "50",
                   "the number follows the finger: " + (num ? std::string(num->GetInnerRML()) : std::string("none")));
            // The cost of a move is counted, not timed (a loaded machine stretches milliseconds, not work): two
            // elements changed (the number and the knob), one box pair laid out in one pass, one mesh.
            Expect(touched <= 2 * moves && most_laid_out <= 2 && most_passes <= 1 && most_geometry <= 1,
                   "a drag move changes the number and the knob only: " + std::to_string(touched) +
                       " elements changed in " + std::to_string(moves) + " moves, at most " +
                       std::to_string(most_laid_out) + " boxes in " + std::to_string(most_passes) + " layout passes, " +
                       std::to_string(most_geometry) + " meshes per move");
            std::printf("a drag move's update: worst %.3f ms (reported, not checked)\n", worst);
            host->Touch(TouchPhase::Move, 1, 340, 120, clock); // 60: above the middle
            clock += 1.0 / 60.0;
            host->Frame();
            Expect(host->LastFrameStats().rebuilds == 1 && find("live-high") != nullptr,
                   "crossing the middle updates once: its branch shows");
            host->Touch(TouchPhase::Up, 1, 340, 120, clock);
            Frames(0.05);
            num = find("live-num");
            Expect(num && num->GetInnerRML() == "60", "after the release the render shows the value");
        }

        Expect(host->LoadDocument("slide.rml"), "the slider document loads");
        Frames(0.1);
    }

    // Slider steps and drags of a second slider.
    void SliderSteps()
    {
        {
            const auto find = [](const char *id) -> Rml::Element * {
                Rml::Context *context = Rml::GetContext("storm-ui");
                for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                    if (Rml::Element *found = context->GetDocument(i)->GetElementById(id))
                        return found;
                return nullptr;
            };
            // Where the knob is drawn: its laid-out place plus its transform.
            const auto knob_x = [&]() -> float {
                Rml::Element *knob = find("knob");
                if (!knob)
                    return -1.0f;
                float x = knob->GetAbsoluteOffset(Rml::BoxArea::Border).x;
                if (const Rml::Property *property = knob->GetLocalProperty(Rml::PropertyId::Transform))
                    if (const Rml::TransformPtr transform = property->Get<Rml::TransformPtr>())
                        for (const Rml::TransformPrimitive &primitive : transform->GetPrimitives())
                            if (primitive.type == Rml::TransformPrimitive::TRANSLATEX)
                                x += primitive.translate_x.values[0].number;
                return x;
            };
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, 100, 120);
            Frames(0.05);
            float worst = 0.0f;
            int layouts = 0;
            for (float x = 101.0f; x <= 500.0f; x += 7.0f)
            {
                host->Touch(TouchPhase::Move, 1, x, 120);
                clock += 1.0 / 60.0;
                host->Frame();
                worst = std::max(worst, std::abs(knob_x() - x));
                // A frame in which the value did not change moves the knob without a rebuild or a layout.
                if (host->LastFrameStats().rebuilds == 0)
                    layouts += host->LastFrameStats().layout_passes;
            }
            Expect(worst < 0.01f, "the knob is drawn under the finger in every frame of the drag (worst " +
                                      std::to_string(worst) + " px off)");
            Expect(clicks.size() == 4, "while the value still changes in steps: 4 changes over the drag (" +
                                           std::to_string(clicks.size()) + ")");
            Expect(layouts == 0, "a move between two values lays nothing out");
            host->Touch(TouchPhase::Up, 1, 493, 120);
            Frames(0.05);
            Expect(std::abs(knob_x() - 500.0f) < 0.01f,
                   "released, the knob is at its value (4 of 4: 500 px), not where the finger left it");
        }
    }

    // A deal's slider has what is held in the middle and each way across its half, up to the most that can be given or
    // taken; a way with nothing to go is a half the knob does not enter.
    void DealSlider()
    {
        const auto knob_x = [&]() {
            Rml::Context *context = Rml::GetContext("storm-ui");
            Rml::Element *knob = context->GetDocument(0)->GetElementById("deal-knob");
            float x = knob ? knob->GetAbsoluteOffset(Rml::BoxArea::Border).x : -1.0f;
            if (knob)
                if (const Rml::Property *property = knob->GetLocalProperty(Rml::PropertyId::Transform))
                    if (const Rml::TransformPtr transform = property->Get<Rml::TransformPtr>())
                        for (const Rml::TransformPrimitive &primitive : transform->GetPrimitives())
                            if (primitive.type == Rml::TransformPrimitive::TRANSLATEX)
                                x += primitive.translate_x.values[0].number;
            return x;
        };
        const auto at = [&](float x) {
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, x, 120);
            Frames(0.05);
            host->Touch(TouchPhase::Up, 1, x, 120);
            Frames(0.05);
            return clicks.empty() ? std::string("nothing") : clicks.back();
        };
        Expect(host->LoadDocument("deal-slide.rml"), "the deal slider loads");
        Frames(0.1);
        Expect(std::abs(knob_x() - 300.0f) < 0.01f, "held 40 of 0…140: the knob rests in the middle, not at 40/140");
        ExpectEqual(at(100.0f), "deal commit 0", "the left end is all that can be sold");
        ExpectEqual(at(200.0f), "deal commit 20", "the left half spans 0…40: its middle is 20");
        ExpectEqual(at(400.0f), "deal commit 70", "the right half spans 40…100 (the purse): its middle is 70");
        ExpectEqual(at(500.0f), "deal commit 100", "the right end is the most that can be bought, not the stock's 140");
        Expect(std::abs(knob_x() - 500.0f) < 0.01f, "released at the right end, the knob is drawn there");
        ExpectEqual(at(300.0f), "deal commit 40", "the middle is what is held");

        Expect(host->LoadDocument("deal-slide-one-way.rml"), "the one-way deal slider loads");
        Frames(0.1);
        Expect(std::abs(knob_x() - 300.0f) < 0.01f, "nothing to sell: the knob still rests in the middle");
        ExpectEqual(at(100.0f), "deal commit 40",
                    "nothing to sell: a finger on the left half leaves the amount as held");
        Expect(std::abs(knob_x() - 300.0f) < 0.01f, "nothing to sell: the knob does not enter the left half");
        ExpectEqual(at(500.0f), "deal commit 100", "the right half still goes to the most that can be bought");
    }

    // An amount's − and + (data-repeat): the first unit with the finger, then faster and faster to the limit, not past
    // it; what a swipe, a finger that slides off and a tap on the number do.
    void HeldSteps()
    {
        std::optional<TextRequest> asked;
        config.on_text_request = [&](const TextRequest &request) { asked = request; };
        host.reset();
        host = Host::Create(config, &error);
        Expect(host && host->LoadDocument("ends.rml"), "the amount's ends load: " + error);
        if (!host)
            return;
        Frames(0.1);
        const auto down = [&](float x) {
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, x, 30);
        };
        const auto up = [&](float x) {
            host->Touch(TouchPhase::Up, 1, x, 30);
            Frames(0.05);
        };
        const auto value = [&] { return clicks.empty() ? -1 : std::atoi(clicks.back().substr(12).c_str()); };
        down(170);
        Expect(clicks == std::vector<std::string>{"ends change 6"}, "the first unit is there before the next frame");
        Frames(0.3);
        up(170);
        Expect(clicks.size() == 1, "a tap is one unit, also a slow one (" + std::to_string(clicks.size()) + ")");

        down(170);
        Frames(1.4); // 0.4 s of waiting, 1.0 s of units, one every 80 ms
        const int units = value() - 6;
        Expect(units == int(clicks.size()) && units >= 11 && units <= 15,
               "a hold counts in units first (" + std::to_string(units) + " in 1.4 s)");
        Frames(1.2);
        const int tens = value() - 6 - units;
        Expect(tens >= 90 && tens <= 160, "then in tens (" + std::to_string(tens) + " more)");
        host->Touch(TouchPhase::Move, 1, 185, 45); // the thumb rolls on the button, further than a press may
        Frames(1.2);
        Expect(value() - 6 - units - tens >= 900,
               "then in hundreds, under a thumb that rolls (" + std::to_string(value()) + ")");
        Frames(1.0);
        const size_t reached = clicks.size();
        Expect(value() == 1234, "it stops exactly at the ceiling (" + std::to_string(value()) + ")");
        Frames(1.0);
        Expect(clicks.size() == reached, "and reports nothing more there");
        up(185);
        Expect(clicks.size() == reached && !WasLogged(LogLevel::Info, "UI text toast: most"),
               "lifting the finger there is no refused tap");

        down(30);
        Frames(1.0);
        const int before = value();
        host->Touch(TouchPhase::Move, 1, 30, 150);
        Frames(1.0);
        Expect(before < 1230 && value() == before, "a finger that slides off the button ends the run (" +
                                                       std::to_string(before) + ", then " + std::to_string(value()) +
                                                       ")");
        up(30);
        Expect(value() == before, "and the amount stays where it was");

        down(170);
        for (int i = 1; i <= 10; ++i)
        {
            host->Touch(TouchPhase::Move, 1, 170, 30.0f - 3.0f * float(i));
            Frames(1.0 / 60.0);
        }
        Expect(clicks.size() == 2 && value() == before,
               "a swipe that scrolls the list from the button takes its first unit back (" + std::to_string(value()) +
                   ")");
        up(170);
        Frames(1.0);

        // The page scrolled back: a − or + without an amount of its own.
        Expect(host->LoadDocument("ends.rml"), "the amount's ends load again");
        Frames(0.1);
        down(270);
        Expect(clicks.empty(), "a step that is the game's waits for the finger to lift");
        up(270);
        Expect(clicks == std::vector<std::string>{"ends inc"}, "its tap is one");
        down(270);
        Frames(1.4);
        const size_t each = clicks.size();
        up(270);
        Expect(each >= 6 && each <= 8 && clicks.size() == each,
               "held, it repeats at one pace, and lifting adds none (" + std::to_string(each) + ")");

        Tap(100, 30);
        Expect(asked && asked->numeric && asked->text == "5" && asked->width == 80 && clicks.empty(),
               "a tap on the number asks the keypad, over it, with what it shows");
        if (!asked)
            return;
        host->SubmitText(asked->token, "40", true);
        Frames(0.05);
        Expect(clicks == std::vector<std::string>{"ends change 40"}, "the number typed replaces the one shown");
        for (const auto &[text, accepted] : {std::pair{"7", false}, {"", true}, {"1x", true}})
        {
            Tap(100, 30);
            host->SubmitText(asked->token, text, accepted);
        }
        host->SubmitText(asked->token, "8", true);
        Expect(clicks.empty(), "a keypad put away, an answer that is no number and a second one change nothing");
        Tap(100, 30);
        host->SubmitText(asked->token, "5000", true);
        Expect(clicks == std::vector<std::string>{"ends change 1234"}, "a number too large is the most there is");
        config.on_text_request = nullptr;

        Expect(host->LoadDocument("cut-notes.rml"), "the notes load");
        Frames(0.1);
        clicks.clear();
        Tap(50, 20);
        Expect(clicks.empty(), "a note shown whole has nothing to open");
        Tap(50, 80);
        Expect(clicks == std::vector<std::string>{"cut click"}, "a cut one opens");

        // The game turns a step down at once: the screen's figures go 0, 1, 0 within one frame, and the amount the
        // finger set two components deep goes back too.
        Expect(host->LoadDocument("deep-ends.rml"), "the amount inside a screen's list loads");
        Frames(0.1);
        const auto shown = [] {
            Rml::ElementList numbers;
            Rml::GetContext("storm-ui")->GetRootElement()->QuerySelectorAll(numbers, "[data-ask]");
            return numbers.size() == 1 ? std::string(numbers[0]->GetInnerRML()) : std::string("no number");
        };
        for (const char *turn : {"a step turned down", "and the next one"})
        {
            down(170);
            Expect(clicks == std::vector<std::string>{"deep-ends change 1"}, std::string(turn) + " is offered");
            for (const char *dock :
                 {R"({"dock": {"deal": {"value": 1, "max": 21}}})", R"({"dock": {"deal": {"value": 0, "max": 21}}})"})
                Expect(storm::ui::tools::SetProps(*host, "deep", dock), "the screen is given its figures");
            up(170);
            Expect(shown() == "0", std::string(turn) + " leaves the game's amount (" + shown() + ")");
        }
    }

    void ScrollDirection()
    {
        // On a page that scrolls vertically the first movement decides: up or down scrolls the page
        // and leaves the slider alone, sideways drags the slider; a tap sets it.
        Expect(host->LoadDocument("slide-list.rml"), "the slider on a scrolling page loads");
        Frames(0.1);
        {
            Rml::Element *page = nullptr;
            Rml::Context *context = Rml::GetContext("storm-ui");
            for (int i = 0; context && i < context->GetNumDocuments(); ++i)
                if (Rml::Element *found = context->GetDocument(i)->GetElementById("page"))
                    page = found;
            const auto swipe = [&](float x0, float y0, float x1, float y1) {
                clicks.clear();
                host->Touch(TouchPhase::Down, 1, x0, y0);
                Frames(1.0 / 60.0);
                for (int i = 1; i <= 10; ++i)
                {
                    host->Touch(TouchPhase::Move, 1, x0 + (x1 - x0) * i / 10, y0 + (y1 - y0) * i / 10);
                    Frames(1.0 / 60.0);
                }
                host->Touch(TouchPhase::Up, 1, x1, y1);
                Frames(0.05);
            };
            swipe(300, 120, 305, 40);
            Expect(page && page->GetScrollTop() > 40 && clicks.empty(),
                   "a vertical swipe that starts on the slider scrolls the page and changes nothing (" +
                       std::to_string(clicks.size()) + " actions)");
            Frames(1.0);
            if (page)
                page->SetScrollTop(0);
            Frames(0.1);
            swipe(120, 120, 420, 125);
            Expect(page && page->GetScrollTop() == 0 && !clicks.empty() &&
                       clicks.back().find("commit") != std::string::npos,
                   "a sideways drag on the slider moves it and not the page");
            clicks.clear();
            host->Touch(TouchPhase::Down, 1, 500, 120);
            Frames(0.05);
            host->Touch(TouchPhase::Up, 1, 500, 120);
            Frames(0.05);
            Expect(!clicks.empty() && clicks.back() == "listed-slide commit 4",
                   "a tap sets the slider (" + (clicks.empty() ? std::string("nothing") : clicks.back()) + ")");
        }
    }

    void FrameSamples()
    {
        // A platform that gives the touches once per frame sends the moves as samples and has each
        // pointer placed for the frame's time (Host::PlaceTouches). A finger moving evenly (1000 px/s,
        // a sample every 7 ms) under frames every 1/120 s: placed at its newest sample the slider
        // moved 7 or 14 px per frame; placed for the frame's time it moves the same 8.33 px in each.
        Expect(host->LoadDocument("slide-fine.rml"), "the fine slider loads");
        Frames(0.1);
        {
            const auto drag = [&](bool placed) {
                clicks.clear();
                const double start = clock;
                double sample = start;
                host->Touch(TouchPhase::Down, 1, 120, 120, start);
                std::vector<float> values;
                for (int frame = 1; frame <= 30; ++frame)
                {
                    clock = start + frame / 120.0;
                    while (sample + 0.007 <= clock)
                    {
                        sample += 0.007;
                        host->Touch(placed ? TouchPhase::Sample : TouchPhase::Move, 1,
                                    120.0f + float((sample - start) * 1000.0), 120, sample);
                    }
                    if (placed)
                        host->PlaceTouches(clock);
                    host->Frame();
                    if (!clicks.empty())
                        values.push_back(std::stof(clicks.back().substr(clicks.back().rfind(' ') + 1)) /
                                         10.0f); // 10 units per px
                    else
                        values.push_back(values.empty() ? 20.0f : values.back());
                }
                host->Touch(TouchPhase::Up, 1, 400, 120, clock);
                Frames(0.05);
                float least = 1e9f, most = 0.0f;
                for (size_t i = 3; i < values.size(); ++i) // from the third frame: two samples are there
                {
                    least = std::min(least, values[i] - values[i - 1]);
                    most = std::max(most, values[i] - values[i - 1]);
                }
                return std::pair<float, float>(least, most);
            };
            const auto [raw_least, raw_most] = drag(false);
            Expect(raw_most - raw_least > 6.0f, "at its newest sample the slider moves in uneven steps (" +
                                                    std::to_string(raw_least) + " to " + std::to_string(raw_most) +
                                                    " px per frame): the check measures something");
            const auto [least, most] = drag(true);
            Expect(least > 8.1f && most < 8.6f,
                   "placed for the frame's time it moves evenly: 8.33 px in every frame (" + std::to_string(least) +
                       " to " + std::to_string(most) + ")");
        }
    }

    void ScrollIntoView()
    {
        // A row that opens is scrolled into view whole, clear of the bottom fade while more rows follow
        // (20 rows of 48 dp in a 200 dp list; the open one is 108 dp); a row that stays open is left
        // where the player scrolled it.
        Expect(host->LoadDocument("open-list.rml"), "the open-list document loads");
        Frames(0.1);
        {
            Rml::Element *list = nullptr;
            if (Rml::Context *context = Rml::GetContext("storm-ui"))
                for (int i = 0; i < context->GetNumDocuments() && !list; ++i)
                    list = context->GetDocument(i)->GetElementById("olist");
            Expect(list != nullptr, "the open list is there");
            const auto open = [&](int row, int amount = 0) {
                Expect(storm::ui::tools::SetProps(*host, "opener", Json{{"open", row}, {"amount", amount}}.dump()),
                       "row " + std::to_string(row) + " opens");
                Frames(1.0);
                return list ? list->GetScrollTop() : -1.0f;
            };
            const auto near = [](float a, float b) { return std::fabs(a - b) < 1.0f; };
            float top = open(1);
            Expect(near(top, 0.0f),
                   "a row that opens inside the view does not move the list (" + std::to_string(top) + ")");
            top = open(3);
            Expect(near(top, 78.0f), "a row that opens past the bottom edge comes up whole, 26 dp of fade under it (" +
                                         std::to_string(top) + ", want 78)");
            list->SetScrollTop(0.0f);
            Frames(0.1);
            top = open(3, 7);
            Expect(near(top, 0.0f), "the open row's amount changes: the list stays where the player scrolled it (" +
                                        std::to_string(top) + ")");
            top = open(15);
            Expect(near(top, 654.0f),
                   "a row far below opens: the least scroll that shows it (" + std::to_string(top) + ", want 654)");
            top = open(19);
            Expect(near(top, 820.0f), "the last row opens: the list goes to its end, no fade to clear (" +
                                          std::to_string(top) + ", want 820)");
            Expect(!list->IsClassSet("scroll-below"), "the scroll's last step at the end takes the fade away");
            top = open(0);
            Expect(near(top, 0.0f),
                   "a row above the view opens: its top comes to the top edge (" + std::to_string(top) + ")");
        }
    }

    // The chosen one of a row that scrolls sideways comes to its middle, the first and the last as far as the row goes.
    void ScrollSideways()
    {
        Expect(host->LoadDocument("side-row.rml"), "the side-row document loads");
        Frames(0.1);
        Rml::Element *row = nullptr;
        if (Rml::Context *context = Rml::GetContext("storm-ui"))
            for (int i = 0; i < context->GetNumDocuments() && !row; ++i)
                row = context->GetDocument(i)->GetElementById("side");
        Expect(row != nullptr, "the row is there");
        if (!row)
            return;
        for (const auto &[chosen, want] : {std::pair{4, 250.0f}, {9, 600.0f}, {0, 0.0f}})
        {
            Expect(storm::ui::tools::SetProps(*host, "sider", Json{{"chosen", chosen}}.dump()), "one is chosen");
            Frames(1.0);
            Expect(std::fabs(row->GetScrollLeft() - want) < 1.0f,
                   "the chosen one is in view: " + std::to_string(row->GetScrollLeft()) + ", want " +
                       std::to_string(want));
        }
    }

    // Text scrolling on a painted sheet fades out into that sheet at each edge that hides some of it.
    void SheetEdges()
    {
        Expect(host->LoadDocument("sheet.rml"), "the sheet document loads");
        Frames(0.1);
        Rml::Element *page = nullptr;
        if (Rml::Context *context = Rml::GetContext("storm-ui"))
            for (int i = 0; i < context->GetNumDocuments() && !page; ++i)
                page = context->GetDocument(i)->GetElementById("page");
        Expect(page != nullptr, "the page is there");
        if (!page)
            return;
        const auto edges = [&](float top) {
            page->SetScrollTop(top);
            // The edges are looked at with a touch, a scroll in motion or a layout: here a layout.
            page->SetProperty("width", std::to_string(300.0f + top / 10.0f) + "px");
            Frames(0.1);
            return std::pair{page->IsClassSet("scroll-above"), page->IsClassSet("scroll-below")};
        };
        Expect(edges(0.0f) == std::pair{false, true}, "a page at its top hides text below only");
        Expect(page->QuerySelector("ui-paper-fade.scroll-fade") != nullptr, "the sheet itself is drawn over the cut");
        Expect(edges(100.0f) == std::pair{true, true}, "in the middle it hides text at both edges");
        const Rml::Element *above = page->QuerySelector(".scroll-fade.top");
        Expect(above && above->GetAttribute<Rml::String>("data-at", "") == "100px",
               "the upper fade is at the top edge");
        Expect(edges(400.0f) == std::pair{true, false}, "at its end only above");
    }

    // The fit behaviour decides from the card's own layout without `roomy`, in the frame of the change.
    void RoomyFit()
    {
        Expect(host->LoadDocument("roomy.rml"), "the roomy document loads");
        Frames(0.1);
        Rml::Element *card = nullptr;
        if (Rml::Context *context = Rml::GetContext("storm-ui"))
            for (int i = 0; i < context->GetNumDocuments() && !card; ++i)
                card = context->GetDocument(i)->GetElementById("roomy");
        Expect(card != nullptr, "the card is there");
        if (!card)
            return;
        const auto set = [&](const std::string &text) {
            Expect(storm::ui::tools::SetProps(*host, "roomy", Json{{"text", text}}.dump()), "the card takes a text");
            clock += 1.0 / 60.0;
            host->Frame();
            return card->IsClassSet("roomy");
        };
        Expect(!card->IsClassSet("roomy"), "a text that fits keeps the narrow card");
        const std::string longer = "a text of many words that takes six lines or more in a hundred pixels";
        Expect(set(longer), "a text cut in the narrow card makes it roomy in the same frame");
        Expect(set(longer + " too"), "another long text is measured without roomy and stays roomy");
        Expect(!set("one two three"), "a short text after a long one gives the narrow card back in the same frame");
        Expect(set(longer), "and a long one makes it roomy again");
        card->SetProperty("height", "400px");
        clock += 1.0 / 60.0;
        host->Frame();
        Expect(!card->IsClassSet("roomy"), "a taller card is measured again: the long text fits it narrow");
    }

    void PreservedWhiteSpace()
    {
        // Preserved white space (patches/rmlui-preserved-line-breaks.patch): a blank line between
        // paragraphs keeps its height, and a space that does not fit at the end of a pre-wrap line
        // hangs there instead of starting the next line.
        if (Rml::Context *context = Rml::GetContext("storm-ui"))
        {
            // The pre-wrap text at every width from 80 to 200 px: at some of them a space meets the line end.
            std::string wraps;
            for (int width = 80; width <= 200; ++width)
                wraps += "<div class=\"wrap\" style=\"white-space: pre-wrap; width: " + std::to_string(width) +
                         "px;\">aaaa bbbb cccc dddd eeee ffff gggg</div>";
            Rml::ElementDocument *doc = context->LoadDocumentFromMemory(
                "<rml><head><style>body { font-family: LatoLatin; font-size: 20px; line-height: 20px; }"
                " div { display: block; width: 300px; }</style></head><body>"
                "<div id=\"one\" style=\"white-space: pre-line;\">a\nb</div>"
                "<div id=\"two\" style=\"white-space: pre-line;\">a\n\nb</div>" +
                wraps + "</body></rml>");
            Expect(doc != nullptr, "the white-space document loads");
            if (doc)
            {
                doc->Show();
                context->Update();
                const float one = doc->GetElementById("one")->GetClientHeight(),
                            two = doc->GetElementById("two")->GetClientHeight();
                Expect(two > one + 15, "a blank line between paragraphs keeps its height (" + std::to_string(one) +
                                           " vs " + std::to_string(two) + ")");
                Rml::ElementList wrapped;
                doc->GetElementsByClassName(wrapped, "wrap");
                int leading = 0;
                for (Rml::Element *element : wrapped)
                    if (auto *text = rmlui_dynamic_cast<Rml::ElementText *>(element->GetFirstChild()))
                        for (size_t i = 1; i < text->GetLines().size(); ++i)
                            leading += text->GetLines()[i].text.rfind(' ', 0) == 0;
                Expect(wrapped.size() == 121, "the pre-wrap texts are laid out");
                Expect(leading == 0,
                       "no wrapped pre-wrap line starts with a space (" + std::to_string(leading) + " do)");
                doc->Close();
                context->Update();
            }
        }
    }

    void Ideographs()
    {
        // Chinese and Japanese lines end between characters (patches/rmlui-text-wrap-ideographic.patch): a paragraph
        // without spaces stays in its box, no line starts with a closing sign or ends with an opening one, a Latin word
        // or a number in it stays whole, and the lines together are the text.
        Rml::Context *context = Rml::GetContext("storm-ui");
        const std::string text = "船长，我们在「圣胡安」港口停泊了12500天。请问Charles de Maure（船主）在哪里？";
        std::string boxes;
        for (int width = 140; width <= 300; ++width)
            boxes += "<div class=\"wrap\" style=\"width: " + std::to_string(width) + "px;\">" + text + "</div>";
        Rml::ElementDocument *doc = context->LoadDocumentFromMemory(
            "<rml><head><style>body { font-family: LatoLatin; font-size: 20px; line-height: 20px; }"
            " div { display: block; }</style></head><body>" +
            boxes + "</body></rml>");
        Expect(doc != nullptr, "the ideographic document loads");
        if (!doc)
            return;
        doc->Show();
        context->Update();
        Rml::ElementList wrapped;
        doc->GetElementsByClassName(wrapped, "wrap");
        std::string without_spaces = text;
        std::erase(without_spaces, ' ');
        int wide = 0, bad_starts = 0, bad_ends = 0, cut_words = 0, lost = 0;
        for (Rml::Element *element : wrapped)
        {
            wide += element->GetScrollWidth() > element->GetClientWidth() + 0.5f;
            std::string all;
            bool number = false;
            for (const auto &line : rmlui_dynamic_cast<Rml::ElementText *>(element->GetFirstChild())->GetLines())
            {
                for (const char *sign : {"，", "。", "」", "？", "）"})
                    bad_starts += line.text.starts_with(sign);
                for (const char *sign : {"「", "（"})
                    bad_ends += line.text.ends_with(sign);
                number |= line.text.find("12500") != std::string::npos;
                all += line.text;
            }
            cut_words += !number;
            std::erase(all, ' ');
            lost += all != without_spaces;
        }
        const auto none = [](int count, const std::string &what) {
            Expect(count == 0, what + " (" + std::to_string(count) + " do not)");
        };
        Expect(wrapped.size() == 161, "the ideographic texts are laid out");
        none(wide, "ideographic texts stay in their boxes");
        none(bad_starts, "lines start with no closing sign");
        none(bad_ends, "lines end with no opening sign");
        none(cut_words, "a number stays whole");
        none(lost, "the lines hold the whole text");
        doc->Close();
        context->Update();

        // A label of the pack (ui-clamp) wraps and cuts by the same rule: two full lines, "…" after the last character.
        doc = context->LoadDocumentFromMemory(
            "<rml><head><style>body { font-family: LatoLatin; font-size: 20px; line-height: 20px; }"
            " ui-clamp { display: block; width: 200px; }</style></head><body>"
            "<ui-clamp id=\"label\" lines=\"2\" text=\"" +
            text + "\"/></body></rml>");
        doc->Show();
        Frames(0.1);
        Rml::Element *label = doc->GetElementById("label");
        const std::string cut = label->GetInnerRML();
        Expect(label->GetClientHeight() > 30.0f && label->GetScrollWidth() <= label->GetClientWidth() + 0.5f &&
                   cut.ends_with("…") && cut.size() > 40,
               "an ideographic label fills its two lines and is cut after a character: " + cut);
        doc->Close();
        context->Update();
    }

    void SystemFaces()
    {
        // A language the pack's fonts have no letters of takes the system's face, asked for once; a system without
        // one is an error.
        logged.clear();
        host->SetLanguage("russian");
        Expect(asked_faces.empty(), "no system font is asked for a language of the pack");
        host->SetLanguage("Japanese");
        host->SetLanguage("japanese");
        Expect(asked_faces == std::vector<std::string>{"ja"}, "the system's Japanese font is asked for, once");
        const auto errors = [&] {
            return std::count_if(logged.begin(), logged.end(),
                                 [](const auto &line) { return line.second.find("system font") != std::string::npos; });
        };
        Expect(errors() == 0, "the font it names is loaded");
        host->SetLanguage("korean");
        Expect(errors() == 1, "a system without a Korean font is an error");
        host->SetLanguage("english");
    }

    bool BuildModes()
    {
        double delay = 0.0;
        // Release and debug builds (Config::show_errors, from the debuggable APK flag): a UI error is an error line in
        // both; only a debug build also puts it on the screen as a toast (its entrance keeps frames coming).
        for (const bool debug : {false, true})
        {
            host.reset();
            logged.clear();
            config.show_errors = debug;
            host = Host::Create(config, &error);
            Expect(host != nullptr, "a runtime starts for the build mode: " + error);
            if (!host)
                return false;
            Frames(0.5);
            const std::string mode = debug ? "debug: " : "release: ";
            Expect(!host->Prepare(delay), mode + "an idle host asks for no frame");
            Expect(!host->SetState("gameplay", "{not json"), mode + "malformed state is refused");
            Expect(std::count(logged.begin(), logged.end(),
                              std::make_pair(LogLevel::Error, std::string("state channel gameplay: malformed JSON"))) ==
                       1,
                   mode + "the error is logged");
            Expect(Drawing(0.0, 0.15) == debug, mode + (debug ? "the error is shown as a toast" : "nothing is shown"));
            Frames(8.0);

            // The inline marks of a broken component: logged in both, drawn in debug builds only (the
            // document root's ui-debug class; release draws nothing in their place).
            logged.clear();
            const int markers = backend.Renderer().marker_meshes;
            Expect(host->LoadDocument("marks.rml"), mode + "the document with a broken component loads");
            Frames(0.1);
            Rml::Context *context = Rml::GetContext("storm-ui");
            Rml::ElementDocument *marks = nullptr;
            for (int d = 0; context && d < context->GetNumDocuments(); ++d)
                if (context->GetDocument(d)->GetElementById("broken"))
                    marks = context->GetDocument(d);
            Expect(marks != nullptr, mode + "the marks document is open");
            if (!marks)
                continue;
            Rml::Element *broken = marks->GetElementById("broken");
            Expect(marks->IsClassSet("ui-debug") == debug,
                   mode + (debug ? "the root is marked ui-debug" : "the root has no ui-debug class"));
            Expect(broken->IsClassSet("ui-error"), mode + "the broken component is marked ui-error");
            Expect(std::any_of(logged.begin(), logged.end(),
                               [](const auto &line) {
                                   return line.first == LogLevel::Error &&
                                          line.second.find("Unknown component <c-nope>") != std::string::npos;
                               }),
                   mode + "the broken component is logged");
            Expect((broken->GetBox().GetSize().y >= 24.0f) == debug,
                   mode + (debug ? "the stripes are drawn" : "nothing is drawn in its place"));
            Expect(std::any_of(logged.begin(), logged.end(),
                               [](const auto &line) {
                                   return line.first == LogLevel::Error &&
                                          line.second.find("Icon 'i-nothing-here' is not in the icon pack") !=
                                              std::string::npos;
                               }),
                   mode + "the missing icon is logged");
            Expect((backend.Renderer().marker_meshes > markers) == debug,
                   mode + (debug ? "the crossed icon is drawn" : "no crossed icon is drawn"));

            // Icons are quads of the pack's atlas, tinted: opening icons never seen before makes no texture, and
            // every icon, whatever its colour, size, fade or shadow, draws from the atlas's pages.
            NoRenderer &renderer = backend.Renderer();
            const int generated = renderer.generated;
            renderer.loaded.clear();
            renderer.drawn_textures.clear();
            Expect(host->LoadDocument("icons.rml"), mode + "the icon document loads");
            Frames(0.1);
            Expect(renderer.generated == generated, mode + "icons make no texture");
            Expect(std::all_of(renderer.loaded.begin(), renderer.loaded.end(),
                               [](const std::string &source) { return source.find("icon-atlas/") == 0; }) &&
                       renderer.drawn_textures.size() ==
                           Json::parse(Read(pack / "icon-atlas/atlas.json")).at("pages").size(),
                   mode + "every icon draws from the atlas's pages");
        }
        return true;
    }

    // A device that cannot sample a page of the pack (smaller texture limit): the runtime refuses to start and says
    // which picture, its size and the device's limit, before anything is drawn.
    void TooLargePage()
    {
        host.reset();
        backend.max_texture = 256;
        host = Host::Create(config, &error);
        Expect(host == nullptr && error.find("UI pack: icon-atlas/") != std::string::npos &&
                   error.find(".png (512x") != std::string::npos &&
                   error.find("texture limit of 256 px") != std::string::npos,
               "a page beyond the device's texture limit refuses the start, named: " + error);
        backend.max_texture = 2048;
    }
};

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: storm_ui_press_unit <tests/pack> <font.ttf>\n");
        return 2;
    }
    RegisterBehavior("tick-probe", &MakeTickProbe);
    PressRun run;
    if (!run.Start(argv[1], argv[2]))
        return 1;
    run.Frames(0.2);
    run.TickOwners();
    run.HeldParts();
    run.Resize();
    run.RowLabels();
    run.IconHeaders();
    run.TooltipAnchor();
    run.PanCoast();
    run.MapMarkers();
    run.Video();
    run.Toasts();
    run.Logged();
    run.EarlyTap();
    run.DialoguePages();
    if (!run.BetweenScenes())
        return 1;
    run.ValueChanges();
    run.KeyedRows();
    run.ContentSizedBoundary();
    run.PassedOnValue();
    run.SliderKnob();
    run.SliderSteps();
    run.DealSlider();
    run.HeldSteps();
    run.ScrollDirection();
    run.FrameSamples();
    run.ScrollIntoView();
    run.ScrollSideways();
    run.PreservedWhiteSpace();
    run.Ideographs();
    run.SystemFaces();
    run.SheetEdges();
    run.RoomyFit();
    if (!run.BuildModes())
        return 1;
    run.TooLargePage();
    run.host.reset();
    fs::remove_all(run.pack);
    return Finish("press");
}
