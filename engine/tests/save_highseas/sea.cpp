// The sea battle of the newer game's saves (sea_state.hpp): a made-up one is written in that game's layout and in this
// engine's side by side, every word its own number, and the first must turn into the second.
#include "writer.hpp"

#include "hex.hpp"
#include "storm/save_highseas/sea_state.hpp"

#include <catch2/catch.hpp>

#include <cmath>
#include <functional>

using namespace fixture;
namespace hs = storm::save_highseas;

namespace
{
struct Sea
{
    explicit Sea(uint32_t layout) : version(layout)
    {
        Captains();
        Cameras();
        Word(0);
        Word(2); // two balls of the second kind
        Ball("");
        Ball("Ball_Event");
        Word(0);
        Word(0);
        Word(2); // two groups, the second without ships
        Group(2);
        Group(0);
        cut = theirs.bytes.size();
        Words(40); // the forts and what follows them
    }

    std::string Theirs() const
    {
        char header[16];
        std::snprintf(header, sizeof(header), "ffffffff%.4x", version);
        return (version ? header : "") + storm::ToSizedHex({theirs.bytes.data(), theirs.bytes.size()});
    }

    std::string Ours() const
    {
        return storm::ToSizedHex({ours.bytes.data(), ours.bytes.size()});
    }

    // both layouts
    template <typename T> void Both(T value)
    {
        theirs.Raw(value);
        ours.Raw(value);
    }
    void Word(uint32_t value)
    {
        Both(value);
    }
    void Words(int count)
    {
        for (int i = 0; i < count; ++i)
            Word(Next());
    }
    void Text(std::string_view text)
    {
        Text(theirs, text);
        Text(ours, text);
    }
    void Pointer(std::string_view kind)
    {
        Words(1);
        Text(kind);
    }
    void Structure(uint32_t bytes)
    {
        Word(bytes);
        Words(static_cast<int>(bytes / 4));
    }

    // the game's layout only
    void Skipped(int words)
    {
        for (int i = 0; i < words; ++i)
            theirs.Raw(Next());
    }
    void SkippedText(std::string_view text)
    {
        Text(theirs, text);
    }
    void SkippedStructure(uint32_t bytes)
    {
        theirs.Raw(bytes);
        Skipped(static_cast<int>(bytes / 4));
    }

    static void Text(Writer &w, std::string_view text)
    {
        w.Raw(static_cast<uint32_t>(text.empty() ? 0 : text.size() + 1));
        w.bytes.insert(w.bytes.end(), text.begin(), text.end());
        if (!text.empty())
            w.Raw('\0');
    }
    uint32_t Next()
    {
        return ++last;
    }

    void Captains()
    {
        Words(1);
        Word(3);
        Structure(3 * 3 * 4);
        Pointer("seacameras");
        for (int list = 0; list < 2; ++list)
        {
            Word(3);
            for (int captain = 0; captain < 3; ++captain)
                Pointer("character");
        }
    }

    void Cameras()
    {
        Words(32);
        Pointer("character");
        Words(11);
        Structure(96);
        Words(29);
        Structure(16);
        Words(5);
        Pointer("character");
        SkippedStructure(96);
        Skipped(15);
        SkippedStructure(16);
        Skipped(4);
        SkippedText("character");
    }

    void Ball(std::string_view event)
    {
        Words(8);
        Text(event);
        Words(13);
        SkippedText("cannonl");
    }

    void Group(int ships)
    {
        Pointer("character");
        for (const char *text : {"OurGroup", "", "Follow", "", "war"})
            Text(text);
        Words(7);
        Word(static_cast<uint32_t>(ships));
        for (int ship = 0; ship < ships; ++ship)
            Ship(ship == 0);
    }

    void Ship(bool player)
    {
        Pointer("character");
        Pointer("ship");
        Words(2);
        Text("Lugger1");
        Words(5);
        Structure(16 * 16 * 28);
        Words(3);
        Structure(156);
        Words(15);
        Structure(60);
        Words(6);
        Structure(512);
        Words(3);
        Structure(104);
        Structure(152);
        for (const int parts : {3, 2}) // masts, hull parts
        {
            Word(static_cast<uint32_t>(parts));
            Words(parts * 9);
        }
        Word(2); // fires
        for (int fire = 0; fire < 2; ++fire)
        {
            Words(6);
            for (const char *text : {"smoke", "", "sound"})
                Text(text);
        }

        Pointer("character");
        Words(2);
        Cannons();
        Word(player);
        if (player)
            Aim();
        theirs.Raw(uint32_t{5}); // stopped, and a flag of the game's own
        ours.Raw(uint32_t{1});
        Words(11 + 12 + 1);
        for (int task = 0; task < 2; ++task)
        {
            Words(2);
            Pointer("character");
            Words(3);
        }
        Word(4);
        Words(4 * 3 + 5 + 15);
    }

    void Cannons()
    {
        if (version > 0)
            theirs.Raw(uint32_t{0xffffffff}).Raw(uint32_t{2});
        Words(3);
        Word(2);
        for (int board = 0; board < 2; ++board)
        {
            Text(board ? "cannonr" : "cannonl");
            const float zone = 1.0f + static_cast<float>(board) / 2;
            theirs.Raw(zone);
            ours.Raw(zone * 0.75f);
            Words(5);
            theirs.Raw(std::cos(zone / 2));
            ours.Raw(std::cos(zone * 0.75f / 2));
            if (version > 0)
            {
                theirs.Raw(static_cast<uint32_t>(board));
                if (board)
                    SkippedText("target");
                Skipped(1);
            }
            Words(3);
            if (version > 1)
                Skipped(1);
            Words(3);
            if (version > 4)
                Skipped(4);
            Word(3);
            Words(3 * 19);
        }
    }

    void Aim()
    {
        ours.Raw(uint32_t{0}).Raw(0.0f);
        Words(1);
        if (version < 4)
            return;
        Skipped(10);
        SkippedText("cannonr");
        Skipped(4 + 3 + 33 + 7 + (version >= 6 ? 1 : 0));
        theirs.Raw(uint32_t{2});
        for (int target = 0; target < 2; ++target)
        {
            Skipped(3);
            for (int point = 0; point < 3; ++point)
                SkippedStructure(12);
            Skipped(12);
        }
    }

    Writer theirs, ours;
    size_t cut = 0; // where the forts begin
    uint32_t version, last = 1000;
};

std::string Refusal(const std::string &text)
{
    std::string ours;
    hs::Error error;
    REQUIRE_FALSE(hs::convertSeaState(text, ours, error));
    CHECK(error.section == hs::Section::SeaState);
    return error.text;
}
} // namespace

TEST_CASE("each layout of the game's sea turns into this engine's")
{
    const uint32_t version = GENERATE(0u, 1u, 2u, 3u, 4u, 5u, 6u);
    CAPTURE(version);
    const Sea sea(version);
    std::string ours;
    hs::Error error;
    const bool converted = hs::convertSeaState(sea.Theirs(), ours, error);
    INFO(error.text);
    REQUIRE(converted);
    CHECK((ours == sea.Ours()));
}

TEST_CASE("a sea cut short, or not one, is refused")
{
    const Sea sea(hs::kSeaStateVersion);
    const std::string_view bytes(sea.theirs.bytes.data(), sea.cut);
    std::string ours;
    hs::Error error;
    for (size_t size = 0; size < bytes.size(); size += size < 2000 ? 1 : 97)
        if (hs::convertSeaState("ffffffff0006" + storm::ToSizedHex(bytes.substr(0, size)), ours, error))
            FAIL("cut at " << size);

    CHECK(Refusal("ffffffff0007" + storm::ToSizedHex(bytes)).find("version 7") != std::string::npos);
    for (const char *text : {"", "ffff", "ffffffff", "ffffffff00", "ffffffff00g6", "ffffffff0006", "00000002ab",
                             "00000001abcd", "00000001zz"})
        Refusal(text);

    // a structure of another size, a text without its end, a pointer to another thing
    std::string damaged(bytes);
    const auto structure = damaged.find(std::string("\x00\x1c\x00\x00", 4));
    REQUIRE(structure != std::string::npos);
    damaged[structure] = 4;
    CHECK(Refusal("ffffffff0006" + storm::ToSizedHex(damaged)).find("7168 belong") != std::string::npos);
    damaged = bytes;
    damaged[damaged.find("OurGroup") + 8] = 'x';
    CHECK(Refusal("ffffffff0006" + storm::ToSizedHex(damaged)).find("only zero") != std::string::npos);
    damaged = bytes;
    damaged[damaged.find("seacameras")] = 'S';
    CHECK(Refusal("ffffffff0006" + storm::ToSizedHex(damaged)).find("seacameras") != std::string::npos);
}

TEST_CASE("the sea of a whole save is replaced where the scripts keep it")
{
    const Sea sea(hs::kSeaStateVersion);
    const std::string theirs = sea.Theirs();
    const auto load = [](std::string_view text, hs::State &state, hs::Error &error) {
        Writer w;
        Head(w, 2, "main.c", {"oSeaSave", "save"});
        EmptyEvents(w);
        w.String("oSeaSave").Single(Object).Raw(uint64_t{0});
        w.Attribute(1, 0x9fa50000, std::nullopt).Attribute(0, 0x98c50000, text);
        hs::Events events;
        const bool read = hs::parseState(w.bytes, state, events, error);
        INFO(error.text);
        REQUIRE(read);
        return hs::convertSeaState(state, error);
    };
    hs::State state;
    hs::Error error;
    REQUIRE(load(theirs, state, error));
    const auto text = [](const hs::State &from) {
        return std::get<std::vector<hs::Object>>(from.variables.back().value.elements).front().root.children[0].text;
    };
    CHECK((text(state).view() == sea.Ours()));
    const hs::State moved = std::move(state);
    CHECK((text(moved).view() == sea.Ours()));

    hs::State damaged;
    CHECK_FALSE(load(theirs.substr(0, theirs.size() / 2), damaged, error));
}
