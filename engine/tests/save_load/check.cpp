// The sea's saved state (core save_load.h): what the modules write reads back, and a damaged one reads as zeros,
// never outside its bytes.
#include "core_fake.hpp"

#include "save_load.h"

#include <catch2/catch.hpp>

#include <array>
#include <functional>
#include <string>

namespace
{
storm::test::FakeCore fake;

// The scripts' oSeaSave object, given at SeaLoad_GetPointer.
struct SeaSave
{
    VDATA &object = fake.scripts.variable("oSeaSave", VAR_OBJECT);
    SeaSave()
    {
        fake.messageEvent = [this](std::string_view name, MESSAGE &) {
            CHECK(name == "SeaLoad_GetPointer");
            return &object;
        };
    }
    std::string Text()
    {
        return object.GetAClass()->GetAttribute("save");
    }
};
} // namespace
Core &core = fake;

TEST_CASE("the sea's state reads back")
{
    SeaSave save;
    const std::array<uint32_t, 3> structure{1, 2, 3};
    {
        CSaveLoad out;
        out.CreateWrite();
        out.SaveFloat(9.81f);
        out.SaveString("OurGroup");
        out.SaveString("");
        out.SaveBuffer(reinterpret_cast<const char *>(structure.data()), sizeof(structure));
        out.SaveBuffer(reinterpret_cast<const char *>(structure.data()), sizeof(structure));
        out.SaveLong(-5);
    }
    CHECK(save.Text().starts_with("00000039"));
    CSaveLoad in;
    in.CreateLoad();
    CHECK(in.LoadFloat() == 9.81f);
    CHECK(in.LoadString() == "OurGroup");
    CHECK(in.LoadString().empty());
    std::array<uint32_t, 3> read{};
    in.Load2Buffer(&read);
    CHECK(read == structure);
    uint32_t other[4] = {};
    CHECK_FALSE(in.LoadBuffer(other, sizeof(other)));
    CHECK(in.LoadLong() == -5);
}

TEST_CASE("a damaged sea reads as zeros")
{
    SeaSave save;
    const auto open = [&](CSaveLoad &in, const char *text) {
        save.object.GetAClass()->SetAttribute("save", text);
        in.CreateLoad();
    };
    std::array<uint32_t, 3> read{7, 7, 7};
    for (const char *text : {"", "ffffffff", "00000004010000", "0000000401000000zz"})
    {
        CSaveLoad in;
        open(in, text);
        CHECK(in.LoadDword() == 0);
        CHECK(in.LoadString().empty());
    }
    {
        CSaveLoad in; // a word of which two bytes are left
        open(in, "00000002abcd");
        CHECK(in.LoadDword() == 0);
    }
    {
        CSaveLoad in; // a text longer than what is left
        open(in, "00000006ffffff7f4142");
        CHECK(in.LoadString().empty());
        CHECK(in.LoadLong() == 0);
    }
    {
        CSaveLoad in; // a structure of 16 bytes, read into 12
        open(in, "000000141000000001010101010101010101010101010101");
        in.Load2Buffer(&read);
        CHECK(read == std::array<uint32_t, 3>{});
    }
    {
        CSaveLoad in; // more things than there are bytes
        open(in, "00000005ffffffff01");
        CHECK(in.LoadCount() == 0);
    }
}
