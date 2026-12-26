#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace storm
{
// Bytes as lower-case hexadecimal digits, two per byte.
inline std::string ToHex(std::string_view bytes)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes)
    {
        text += digits[byte >> 4];
        text += digits[byte & 15];
    }
    return text;
}

// ToHex's text back to bytes; nothing for an odd length or a character that is no lower-case hex digit.
inline std::optional<std::string> FromHex(std::string_view text)
{
    if (text.size() % 2)
        return std::nullopt;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    std::string bytes;
    bytes.reserve(text.size() / 2);
    for (size_t i = 0; i < text.size(); i += 2)
    {
        const int high = digit(text[i]), low = digit(text[i + 1]);
        if (high < 0 || low < 0)
            return std::nullopt;
        bytes += static_cast<char>((high << 4) | low);
    }
    return bytes;
}

// The text the sea keeps its state in (core save_load.h): the number of bytes as eight digits, then the bytes.
inline std::string ToSizedHex(std::string_view bytes)
{
    const auto size = static_cast<uint32_t>(bytes.size());
    const char big[] = {static_cast<char>(size >> 24), static_cast<char>(size >> 16), static_cast<char>(size >> 8),
                        static_cast<char>(size)};
    return ToHex({big, sizeof(big)}) + ToHex(bytes);
}

// ToSizedHex's text back to bytes; nothing when it is not one or holds another number of bytes than it says.
inline std::optional<std::string> FromSizedHex(std::string_view text)
{
    const auto size = FromHex(text.substr(0, 8));
    if (!size || size->size() != 4)
        return std::nullopt;
    uint32_t count = 0;
    for (const unsigned char byte : *size)
        count = count << 8 | byte;
    if (text.size() - 8 != uint64_t{count} * 2)
        return std::nullopt;
    return FromHex(text.substr(8));
}
} // namespace storm
