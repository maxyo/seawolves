#pragma once

// The desktop's settings screen: every option of the one table (graphics_options.hpp) for any game, opened and closed
// by F8 over the game's frame (README.md, "Graphics options"). Not on Android, where the application's settings decide.

namespace storm::render::settings_screen
{
// Game thread, once per frame before the engine's frame: registers with the frame owner once it exists.
void Frame();
} // namespace storm::render::settings_screen
