// The sea battle a save of Caribbean Legend's own engine keeps (README.md, "The sea"): ships, cannons, balls in the
// air and cameras as that engine's sea module writes them, a hex text in an attribute the scripts keep.
#pragma once

#include "storm/save_highseas/save_file.hpp"

#include <string>
#include <string_view>

namespace storm::save_highseas
{
// The newest layout of that text this reader knows.
inline constexpr uint32_t kSeaStateVersion = 6;

// The game narrows a board's fire zone by this factor each time it is read, from the ship's type or from a save: the
// text holds the wide zone, while this engine saves the narrowed one (sea_ai: SeaScriptProtocol::fire_zone_scale).
inline constexpr float kSavedFireZoneScale = 0.75f;

// The text in the layout this engine's own sea modules write (CSaveLoad). What only the game's engine keeps is left
// out. False with `error` set for a text that is not such a state of a known version; every byte is accounted for but
// the forts', whose cannons are counted by the loaded models: they are last, laid out alike, and pass as they are.
bool convertSeaState(std::string_view theirs, std::string &ours, Error &error);

// The same for the state of a whole save: its sea text, if it has one, is replaced.
bool convertSeaState(State &state, Error &error);
} // namespace storm::save_highseas
