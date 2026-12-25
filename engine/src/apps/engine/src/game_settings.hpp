#pragma once

namespace storm::game_settings
{
// The scripts of our settings in the game's own options screen (the gameSettings layer) are attached to every program
// the game runs from now on. The touch interface draws the settings itself and attaches its own scripts instead.
void AttachScripts();
} // namespace storm::game_settings
