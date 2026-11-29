#pragma once

#include "storm/save_highseas/save_file.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace storm::save_highseas
{
// Takes the unpacked state bytes into `state` and reads them.
bool readState(std::vector<char> bytes, State &state, Error &error);
bool readEvents(const State &state, Events &events, Error &error);

// File text for an error, in quotes: its first 64 bytes, control bytes as \xHH, the length when it is longer.
std::string quote(std::string_view text);

// Sets `error` and returns false.
bool refuse(Error &error, Section section, Problem problem, size_t offset, std::string text);
} // namespace storm::save_highseas
