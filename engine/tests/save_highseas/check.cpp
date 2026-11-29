// The reader of the newer game's save format (src/libs/save_highseas) on files the test writer makes: every value
// kind read back, every refusal, every truncation.
#include "writer.hpp"

#include "storm/save_highseas/save_file.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <functional>
#include <limits>

using namespace fixture;
namespace hs = storm::save_highseas;
using Catch::Matchers::Contains;

namespace
{
std::string Parse(const Bytes &file, hs::SaveFile &save)
{
    std::string error;
    return hs::parse(file, save, error) ? std::string() : error;
}

std::string Refusal(const Bytes &file)
{
    hs::SaveFile save;
    std::string error;
    REQUIRE_FALSE(hs::parse(file, save, error));
    REQUIRE_FALSE(error.empty());
    return error;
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
    std::string error;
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
        const char *reason;
        uint32_t variables;
        std::function<void(Writer &)> write;
    };
    const Case cases[] = {
        {"unknown value type", 1, [](Writer &w) { w.String("x").Header(0x99, kHeader, 0).Raw(int64_t{0}); }},
        {"kstring", 1, [](Writer &w) { w.String("x").Header(KString, kHeader, 0).String("a"); }},
        {"unknown header flags", 1,
         [](Writer &w) { w.String("x").Header(Int, kHeader | kWide | 0x20, 0).Raw(int64_t{0}); }},
        {"without 0x8", 1, [](Writer &w) { w.String("x").Header(String, 0x10, 0).String("a"); }},
        {"run time", 1, [](Writer &w) { w.String("x").Header(String, kHeader | 1, 0).String("a"); }},
        {"without flag 0x2", 1, [](Writer &w) { w.String("x").Header(Int, kHeader, 0).Raw(int64_t{0}); }},
        {"positive form", 1, [](Writer &w) { w.String("x").Header(String, kHeader, 1).String("a"); }},
        {"global variable marked wild", 1, [](Writer &w) { w.String("x").Single(String, kWild).String("a"); }},
        {"without the wild flag", 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(kInline).Single(Int).Raw(int64_t{1}); }},
        {"bool value", 1, [](Writer &w) { w.String("x").Single(Bool).Raw(int64_t{2}); }},
        {"no terminating zero", 1, [](Writer &w) { w.String("x").Single(String).VDword(2).Raw('a').Raw('b'); }},
        {"zero byte inside", 1, [](Writer &w) { w.String("x").Single(String).VDword(3).Raw('a').Raw('\0').Raw('\0'); }},
        {"not in the name table", 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).Attribute(0, 0x12345678, "a"); }},
        {"attribute holds 2", 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).VDword(0).VDword(Code("hero")).VDword(2); }},
        {"held value marker", 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0}).HoldingAttribute(0, Code("hero")).VDword(kEmpty);
         }},
        {"observers", 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0}).VDword(0).VDword(Code("hero")).VDword(0).String("a");
             w.VDword(1).String("Fn");
         }},
        {"not written yet", 1, [](Writer &w) { w.String("x").Single(Ref).VDword(kEarlier).VDword(0); }},
        {"by index", 1, [](Writer &w) { w.String("x").Single(Ref).VDword(0x100000).VDword(0); }},
        {"reference name is empty", 1,
         [](Writer &w) { w.String("x").Single(Ref).VDword(kByName).VDword(0).String(std::nullopt); }},
        {"saved twice", 2,
         [](Writer &w) {
             w.String("x").Single(String).String("a");
             w.String("x").Single(String).String("b");
         }},
        {"variable name is empty", 1, [](Writer &w) { w.String("").Single(String).String("a"); }},
        {"after the last variable", 1, [](Writer &w) { w.String("x").Single(String).String("a").Raw('\0'); }},
        {"elements do not fit", 1, [](Writer &w) { w.String("x").Array(Int, 3).Raw(int64_t{0}).Raw(int64_t{0}); }},
        {"child attributes do not fit", 1,
         [](Writer &w) { w.String("x").Single(Object).Raw(uint64_t{0}).Attribute(100000, Code("hero"), "a"); }},
        {"variables do not fit", 100000, [](Writer &) {}},
        {"values nested deeper", 1,
         [](Writer &w) {
             w.String("x").Single(Ref);
             for (int depth = 0; depth < 600; ++depth)
                 w.VDword(kInline).Single(Ref, kWild);
             w.VDword(kEmpty);
         }},
        {"attributes nested deeper", 1,
         [](Writer &w) {
             w.String("x").Single(Object).Raw(uint64_t{0});
             for (int depth = 0; depth < 600; ++depth)
                 w.Attribute(1, Code("hero"), std::nullopt);
             w.Attribute(0, Code("hero"), std::nullopt);
         }},
    };
    for (const auto &c : cases)
    {
        INFO(c.reason);
        CHECK_THAT(Refusal(File(StateWith(c.variables, c.write))), Contains(c.reason));
    }
}

TEST_CASE("a damaged head is refused")
{
    Writer duplicate;
    duplicate.String("Program\\").VDword(2).String("Hero").String("hero");
    CHECK_THAT(Refusal(File(duplicate.bytes)), Contains("twice"));
    Writer nullName;
    nullName.String("Program\\").VDword(1).String(std::nullopt).VDword(0);
    CHECK_THAT(Refusal(File(nullName.bytes)), Contains("null name"));
    Writer noProgram;
    noProgram.String(std::nullopt);
    CHECK_THAT(Refusal(File(noProgram.bytes)), Contains("program directory is empty"));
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
    CHECK_THAT(Refusal(File(noEvents.bytes)), Contains("no __eventsData"));
    Writer notObject;
    Head(notObject, 1);
    notObject.String("__eventsData").Single(String).String("a");
    CHECK_THAT(Refusal(File(notObject.bytes)), Contains("not one object"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt);
                   w.Attribute(0, Code("eventTable"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
               })),
               Contains("written twice"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(1, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
               })),
               Contains("missing"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), "x");
                   w.Attribute(0, Code("postEventTable"), std::nullopt);
               })),
               Contains("a group holds a value"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
                   w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(2, Code("0"), std::nullopt);
                   w.Attribute(0, Code("nPeriod"), std::nullopt).Attribute(0, Code("pEventName"), "Tick");
               })),
               Contains("not a text without children"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
                   w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
                   w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
                   w.Attribute(3, Code("pEventMsg"), std::nullopt);
                   w.Attribute(0, Code("format"), "l").Attribute(0, Code("isThisObject"), "0");
                   w.Attribute(1, Code("params"), std::nullopt).Attribute(0, Code("0"), std::nullopt);
               })),
               Contains("neither a value nor a variable"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(3, Code("__eventsData"), std::nullopt);
                   w.Attribute(0, Code("eventTable"), std::nullopt).Attribute(0, Code("postEventTable"), std::nullopt);
                   w.Attribute(0, Code("hero"), std::nullopt);
               })),
               Contains("unknown child"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(1, Code("eventTable"), std::nullopt);
                   w.Attribute(2, Code("Tick"), std::nullopt).Attribute(0, Code("common"), std::nullopt);
                   w.Attribute(1, Code("object"), std::nullopt).Attribute(0, Code("0"), std::nullopt);
                   w.Attribute(0, Code("postEventTable"), std::nullopt);
               })),
               Contains("handlers of objects"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
                   w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(3, Code("0"), std::nullopt);
                   w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
                   w.Attribute(3, Code("pEventMsg"), std::nullopt);
                   w.Attribute(0, Code("format"), "ll").Attribute(0, Code("isThisObject"), "0");
                   w.Attribute(1, Code("params"), std::nullopt);
                   w.Attribute(1, Code("0"), std::nullopt).Attribute(0, Code("value"), "1");
               })),
               Contains("parameters for format"));
    CHECK_THAT(Refusal(events([](Writer &w) {
                   w.Attribute(2, Code("__eventsData"), std::nullopt).Attribute(0, Code("eventTable"), std::nullopt);
                   w.Attribute(1, Code("postEventTable"), std::nullopt).Attribute(2, Code("1"), std::nullopt);
                   w.Attribute(0, Code("nPeriod"), "1").Attribute(0, Code("pEventName"), "Tick");
               })),
               Contains("list entry 0"));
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

    CHECK_THAT(Refusal(Bytes(good.begin(), good.begin() + 40)), Contains("shorter than the header"));
    CHECK_THAT(Refusal(patched(40, static_cast<uint32_t>(state.size() + 1))),
               Contains("not " + std::to_string(state.size() + 1)));
    Bytes zlibFile = File(state, description, Pack::Zlib);
    const uint32_t longer = static_cast<uint32_t>(state.size() + 1);
    std::memcpy(zlibFile.data() + 40, &longer, sizeof(longer));
    CHECK_THAT(Refusal(zlibFile), Contains("not " + std::to_string(longer)));
    CHECK_THAT(Refusal(patched(40, 0)), Contains("out of range"));
    CHECK_THAT(Refusal(patched(40, 0x7fffffff)), Contains("out of range"));
    CHECK_THAT(Refusal(patched(40, packedSize * 32768 + 1)), Contains("cannot come from"));
    CHECK_THAT(Refusal(patched(32, extOffset + 1)), Contains("not the end of the packed state"));
    CHECK_THAT(Refusal(patched(extOffset, 1)), Contains("is not the"));
    CHECK_THAT(Refusal(patched(36, static_cast<uint32_t>(description.size() + 1))), Contains("description"));
    CHECK_THAT(Refusal(patched(36, 4)), Contains("shorter than the description's sizes"));
    Bytes notPacked = good;
    notPacked[48] = 'x';
    CHECK_THAT(Refusal(notPacked), Contains("neither zstd nor zlib"));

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
    CHECK_THAT(Refusal(wrap(twoFrames, static_cast<uint32_t>(state.size()))), Contains("not one zstd frame"));
    Bytes trailing = Zlib(state);
    trailing.push_back('\0');
    CHECK_THAT(Refusal(wrap(trailing, static_cast<uint32_t>(state.size()))), Contains("follow the stream"));
    Bytes cut = Zlib(state);
    cut.resize(cut.size() - 4);
    CHECK_THAT(Refusal(wrap(cut, static_cast<uint32_t>(state.size()))), Contains("zlib"));
}

TEST_CASE("a description the reader cannot take is refused")
{
    const Bytes state = StateWith(0, [](Writer &) {});
    const auto refusal = [&](const Bytes &description) { return Refusal(File(state, description)); };
    CHECK_THAT(refusal(Description("a=1\r", Bytes(256 * 256 * 4, '\0'))), Contains("256x256"));
    CHECK_THAT(refusal(Description("a=1\r", Bytes(1000, '\0'))), Contains("neither JPEG nor 960x540"));
    CHECK_THAT(refusal(Description("a=1\rnot a pair\r", {})), Contains("is not key=value"));
    CHECK_THAT(refusal(Description("a=1\ra=2\r", {})), Contains("written twice"));
    Writer sizes;
    sizes.Raw(uint32_t{4}).Raw(uint32_t{0}).Raw('a').Raw('=').Raw('1').Raw('\0').Raw('x');
    CHECK_THAT(refusal(sizes.bytes), Contains("do not fill"));
    Writer noZero;
    noZero.Raw(uint32_t{3}).Raw(uint32_t{0}).Raw('a').Raw('=').Raw('1');
    CHECK_THAT(refusal(noZero.bytes), Contains("zero byte"));
}

TEST_CASE("every prefix of a file, of its state and of its description is refused")
{
    const Bytes state = EveryKind();
    const Bytes description = Description("savever=150\rlocname=Port\r", JpegPicture());
    const Bytes file = File(state, description);
    hs::SaveFile save;
    REQUIRE(Parse(file, save) == "");
    std::string error;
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
