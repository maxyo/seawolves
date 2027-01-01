#pragma once

#include "controls.h"

#include <string_view>
#include <vector>

struct ControlKeyBuffer
{
  public:
    ControlKeyBuffer();
    ~ControlKeyBuffer();

    void Reset();
    // One character (UTF-8, at most four bytes): of a key (`bSystem`) or of text.
    void AddKey(std::string_view character, bool bSystem);
    // Typed text, each character a key of its own: an input method confirms a whole word at once.
    void AddText(std::string_view text);
    int32_t GetBufferLength()
    {
        return pcBuffer_.size();
    }

    // FIXME: Not good
    const KeyDescr *c_str()
    {
        return pcBuffer_.data();
    }

    std::vector<KeyDescr> pcBuffer_;
};
