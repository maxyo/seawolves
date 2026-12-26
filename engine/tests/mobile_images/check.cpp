#include "mobile_image_cache.hpp"
#include "mobile_interface_model.hpp"
#include "mobile_image_bridge.hpp"
#include "mobile_variable_reads.hpp"
#include <map>
#include <iostream>

#include <catch2/catch.hpp>
using namespace storm::mobile;
TEST_CASE("mobile_images")
{
    // Stable handle per picture, screen invalidation, UV changes, a bounded registry.
    ImageCache cache;
    cache.screen(4);
    auto a = cache.reference({"INTERFACES\\test.tga", {}});
    auto same = cache.reference({"resource/textures/interfaces/test.tga", {}});
    REQUIRE((a.handle && a.handle == same.handle));
    // Optional semantic identity belongs to each reference, not the bitmap cache.
    REQUIRE(MobileModelImage(a).kind.empty());
    auto atlas = a;
    atlas.source = {"atlas", "ICONS_SPEC", "FencingL skill icon", {}, {}, -1};
    const auto atlasModel = MobileModelImage(atlas);
    REQUIRE((atlasModel.kind == "atlas" && atlasModel.group == "ICONS_SPEC" &&
             atlasModel.image == "FencingL skill icon" && atlasModel.handle == static_cast<int64_t>(a.handle)));
    // A source missing what its kind needs is no source.
    auto incomplete = atlas;
    incomplete.source.group.clear();
    REQUIRE((MobileModelImage(incomplete).kind.empty() && MobileModelImage(incomplete).image.empty()));
    REQUIRE((atlas.handle == same.handle && same.source.kind.empty()));
    // A picture the engine names by file: its texture-namespace name and the rectangle shown.
    REQUIRE(MobileTextureName("Interfaces\\Maps\\Kayman.tga") == "interfaces/maps/kayman");
    REQUIRE(MobileTextureName("resource/textures/loading/inside/kiss.tga.tx") == "loading/inside/kiss");
    REQUIRE((MobileTextureName("../secret.tga").empty() && MobileTextureName("C:/x.tga").empty()));
    auto texture = a;
    texture.source = {"texture", {}, "interfaces/maps/kayman", {}, {}, -1, {0.f, 0.25f, 0.5f, 1.f}};
    const auto textureModel = MobileModelImage(texture);
    REQUIRE((textureModel.kind == "texture" && textureModel.image == "interfaces/maps/kayman" &&
             textureModel.uv[1] == 0.25f && textureModel.uv[2] == 0.5f && textureModel.uv[3] == 1.f));
    REQUIRE(MobileModelImage(atlas).uv[2] == 1.f); // the rectangle belongs to texture sources only
    auto battle = WithBattleIconSource(a, "land", "LandTarget_SLB", 16);
    REQUIRE((MobileModelImage(battle).atlas == "LandTarget_SLB" && MobileModelImage(battle).pic == 16 &&
             MobileModelImage(battle).mode == "land"));
    REQUIRE(WithBattleIconSource({}, "land", "LandTarget_SLB", 16).source.kind.empty());
    REQUIRE(WithBattleIconSource(a, "land", "LandTarget_SLB", -1).source.kind.empty());
    auto changed = cache.reference({"interfaces/test.tga", {0, 0, .5f, 1}});
    REQUIRE(a.handle != changed.handle);
    REQUIRE(!cache.reference({"../outside", {}}).handle);
    REQUIRE(!cache.reference({"/absolute", {}}).handle);
    cache.screen(5);
    REQUIRE(cache.reference({"interfaces/test.tga", {}}).handle != a.handle);
    for (int i = 0; i < 4100; ++i)
        cache.reference({"interfaces/" + std::to_string(i), {}});
    REQUIRE(cache.descriptors() == 4096);
    // The model of collected widgets: reading order is the position, type-specific fields only for
    // their type, cells and pictures carried over, broken text repaired and reported.
    MobileWidget widget{"TABLE", "choice", "old label", "1", 2, 5, true};
    widget.rowId = "Hull";
    widget.cells.push_back({0, "red", 0xff123456, {atlas}});
    widget.actions = {"select", "activate"};
    widget.min = 3, widget.max = 9, widget.step = 2, widget.exclusive = true; // not a slider, not a check
    MobileWidget slider{"SLIDE", "slider", "Volume", "4", -1, 9, true};
    slider.min = 0, slider.max = 10, slider.step = 1;
    MobileWidget check{"CHECK", "check", "Bad \xff text", "1", -1, 12, true};
    check.exclusive = true;
    check.context["note"] = "ok";
    check.headerCells = std::vector<MobileCell>{{1, "head\xc3", 0xff000000, {}}};
    std::vector<std::string> repaired;
    const auto model = MobileInterfaceModel("ship", "english", 4, 7, {widget, slider, check}, &repaired);
    REQUIRE((model.screen == "ship" && model.language == "english" && model.opening == 4 && model.revision == 7 &&
             model.widgets.size() == 3));
    const auto &row = model.widgets[0];
    REQUIRE((row.node == "TABLE" && row.row_id == "Hull" && row.label == "old label" && row.index == 2 &&
             row.order == 0 && row.enabled));
    REQUIRE((row.min == 0 && row.max == 0 && row.step == 1 && !row.exclusive));
    REQUIRE((row.cells.size() == 1 && row.cells[0].color_argb == 0xff123456 &&
             row.cells[0].images.at(0).group == "ICONS_SPEC"));
    REQUIRE(row.actions == (std::vector<std::string>{"select", "activate"}));
    REQUIRE((model.widgets[1].order == 1 && model.widgets[1].max == 10 && model.widgets[1].step == 1));
    REQUIRE((model.widgets[2].exclusive && model.widgets[2].context.at("note") == "ok"));
    REQUIRE((model.widgets[2].label == "Bad \xEF\xBF\xBD text" &&
             model.widgets[2].header_cells->at(0).text == "head\xEF\xBF\xBD"));
    REQUIRE(repaired == std::vector<std::string>{"CHECK"});
    // What the player reads goes without the pads of the game's font; an input field's text and the facts stay.
    storm::game_text::SetPads("~");
    MobileWidget padded{"TABLE", "choice", "~~Компас\t~5", "~да", 0, 1, true};
    padded.rowId = "~id";
    padded.cells.push_back({0, "Медь. ~Блестит", 0, {}});
    padded.columnHeaders = {"Вес ~"};
    padded.context["key"] = "~k";
    MobileWidget field{"NAME", "edit", "~Имя", "~Анна", -1, 2, true};
    const auto clean = MobileInterfaceModel("ship", "russian", 4, 7, {padded, field});
    storm::game_text::SetPads({});
    REQUIRE((clean.widgets[0].label == "Компас\t5" && clean.widgets[0].value == "да" &&
             clean.widgets[0].cells[0].text == "Медь. Блестит" && clean.widgets[0].column_headers[0] == "Вес"));
    REQUIRE((clean.widgets[0].row_id == "~id" && clean.widgets[0].context.at("key") == "~k"));
    REQUIRE((clean.widgets[1].label == "Имя" && clean.widgets[1].value == "~Анна"));
    // Equal collections make equal models (what decides a new revision).
    REQUIRE(MobileInterfaceModel("ship", "english", 4, 7, {widget, slider, check}) == model);
    auto moved = slider;
    moved.value = "5";
    REQUIRE((!(MobileInterfaceModel("ship", "english", 4, 7, {widget, moved, check}) == model) && !(moved == slider)));
    REQUIRE((MobileSeen(0xff808080u) && MobileSeen(0x01808080u) && !MobileSeen(0x00808080u)));
    // The script variables a collection read are its inputs: a read outside a collection is nobody's,
    // a variable that reads differently now asks for a new collection.
    VariableReads reads;
    using Kind = VariableReads::Kind;
    std::map<std::string, std::optional<std::string>> vars{{"TradeMode", "1"}, {"sMessageMode", "sink"}};
    const auto read = [&vars](const char *name, Kind) { return vars.count(name) ? vars[name] : std::nullopt; };
    reads.Note("TradeMode", Kind::Integer, vars["TradeMode"]);
    reads.Begin();
    reads.Note("sMessageMode", Kind::Text, vars["sMessageMode"]);
    reads.Note("missing", Kind::Object, std::nullopt);
    reads.Note("sMessageMode", Kind::Text, vars["sMessageMode"]);
    reads.End();
    REQUIRE((reads.Count() == 2 && !reads.Changed(read)));
    vars["TradeMode"] = "0"; // not read by the collection
    REQUIRE(!reads.Changed(read));
    vars["sMessageMode"] = "free";
    REQUIRE(reads.Changed(read));
    vars["sMessageMode"] = "sink";
    vars["missing"] = "0x1"; // a reference that points somewhere now
    REQUIRE(reads.Changed(read));
    std::cout << "PASS mobile images: picture handles, screen lifetimes, bounds, sources and the interface model\n";
}
