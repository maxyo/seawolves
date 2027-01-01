#include "key_buffer.h"

#include <cstring>

ControlKeyBuffer::ControlKeyBuffer()
{
}

ControlKeyBuffer::~ControlKeyBuffer()
{
}

void ControlKeyBuffer::Reset()
{
    pcBuffer_.clear();
}

void ControlKeyBuffer::AddKey(std::string_view character, bool bSystem)
{
    KeyDescr key;
    character = character.substr(0, sizeof(key.ucVKey.b));
    std::memcpy(key.ucVKey.b, character.data(), character.size());
    key.ucVKey.l = static_cast<int>(character.size());
    key.bSystem = bSystem;

    pcBuffer_.push_back(key);
}

void ControlKeyBuffer::AddText(std::string_view text)
{
    while (!text.empty())
    {
        size_t size = 1;
        while (size < text.size() && size < sizeof(utf8::u8_char::b) && !isutf(text[size]))
            ++size;
        AddKey(text.substr(0, size), false);
        text.remove_prefix(size);
    }
}
