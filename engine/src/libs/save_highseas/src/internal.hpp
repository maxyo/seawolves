#pragma once

#include "storm/save_highseas/save_file.hpp"

#include <string>
#include <vector>

namespace storm::save_highseas
{
// Takes the unpacked state bytes into `state` and reads them.
bool readState(std::vector<char> bytes, State &state, std::string &error);
bool readEvents(const State &state, Events &events, std::string &error);
} // namespace storm::save_highseas
