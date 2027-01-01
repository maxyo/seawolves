#include "key_buffer.h"

#include <catch2/catch.hpp>

#include <string>

namespace
{
std::vector<std::string> Characters(const ControlKeyBuffer &buffer)
{
    std::vector<std::string> out;
    for (const KeyDescr &key : buffer.pcBuffer_)
        out.emplace_back(key.ucVKey.b, key.ucVKey.l);
    return out;
}
} // namespace

TEST_CASE("text confirmed at once is as many keys as it has characters")
{
    ControlKeyBuffer buffer;
    buffer.AddText("a\xD0\xB4\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C\xF0\x9F\x98\x80");
    CHECK(Characters(buffer) == std::vector<std::string>{"a", "\xD0\xB4", "\xE4\xBD\xA0", "\xE5\xA5\xBD", "\xE4\xB8\x96",
                                                         "\xE7\x95\x8C", "\xF0\x9F\x98\x80"});
    for (const KeyDescr &key : buffer.pcBuffer_)
        CHECK_FALSE(key.bSystem);
    CHECK(buffer.pcBuffer_[0].ucVKey.c == 'a');
}

TEST_CASE("bytes that are no text stay within a key")
{
    ControlKeyBuffer buffer;
    buffer.AddText(std::string(31, '\x80'));
    for (const KeyDescr &key : buffer.pcBuffer_)
        CHECK(key.ucVKey.l <= 4);
    buffer.Reset();
    buffer.AddText("");
    CHECK(buffer.GetBufferLength() == 0);
}
