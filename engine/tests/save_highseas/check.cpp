// The reader of the newer game's save format (src/libs/save_highseas) on files the test writer makes: every value
// kind read back, every refusal, every truncation.
#include "writer.hpp"

#include "storm/save_highseas/save_file.hpp"

#include <catch2/catch.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>

using namespace fixture;
namespace hs = storm::save_highseas;

namespace
{
std::string Parse(const Bytes &file, hs::SaveFile &save)
{
    hs::Error error;
    return hs::parse(file, save, error) ? std::string() : error.text;
}

// The reason a file is refused; its text is shown when a check fails.
hs::Problem Refusal(const Bytes &file)
{
    hs::SaveFile save;
    hs::Error error;
    REQUIRE_FALSE(hs::parse(file, save, error));
    INFO(error.text);
    CHECK_FALSE(error.text.empty());
    return error.problem;
}

// A state of the fixture's head, the event table and `count` variables written by `variables`.
Bytes StateWith(uint32_t count, const std::function<void(Writer &)> &variables)
{
    Writer w;
    Head(w, count + 1);
    EmptyEvents(w);
    variables(w);
    return w.bytes;
}

const hs::Variable &Find(const hs::State &state, std::string_view name)
{
    for (const auto &variable : state.variables)
        if (variable.name.view() == name)
            return variable;
    FAIL("no variable " << name);
    throw;
}

template <typename T> const std::vector<T> &Elements(const hs::State &state, std::string_view name)
{
    return std::get<std::vector<T>>(Find(state, name).value.elements);
}

std::string_view NameOf(const hs::State &state, const hs::Attribute &attribute)
{
    return state.names[attribute.name].view();
}

} // namespace

TEST_CASE("every value kind reads back")
{
    const auto statePack = GENERATE(Pack::Zlib, Pack::Zstd);
    const auto descriptionPack = GENERATE(Pack::Zlib, Pack::Zstd);
    hs::SaveFile save;
    REQUIRE(
        Parse(File(EveryKind(), Description("savever=150\rlocname=Port\r", JpegPicture()), statePack, descriptionPack),
              save) == "");
    CHECK(save.stateCompression == (statePack == Pack::Zstd ? hs::Compression::Zstd : hs::Compression::Zlib));
    CHECK(save.descriptionCompression ==
          (descriptionPack == Pack::Zstd ? hs::Compression::Zstd : hs::Compression::Zlib));
    CHECK(std::string(save.info.data()) == "ver 1.5.0");
    const auto &state = save.state;
    CHECK(state.programDirectory.view() == "Program\\");
    REQUIRE(state.segments.size() == 1);
    CHECK(state.segments[0].view() == "main.c");
    CHECK(state.names.size() == std::size(kNames));

    CHECK(Elements<int64_t>(state, "i") == std::vector<int64_t>{std::numeric_limits<int64_t>::min(), -1, 0, 4294967295,
                                                                std::numeric_limits<int64_t>::max()});
    CHECK(Find(state, "i").value.array);
    CHECK(Elements<double>(state, "f") == std::vector<double>{0.1});
    CHECK_FALSE(Find(state, "f").value.array);
    const auto &fa = Elements<double>(state, "fa");
    REQUIRE(fa.size() == 3);
    CHECK((fa[0] == 0.0 && std::signbit(fa[0])));
    CHECK(std::isinf(fa[1]));
    CHECK(fa[2] == 1e300);
    CHECK(Elements<uint64_t>(state, "u") == std::vector<uint64_t>{std::numeric_limits<uint64_t>::max()});
    CHECK(Elements<bool>(state, "b") == std::vector<bool>{true, false});
    const auto &s = Elements<hs::Text>(state, "s");
    REQUIRE(s.size() == 3);
    CHECK(s[0].null());
    CHECK((!s[1].null() && s[1].view().empty()));
    CHECK(s[2].view() == "Привет");
    CHECK(Find(state, "fn").value.type == hs::Type::FRef);
    CHECK(Elements<hs::Text>(state, "fn")[0].view() == "OnTick");
    CHECK((Find(state, "empty").value.array && Elements<int64_t>(state, "empty").empty()));

    const auto &object = Elements<hs::Object>(state, "o").at(0);
    CHECK(object.entity == 0x1122334455667788);
    CHECK(NameOf(state, object.root) == "hero");
    REQUIRE(object.root.children.size() == 6);
    const auto &children = object.root.children;
    CHECK((NameOf(state, children[0]) == "name" && children[0].text.view() == "Charles"));
    CHECK((NameOf(state, children[1]) == "money" && children[1].text.view() == "2500"));
    CHECK((NameOf(state, children[2]) == "Ship" && children[2].text.null()));
    REQUIRE(children[2].children.size() == 1);
    CHECK(NameOf(state, children[2].children[0]) == "list");
    REQUIRE(children[3].held);
    CHECK(children[3].held->kind == hs::Reference::Kind::Inline);
    CHECK(children[3].held->wild == 0);
    const auto &held = state.inlineValues.at(children[3].held->inlineValue);
    CHECK((held.type == hs::Type::Int && std::get<std::vector<int64_t>>(held.elements) == std::vector<int64_t>{42}));
    CHECK((NameOf(state, children[4]) == "aaaa" && children[4].text.view() == "chain"));
    REQUIRE(children[5].held);
    CHECK((children[5].held->kind == hs::Reference::Kind::Earlier && children[5].held->wild == 0));

    // The wild array is id 1, its elements 2..4: id 3 is its second element.
    REQUIRE(state.wild.size() == 6);
    const auto &w = Elements<hs::Reference>(state, "w").at(0);
    CHECK((w.kind == hs::Reference::Kind::Inline && w.wild == 1));
    const auto &r1 = Elements<hs::Reference>(state, "r1").at(0);
    CHECK((r1.kind == hs::Reference::Kind::Earlier && r1.wild == 3));
    const auto slot = state.wild.at(r1.wild);
    CHECK((slot.inlineValue == w.inlineValue && slot.element == 1));
    CHECK(std::get<std::vector<int64_t>>(state.inlineValues.at(slot.inlineValue).elements).at(slot.element) == 8);
    const auto &r2 = Elements<hs::Reference>(state, "r2").at(0);
    CHECK((r2.kind == hs::Reference::Kind::Variable && r2.variable.view() == "i" && r2.element == 2));
    CHECK(Elements<hs::Reference>(state, "r3").at(0).kind == hs::Reference::Kind::Empty);
    CHECK(Elements<hs::Reference>(state, "r4").at(0).element == hs::kWholeVariable);
    const auto &a = Elements<hs::Reference>(state, "a").at(0);
    CHECK((a.kind == hs::Reference::Kind::Variable && a.variable.view() == "o" && a.path.view() == "hero.Ship"));
    const auto &a2 = Elements<hs::Reference>(state, "a2").at(0);
    CHECK((a2.kind == hs::Reference::Kind::Inline && a2.wild == 5 && a2.path.null()));
    CHECK(std::get<std::vector<hs::Text>>(state.inlineValues.at(a2.inlineValue).elements).at(0).view() == "inline");
    CHECK(Elements<hs::Reference>(state, "a3").at(0).kind == hs::Reference::Kind::Empty);

    REQUIRE(save.events.handlers.size() == 1);
    const auto &event = save.events.handlers[0];
    CHECK(event.name.view() == "Tick");
    REQUIRE(event.handlers.size() == 1);
    CHECK((event.handlers[0].function.view() == "fn" && event.handlers[0].flags.view() == "0"));
    REQUIRE(save.events.posted.size() == 1);
    const auto &posted = save.events.posted[0];
    CHECK((posted.period.view() == "1.5" && posted.name.view() == "Tick" && posted.noTimeScale.view() == "0"));
    CHECK((posted.hasMessage && posted.format.view() == "la" && posted.isThisObject.view() == "0"));
    REQUIRE(posted.parameters.size() == 2);
    CHECK((posted.parameters[0].value.view() == "7" && posted.parameters[0].variable.null()));
    CHECK((posted.parameters[1].variable.view() == "money" && posted.parameters[1].value.null()));
    REQUIRE(posted.parameters[1].indexes.size() == 1);
    CHECK(posted.parameters[1].indexes[0].view() == "2");

    REQUIRE(save.description.entries.size() == 2);
    CHECK(save.description.entries[1] == std::pair<std::string, std::string>("locname", "Port"));
    CHECK(save.description.pictureFormat == hs::PictureFormat::Jpeg);
    CHECK(save.description.picture == JpegPicture());
}

TEST_CASE("the description alone, and its pictures")
{
    hs::Description description;
    hs::Error error;
    const Bytes rgba(960 * 540 * 4, '\x7f');
    REQUIRE(hs::parseDescription(File(EveryKind(), Description("a=1\rb=x=y", rgba)), description, error));
    CHECK(description.pictureFormat == hs::PictureFormat::Rgba960x540);
    CHECK(description.entries.back() == std::pair<std::string, std::string>("b", "x=y"));
    REQUIRE(hs::parseDescription(File(EveryKind(), Description("a=1\r", {})), description, error));
    CHECK(description.pictureFormat == hs::PictureFormat::None);
    CHECK(description.picture.empty());
}

TEST_CASE("a state the reader cannot take is refused with its reason")
{
    struct Case
    {
        const char *name;
        hs::Problem problem;
        uint32_t variables;
        std::function<void(Writer &)> write;
    };
    const Case cases[] = {
        {"unknown value type", hs::Problem::UnknownType, 1,
         [](Writer &w) { w.String("x").Header(0x99, kHeader, 0).Raw(int64_t{0}); }},
        {"kstring", hs::Problem::KString, 1, [](Writer &w) { w.String("x").Header(KString, kHeader, 0).String("a"); }},
        {"unknown header flags", hs::Problem::UnknownFlags, 1,
         [](Writer &w) { w.String("x").Header(Int, kHeader | kWide | 0x20, 0).Raw(int64_t{0}); }},
        {"without 0x8", hs::Problem::OldNameCodes, 1,
         [](Writer &w) { w.String("x").Header(String, 0x10, 0).String("a"); }},
        {"run time", hs::Problem::RunTimeVariable, 1,
         [](Writer &w) { w.String("x").Header(String, kHeader | 1, 0).String("a"); }},
        {"without flag 0x2", hs::Problem::NarrowNumbers, 1,
         [](Writer &w) { w.String("x").Header(Int, kHeader, 0).Raw(int64_t{0}); }},
        {"positive form", hs::Problem::PositiveCount, 1,
         [](Writer &w) { w.String("x").Header(String, kHeader, 1).String("a"); }},
        {"global variable marked wild", hs::Problem::WildGlobal, 1,
         [](Writer &w) { w.String("x").Single(String, kWild).String("a"); }},
        {"without the wild flag", hs::Problem::InlineNotWild, 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(kInline).Single(Int).Raw(int64_t{1}); }},
        {"bool value", hs::Problem::BoolValue, 1, [](Writer &w) { w.String("x").Single(Bool).Raw(int64_t{2}); }},
        {"no terminating zero", hs::Problem::StringWithoutZero, 1,
         [](Writer &w) { w.String("x").Single(String).VDword(2).Raw('a').Raw('b'); }},
        {"zero byte inside", hs::Problem::StringWithZero, 1,
         [](Writer &w) { w.String("x").Single(String).VDword(3).Raw('a').Raw('\0').Raw('\0'); }},
        {"not in the name table", hs::Problem::UnknownNameCode, 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).Attribute(0, 0x12345678, "a"); }},
        {"attribute holds 2", hs::Problem::HoldsValue, 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).VDword(0).VDword(Code("hero")).VDword(2); }},
        {"held value marker", hs::Problem::HeldMarker, 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0}).HoldingAttribute(0, Code("hero")).VDword(kEmpty);
         }},
        {"observers", hs::Problem::Observers, 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0}).VDword(0).VDword(Code("hero")).VDword(0).String("a");
             w.VDword(1).String("Fn");
         }},
        {"not written yet", hs::Problem::UnwrittenWildId, 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(kEarlier).VDword(0); }},
        {"by index", hs::Problem::ReferenceByIndex, 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(0x100000).VDword(0); }},
        {"reference name is empty", hs::Problem::EmptyName, 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(kByName).VDword(0).String(std::nullopt); }},
        {"saved twice", hs::Problem::DuplicateVariable, 2,
         [](Writer &w) {
             w.String("x").Single(String).String("a");
             w.String("x").Single(String).String("b");
         }},
        {"variable name is empty", hs::Problem::EmptyName, 1,
         [](Writer &w) { w.String("").Single(String).String("a"); }},
        {"after the last variable", hs::Problem::BytesAfterVariables, 1,
         [](Writer &w) { w.String("x").Single(String).String("a").Raw('\0'); }},
        {"elements do not fit", hs::Problem::CountTooLarge, 1,
         [](Writer &w) { w.String("x").Array(Int, 3).Raw(int64_t{0}).Raw(int64_t{0}); }},
        {"child attributes do not fit", hs::Problem::CountTooLarge, 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).Attribute(100000, Code("hero"), "a"); }},
        {"variables do not fit", hs::Problem::CountTooLarge, 100000, [](Writer &) {}},
        {"values nested deeper", hs::Problem::TooDeep, 1,
         [](Writer &w) {
             w.String("x").Single(Ref);
             for (int depth = 0; depth < 100; ++depth)
                 w.VDword(kInline).Single(Ref, kWild);
             w.VDword(kEmpty);
         }},
        {"attributes nested deeper", hs::Problem::TooDeep, 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0});
             for (int depth = 0; depth < 100; ++depth)
                 w.Attribute(1, Code("hero"), std::nullopt);
             w.Attribute(0, Code("hero"), std::nullopt);
         }},
    };
    for (const auto &c : cases)
    {
        INFO(c.name);
        CHECK(Refusal(File(StateWith(c.variables, c.write))) == c.problem);
    }
}

// The recursion's limit stays far above the game's own nesting (9 levels in its saves) and far below the stack.
TEST_CASE("values and attributes nested 16 deep are read")
{
    const auto nested = [](int depth) {
        return File(StateWith(2, [&](Writer &w) {
            w.String("x").Single(Ref);
            for (int level = 0; level < depth; ++level)
                w.VDword(kInline).Single(Ref, kWild);
            w.VDword(kEmpty);
            w.String("o").Single(Object).Raw(uint64_t{0});
            for (int level = 0; level < depth; ++level)
                w.Attribute(1, Code("hero"), std::nullopt);
            w.Attribute(0, Code("hero"), std::nullopt);
        }));
    };
    hs::SaveFile save;
    CHECK(Parse(nested(16), save) == "");
}

// Small encodings of large values: each passes the count checks against the bytes left, but would take many times
// the state's size in memory.
TEST_CASE("a state whose values would take too much memory is refused")
{
    constexpr uint32_t n = 300000;
    const Bytes nullStrings = StateWith(1, [](Writer &w) {
        w.String("x").Single(Ref).VDword(kInline).Array(String, n, kWild);
        for (uint32_t i = 0; i < n; ++i)
            w.String(std::nullopt);
    });
    CHECK(Refusal(File(nullStrings)) == hs::Problem::OverBudget);
    const Bytes emptyAttributes = StateWith(1, [](Writer &w) {
        w.String("x").Single(Object).Raw(uint64_t{0}).Attribute(n, Code(""), std::nullopt);
        for (uint32_t i = 0; i < n; ++i)
            w.Attribute(0, Code(""), std::nullopt);
    });
    CHECK(Refusal(File(emptyAttributes)) == hs::Problem::OverBudget);
    Writer names;
    names.String("Program\\").VDword(n);
    for (uint32_t i = 0; i < n; ++i)
        names.String("n" + std::to_string(1000000 + i));
    names.VDword(0).VDword(0);
    CHECK(Refusal(File(names.bytes)) == hs::Problem::OverBudget);
}

// A refusal is logged and shown: the file text it quotes is short and printable whatever the file holds.
TEST_CASE("a refusal quotes at most a short, printable piece of the file")
{
    const std::string name = "\x1b[2J" + std::string(100000, 'x');
    const auto text = [](const Bytes &file) {
        hs::SaveFile save;
        hs::Error error;
        REQUIRE_FALSE(hs::parse(file, save, error));
        return error.text;
    };
    const auto check = [](const std::string &error) {
        INFO(error.substr(0, 300));
        CHECK(error.size() < 300);
        CHECK(std::none_of(error.begin(), error.end(), [](char c) { return c == '\x1b'; }));
    };
    check(text(File(StateWith(2, [&](Writer &w) {
        w.String(name).Single(String).String("a");
        w.String(name).Single(String).String("a");
    }))));
    check(text(File(StateWith(0, [](Writer &) {}), Description(name + "=1\r" + name + "=2\r", {}))));
    check(text(File(StateWith(0, [](Writer &) {}), Description(name + "\r", {}))));
}

// The layout of the game's older builds: no flag 0x10 and no observer list on the attributes.
TEST_CASE("a state of the older layout reads back")
{
    hs::SaveFile save;
    REQUIRE(Parse(File(EveryKind(false)), save) == "");
    const auto &object = Elements<hs::Object>(save.state, "o").at(0);
    CHECK(Find(save.state, "o").value.flags == (0x8 | 0x2));
    CHECK(object.root.children.size() == 6);
    CHECK(object.root.children[1].text.view() == "2500");
    CHECK(save.events.handlers.at(0).handlers.at(0).function.view() == "fn");
}

// Lengths, counts and indexes from 254 up take the three-byte form fe + u16.
TEST_CASE("three-byte vdwords read back")
{
    const std::string text(300, 't');
    hs::SaveFile save;
    REQUIRE(Parse(File(StateWith(
                      3,
                      [&](Writer &w) {
                          w.String("s").Single(String).String(text);
                          w.String("o").Single(Object).Raw(uint64_t{0}).Attribute(300, Code("hppr"), std::nullopt);
                          for (int i = 0; i < 300; ++i)
                              w.Attribute(0, Code(""), "v");
                          w.String("r").Single(Ref).VDword(kByName).VDword(40000).String("s");
                      })),
                  save) == "");
    CHECK(Elements<hs::Text>(save.state, "s").at(0).view() == text);
    CHECK(Elements<hs::Object>(save.state, "o").at(0).root.children.size() == 300);
    CHECK(Elements<hs::Reference>(save.state, "r").at(0).element == 40000);
    CHECK(save.state.names[Elements<hs::Object>(save.state, "o").at(0).root.name].view() == "hppr");
}

TEST_CASE("each element of a wild bool array takes a wild id")
{
    hs::SaveFile save;
    REQUIRE(
        Parse(File(StateWith(
                  2,
                  [](Writer &w) {
                      w.String("w").Single(Ref).VDword(kInline).Array(Bool, 2, kWild).Raw(int64_t{0}).Raw(int64_t{1});
                      w.String("r").Single(Ref).VDword(kEarlier).VDword(2);
                  })),
              save) == "");
    const auto slot = save.state.wild.at(Elements<hs::Reference>(save.state, "r").at(0).wild);
    CHECK(slot.element == 1);
    CHECK(std::get<std::vector<bool>>(save.state.inlineValues.at(slot.inlineValue).elements).at(1));
}

TEST_CASE("a damaged head is refused")
{
    Writer duplicate;
    duplicate.String("Program\\").VDword(2).String("Hero").String("hero");
    CHECK(Refusal(File(duplicate.bytes)) == hs::Problem::DuplicateName);
    Writer nullName;
    nullName.String("Program\\").VDword(1).String(std::nullopt).VDword(0);
    CHECK(Refusal(File(nullName.bytes)) == hs::Problem::NullName);
    Writer shortNames;
    shortNames.String("Program\\").VDword(6).String("").String("").String("");
    CHECK(Refusal(File(shortNames.bytes)) == hs::Problem::CountTooLarge);
    Writer noProgram;
    noProgram.String(std::nullopt);
    CHECK(Refusal(File(noProgram.bytes)) == hs::Problem::EmptyName);
}

// One posted event "Tick" of `format` with `count` parameters written by `parameters`, in a state of its own.
Bytes PostedFile(const char *format, uint32_t count, const std::function<void(Writer &)> &parameters)
{
    Writer w;
    Head(w, 1);
    w.String("__eventsData").Single(Object).Raw(uint64_t{0});
    w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
    w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
    w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
    w.Attribute(3, Code("pEventMsg"), std::nullopt);
    w.Attribute(0, Code("format"), format).Attribute(0, Code("isThisObject"), "0");
    w.Attribute(count, Code("params"), std::nullopt);
    parameters(w);
    return File(w.bytes);
}

std::string View(const hs::Text &text)
{
    return std::string(text.view());
}

TEST_CASE("every posted-event parameter shape the game's writer emits reads back")
{
    hs::SaveFile save;
    // a: a whole global, a global's element below its root, a copy holding a value with a child; i: a global's
    // element; e: an objectId and a global's attribute; c: a vector; b, w, p: values.
    const Bytes file = PostedFile("aaaiecbwp", 9, [](Writer &w) {
        w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
        w.Attribute(3, Code("1"), std::nullopt).Attribute(0, Code("varName"), "Ship");
        w.Attribute(1, Code("indexes"), std::nullopt).Attribute(0, Code("0"), "3");
        w.Attribute(2, Code("attributes"), std::nullopt);
        w.Attribute(0, Code("0"), "list").Attribute(0, Code("1"), "name");
        w.Attribute(1, Code("2"), std::nullopt);
        w.HoldingAttribute(1, Code("value")).VDword(kInline).Single(Int, kWild).Raw(int64_t{42}).Observers();
        w.Attribute(0, Code("name"), "Charles");
        w.Attribute(2, Code("3"), std::nullopt).Attribute(0, Code("varName"), "hero");
        w.Attribute(1, Code("indexes"), std::nullopt).Attribute(0, Code("0"), "18446744073709551615");
        w.Attribute(3, Code("4"), std::nullopt).Attribute(0, Code("objectId"), "77");
        w.Attribute(0, Code("varName"), "hero");
        w.Attribute(1, Code("attributes"), std::nullopt).Attribute(0, Code("0"), "money");
        w.Attribute(3, Code("5"), std::nullopt).Attribute(0, Code("x"), "1.5");
        w.Attribute(0, Code("y"), "-2").Attribute(0, Code("z"), "0");
        w.Attribute(1, Code("6"), std::nullopt).Attribute(0, Code("value"), "1");
        w.Attribute(1, Code("7"), std::nullopt).Attribute(0, Code("value"), "65535");
        w.Attribute(1, Code("8"), std::nullopt).Attribute(0, Code("value"), "140737488355328");
    });
    REQUIRE(Parse(file, save).empty());
    REQUIRE(save.events.posted.size() == 1);
    const auto &p = save.events.posted[0].parameters;
    REQUIRE(p.size() == 9);
    CHECK((View(p[0].variable) == "hero" && p[0].indexes.empty() && p[0].attributes.empty() && !p[0].tree));
    REQUIRE((p[1].indexes.size() == 1 && p[1].attributes.size() == 2));
    CHECK((View(p[1].variable) == "Ship" && View(p[1].indexes[0]) == "3" && View(p[1].attributes[0]) == "list" &&
           View(p[1].attributes[1]) == "name"));
    REQUIRE(p[2].tree != nullptr);
    CHECK((p[2].variable.null() && p[2].tree->held && p[2].tree->children.size() == 1 &&
           View(p[2].tree->children[0].text) == "Charles"));
    CHECK((View(p[3].variable) == "hero" && p[3].indexes.size() == 1));
    CHECK((View(p[4].objectId) == "77" && View(p[4].variable) == "hero" && p[4].attributes.size() == 1));
    CHECK((View(p[5].vector[0]) == "1.5" && View(p[5].vector[1]) == "-2" && View(p[5].vector[2]) == "0"));
    CHECK((View(p[6].value) == "1" && View(p[7].value) == "65535" && View(p[8].value) == "140737488355328"));
}

TEST_CASE("a posted-event parameter of another shape than its letter is refused")
{
    const auto one = [](const char *format, const std::function<void(Writer &)> &parameter) {
        return Refusal(PostedFile(format, 1, parameter));
    };
    // a value where an attribute is expected is fine (a copy); an attribute where a value is expected is not
    CHECK(one("l", [](Writer &w) { w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero"); }) ==
          hs::Problem::ParameterShape);
    CHECK(one("s", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("value"), "a");
              w.Attribute(0, Code("x"), "1");
          }) == hs::Problem::ParameterShape);
    CHECK(one("c", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("x"), "1").Attribute(0, Code("y"), "1");
          }) == hs::Problem::ParameterShape);
    CHECK(one("c", [](Writer &w) {
              w.Attribute(3, Code("0"), std::nullopt).Attribute(0, Code("x"), "1").Attribute(0, Code("y"), "1");
              w.Attribute(1, Code("z"), std::nullopt).Attribute(0, Code("0"), "1");
          }) == hs::Problem::NotText);
    CHECK(one("a", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("objectId"), "1");
              w.Attribute(0, Code("varName"), "hero");
          }) == hs::Problem::ParameterShape);
    CHECK(one("e", [](Writer &w) { w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero"); }) ==
          hs::Problem::ParameterShape);
    CHECK(one("i", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
              w.Attribute(1, Code("attributes"), std::nullopt).Attribute(0, Code("0"), "money");
          }) == hs::Problem::ParameterShape);
    CHECK(one("a", [](Writer &w) {
              w.Attribute(1, Code("0"), std::nullopt).Attribute(1, Code("indexes"), std::nullopt);
              w.Attribute(0, Code("0"), "1");
          }) == hs::Problem::ParameterShape);
    CHECK(one("a", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
              w.Attribute(0, Code("indexes"), std::nullopt);
          }) == hs::Problem::ParameterShape);
    for (const char *index : {"", "-1", "+1", "1x", "18446744073709551616"})
        CHECK(one("a", [&](Writer &w) {
                  w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
                  w.Attribute(1, Code("indexes"), std::nullopt).Attribute(0, Code("0"), index);
              }) == hs::Problem::IndexNotNumber);
    CHECK(one("a", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
              w.Attribute(1, Code("attributes"), std::nullopt).Attribute(0, Code("1"), "money");
          }) == hs::Problem::ListEntryName);
    CHECK(one("a", [](Writer &w) {
              w.Attribute(2, Code("0"), std::nullopt).Attribute(0, Code("varName"), "hero");
              w.Attribute(1, Code("attributes"), std::nullopt).Attribute(0, Code("0"), std::nullopt);
          }) == hs::Problem::NotText);
    CHECK(one("q", [](Writer &w) { w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "1"); }) ==
          hs::Problem::FormatLetter);
}

TEST_CASE("an event table the reader does not know is refused")
{
    const auto events = [](const std::function<void(Writer &)> &tree) {
        Writer w;
        Head(w, 1);
        w.String("__eventsData").Single(Object).Raw(uint64_t{0});
        tree(w);
        return File(w.bytes);
    };
    Writer noEvents;
    Head(noEvents, 1);
    noEvents.String("x").Single(String).String("a");
    CHECK(Refusal(File(noEvents.bytes)) == hs::Problem::NoEvents);
    Writer eventsArray;
    Head(eventsArray, 1);
    eventsArray.String("__eventsData")
        .Array(Object, 1)
        .Raw(uint64_t{0})
        .Attribute(0, Code("__eventsData"), std::nullopt);
    CHECK(Refusal(File(eventsArray.bytes)) == hs::Problem::EventsNotObject);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
              w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
              w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
              w.Attribute(2, Code("pEventMsg"), std::nullopt).Attribute(0, Code("isThisObject"), "0");
              w.Attribute(0, Code("params"), std::nullopt);
          })) == hs::Problem::MissingChild);
    // One posted event of format `format` whose parameters `parameters` writes (`count` of them).
    const auto posted = [&](const char *format, uint32_t count, const std::function<void(Writer &)> &parameters) {
        return events([&](Writer &w) {
            w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
            w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
            w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
            w.Attribute(3, Code("pEventMsg"), std::nullopt);
            w.Attribute(0, Code("format"), format).Attribute(0, Code("isThisObject"), "0");
            w.Attribute(count, Code("params"), std::nullopt);
            parameters(w);
        });
    };
    CHECK(Refusal(posted("l", 2, [](Writer &w) {
              w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "1");
              w.Attribute(1, Code("1"), std::nullopt).Attribute(0, Code("value"), "2");
          })) == hs::Problem::ParameterCount);
    CHECK(Refusal(posted("a", 1, [](Writer &w) {
              w.Attribute(3, Code("0"), std::nullopt).Attribute(0, Code("value"), "1");
              w.Attribute(0, Code("varName"), "money").Attribute(1, Code("indexes"), std::nullopt);
              w.Attribute(0, Code("0"), "2");
          })) == hs::Problem::ParameterShape);
    CHECK(Refusal(posted("l", 1, [](Writer &w) {
              w.Attribute(1, Code("0"), std::nullopt).Attribute(1, Code("value"), "1").Attribute(0, Code("1"), "x");
          })) == hs::Problem::NotText);
    Writer notObject;
    Head(notObject, 1);
    notObject.String("__eventsData").Single(String).String("a");
    CHECK(Refusal(File(notObject.bytes)) == hs::Problem::EventsNotObject);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt);
              w.Attribute(0, Code("eventTable"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
          })) == hs::Problem::DuplicateChild);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(1, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
          })) == hs::Problem::MissingChild);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), "x");
              w.Attribute(0, Code("postEventTable"), std::nullopt);
          })) == hs::Problem::GroupHoldsValue);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
              w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(2, Code("0"), std::nullopt);
              w.Attribute(0, Code("nPeriod"), std::nullopt).Attribute(0, Code("pEventName"), "Tick");
          })) == hs::Problem::NotText);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
              w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
              w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
              w.Attribute(3, Code("pEventMsg"), std::nullopt);
              w.Attribute(0, Code("format"), "l").Attribute(0, Code("isThisObject"), "0");
              w.Attribute(1, Code("params"), std::nullopt).Attribute(0, Code("0"), std::nullopt);
          })) == hs::Problem::ParameterShape);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(3, Code("__eventsData"), std::nullopt);
              w.Attribute(0, Code("eventTable"), std::nullopt).Attribute(0, Code("postEventTable"), std::nullopt);
              w.Attribute(0, Code("hero"), std::nullopt);
          })) == hs::Problem::UnknownChild);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(1, Code("eventTable"), std::nullopt);
              w.Attribute(2, Code("Tick"), std::nullopt).Attribute(0, Code("common"), std::nullopt);
              w.Attribute(1, Code("object"), std::nullopt).Attribute(0, Code("0"), std::nullopt);
              w.Attribute(0, Code("postEventTable"), std::nullopt);
          })) == hs::Problem::ObjectHandlers);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
              w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
              w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
              w.Attribute(3, Code("pEventMsg"), std::nullopt);
              w.Attribute(0, Code("format"), "ll").Attribute(0, Code("isThisObject"), "0");
              w.Attribute(1, Code("params"), std::nullopt);
              w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "1");
          })) == hs::Problem::ParameterCount);
    CHECK(Refusal(events([](Writer &w) {
              w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
              w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(2, Code("1"), std::nullopt);
              w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
          })) == hs::Problem::ListEntryName);
}

TEST_CASE("a damaged file around the state is refused")
{
    const Bytes state = StateWith(0, [](Writer &) {});
    const Bytes description = Description("a=1\r", JpegPicture());
    hs::SaveFile save;
    REQUIRE(Parse(File(state, description), save) == "");
    const auto patched = [&](size_t at, uint32_t value) {
        Bytes file = File(state, description);
        std::memcpy(file.data() + at, &value, sizeof(value));
        return file;
    };
    const Bytes good = File(state, description);
    uint32_t extOffset, packedSize;
    std::memcpy(&extOffset, good.data() + 32, 4);
    std::memcpy(&packedSize, good.data() + 44, 4);

    CHECK(Refusal(Bytes(good.begin(), good.begin() + 40)) == hs::Problem::FileTooShort);
    CHECK(Refusal(patched(40, static_cast<uint32_t>(state.size() + 1))) == hs::Problem::UnpackedSizeMismatch);
    Bytes zlibFile = File(state, description, Pack::Zlib);
    const uint32_t longer = static_cast<uint32_t>(state.size() + 1);
    std::memcpy(zlibFile.data() + 40, &longer, sizeof(longer));
    CHECK(Refusal(zlibFile) == hs::Problem::UnpackedSizeMismatch);
    CHECK(Refusal(patched(40, 0)) == hs::Problem::UnpackedSizeRange);
    CHECK(Refusal(patched(40, 0x7fffffff)) == hs::Problem::UnpackedSizeRange);
    CHECK(Refusal(patched(40, 0x8000001)) == hs::Problem::UnpackedSizeRange);
    CHECK(Refusal(patched(36, 7)) == hs::Problem::UnpackedSizeRange);
    // The most a stream can unpack to: 32768 bytes per byte of zstd (accepted, then too short), 1032 of zlib.
    CHECK(Refusal(patched(40, packedSize * 32768)) == hs::Problem::UnpackedSizeMismatch);
    Bytes zlibRatio = File(state, description, Pack::Zlib);
    uint32_t zlibPacked;
    std::memcpy(&zlibPacked, zlibRatio.data() + 44, 4);
    const uint32_t beyond = zlibPacked * 1032 + 1;
    std::memcpy(zlibRatio.data() + 40, &beyond, sizeof(beyond));
    CHECK(Refusal(zlibRatio) == hs::Problem::ImpossibleRatio);
    CHECK(Refusal(patched(40, packedSize * 32768 + 1)) == hs::Problem::ImpossibleRatio);
    CHECK(Refusal(patched(32, extOffset + 1)) == hs::Problem::ExtOffset);
    CHECK(Refusal(patched(extOffset, 1)) == hs::Problem::DescriptionPackedSize);
    CHECK(Refusal(patched(36, static_cast<uint32_t>(description.size() + 1))) == hs::Problem::UnpackedSizeMismatch);
    CHECK(Refusal(patched(36, 4)) == hs::Problem::UnpackedSizeRange);
    // Sums that wrap in 32 bits: extOffset 8 from a packed size of 2^32 - 40, and description sizes of 2^32 - 4 and 16
    // that would fill its 20 bytes.
    Bytes wrapped = patched(32, 8);
    const uint32_t wrapping = 0xffffffd8;
    std::memcpy(wrapped.data() + 44, &wrapping, sizeof(wrapping));
    CHECK(Refusal(wrapped) == hs::Problem::ExtOffset);
    Writer sizes32;
    sizes32.Raw(uint32_t{0xfffffffc}).Raw(uint32_t{16}).Raw(uint64_t{0}).Raw(uint32_t{0});
    CHECK(Refusal(File(state, sizes32.bytes)) == hs::Problem::DescriptionSizes);
    Bytes notPacked = good;
    notPacked[48] = 'x';
    CHECK(Refusal(notPacked) == hs::Problem::UnknownCompression);

    // Two zstd frames where one is expected, and a zlib stream followed by a stray byte.
    Bytes twoFrames = Zstd(state);
    const Bytes empty = Zstd(Bytes{'\0'});
    twoFrames.insert(twoFrames.end(), empty.begin(), empty.end());
    Writer header;
    char info[32] = "ver 1.5.0";
    for (char c : info)
        header.Raw(c);
    const auto wrap = [&](const Bytes &packed, uint32_t rawSize) {
        const Bytes packedDescription = Zstd(description);
        Writer w = header;
        w.Raw(static_cast<uint32_t>(48 + packed.size())).Raw(static_cast<uint32_t>(description.size()));
        w.Raw(rawSize).Raw(static_cast<uint32_t>(packed.size()));
        w.bytes.insert(w.bytes.end(), packed.begin(), packed.end());
        w.Raw(static_cast<uint32_t>(packedDescription.size()));
        w.bytes.insert(w.bytes.end(), packedDescription.begin(), packedDescription.end());
        return w.bytes;
    };
    CHECK(Refusal(wrap(twoFrames, static_cast<uint32_t>(state.size()))) == hs::Problem::NotOneFrame);
    Bytes trailing = Zlib(state);
    trailing.push_back('\0');
    CHECK(Refusal(wrap(trailing, static_cast<uint32_t>(state.size()))) == hs::Problem::BytesAfterStream);
    Bytes cut = Zlib(state);
    cut.resize(cut.size() - 4);
    CHECK(Refusal(wrap(cut, static_cast<uint32_t>(state.size()))) == hs::Problem::UnpackedSizeMismatch);
}

TEST_CASE("a description the reader cannot take is refused")
{
    const Bytes state = StateWith(0, [](Writer &) {});
    const auto refusal = [&](const Bytes &description) { return Refusal(File(state, description)); };
    CHECK(refusal(Description("a=1\r", Bytes(256 * 256 * 4, '\0'))) == hs::Problem::OldestPicture);
    CHECK(refusal(Description("a=1\r", Bytes(1000, '\0'))) == hs::Problem::UnknownPicture);
    CHECK(refusal(Description("a=1\rnot a pair\r", {})) == hs::Problem::NotKeyValue);
    CHECK(refusal(Description("a=1\ra=2\r", {})) == hs::Problem::DuplicateKey);
    // The game marks its oldest saves by the picture's size alone, whatever the bytes.
    Bytes jpegOfOldestSize(256 * 256 * 4, '\0');
    std::copy_n(JpegPicture().begin(), 3, jpegOfOldestSize.begin());
    CHECK(refusal(Description("a=1\r", jpegOfOldestSize)) == hs::Problem::OldestPicture);
    CHECK(refusal(Description("=1\r", {})) == hs::Problem::NotKeyValue);
    CHECK(refusal(Description("a=1", Bytes{'\xff', '\xd8', '\0', '\0'})) == hs::Problem::UnknownPicture);
    Writer innerZero;
    innerZero.Raw(uint32_t{7}).Raw(uint32_t{0}).Raw('a').Raw('=').Raw('1').Raw('\0').Raw('b').Raw('=').Raw('\0');
    CHECK(refusal(innerZero.bytes) == hs::Problem::DescriptionText);
    Writer sizes;
    sizes.Raw(uint32_t{4}).Raw(uint32_t{0}).Raw('a').Raw('=').Raw('1').Raw('\0').Raw('x');
    CHECK(refusal(sizes.bytes) == hs::Problem::DescriptionSizes);
    Writer noZero;
    noZero.Raw(uint32_t{3}).Raw(uint32_t{0}).Raw('a').Raw('=').Raw('1');
    CHECK(refusal(noZero.bytes) == hs::Problem::DescriptionText);
}

// A save list reads the description of every file: its time must grow with the number of keys, not its square.
TEST_CASE("a description of many keys is read in time linear in their number")
{
    const auto seconds = [](size_t keys) {
        std::string lines;
        for (size_t key = 0; key < keys; ++key)
            lines += "key" + std::to_string(key) + "=v\r";
        const Bytes file = File(StateWith(0, [](Writer &) {}), Description(lines, {}), Pack::Zlib, Pack::Zlib);
        double best = 1e9;
        for (int run = 0; run < 3; ++run)
        {
            hs::Description description;
            hs::Error error;
            const auto start = std::chrono::steady_clock::now();
            REQUIRE(hs::parseDescription(file, description, error));
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
            REQUIRE(description.entries.size() == keys);
        }
        return best;
    };
    // Eight times the keys: about eight times the time when linear, 64 when quadratic.
    const double small = seconds(5000), large = seconds(40000);
    INFO("5,000 keys " << small << " s, 40,000 keys " << large << " s");
    CHECK(large < 24 * small);
}

TEST_CASE("every prefix of a file, of its state and of its description is refused")
{
    const Bytes state = EveryKind();
    const Bytes description = Description("savever=150\rlocname=Port\r", JpegPicture());
    const Bytes file = File(state, description);
    hs::SaveFile save;
    REQUIRE(Parse(file, save) == "");
    hs::Error error;
    for (size_t size = 0; size < file.size(); ++size)
    {
        INFO("file prefix " << size);
        CHECK_FALSE(hs::parse(Bytes(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)), save, error));
    }
    for (size_t size = 1; size < state.size(); ++size)
    {
        INFO("state prefix " << size);
        CHECK_FALSE(hs::parse(File(Bytes(state.begin(), state.begin() + size), description), save, error));
    }
    for (size_t size = 1; size < description.size(); ++size)
    {
        INFO("description prefix " << size);
        CHECK_FALSE(hs::parse(File(state, Bytes(description.begin(), description.begin() + size)), save, error));
    }
}
