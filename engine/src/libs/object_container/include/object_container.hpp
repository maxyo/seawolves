// The files of object containers (object_library.hpp), read for whatever places them: a location, a ship, an island.
#pragma once

#include "object_library.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

class GEOS;

namespace storm::location
{

inline constexpr const char *kObjectLibraryFile = "resource\\ini\\location_objects.json";

// The game's object library; not valid, with the reason in `errors`, when the file cannot be read.
ObjectLibrary LoadObjectLibrary();

// What the labels of a container's geometry place.
std::vector<ContainerLocator> ContainerLocators(const GEOS &container);

// The state appended to resource\models\<container>.gm, by the placements' lowercase ids; what is wrong with it is
// logged and leaves it empty.
nlohmann::json LoadContainerState(const std::string &container);

// The look (GEOS::SetTexturePreset) the state gives a placement; one that is not a name is logged.
std::optional<std::string> PlacementPreset(const nlohmann::json &state, const std::string &container,
                                           const std::string &locator);

} // namespace storm::location
