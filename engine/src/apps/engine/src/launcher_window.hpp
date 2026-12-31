#pragma once

#include "launcher.hpp"

#include <filesystem>

namespace storm::launcher
{
// Shows the launcher in a window of its own, by the interface's `pack`, until the player starts a game
// (Launcher::Started) or closes it. Throws std::runtime_error when it cannot be shown.
void Show(Launcher &launcher, const std::filesystem::path &pack);
} // namespace storm::launcher
