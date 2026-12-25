// Object containers: a model whose locators place props. Each locator group of the container names a prop of the
// game's object library (resource/ini/location_objects.json: {"<group>": "<model>"}); each locator of the group is
// one instance of that prop, the locator's matrix its transform.
#pragma once

#include "storm_glm.h"

#include <nlohmann/json_fwd.hpp>

#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace storm::location
{

struct ObjectLibrary
{
    std::unordered_map<std::string, std::string> models;      // folded group name -> model name
    std::vector<std::string> errors;                          // one line per entry left out; empty when all were read
    bool valid = false;                                       // false: the file is not a JSON object
    std::vector<std::pair<std::string, std::string>> entries; // group name as written -> model name
};

// Group names compare in any case: the containers were authored on a case-insensitive system.
ObjectLibrary ParseObjectLibrary(std::string_view json);

struct ContainerLocator
{
    std::string group, name;
    glm::mat4 transform;
};

struct ObjectInstance
{
    std::string model, group, locator;
    glm::mat4 transform;
};

// What a container's locator places. Most name the prop by their group and the placement by their name; one of the
// "decor" group names both, "<placement's UUID>@<prop>".
ContainerLocator PlacedLocator(std::string_view group, std::string_view name, const glm::mat4 &transform);

struct ContainerExpansion
{
    std::vector<ObjectInstance> instances;
    std::vector<std::string> problems; // locators or groups left out, one line each
};

ContainerExpansion ExpandContainer(std::span<const ContainerLocator> locators, const ObjectLibrary &library);

// The state Caribbean Legend's editor appends to a container after its geometry, [JSON][size: 8 bytes][DYNOBJ01]:
// {"version": 1, "objects": {<placement's locator UUID>: {...}}}, what each placement starts with (its texture preset,
// hours, behaviour settings). Returns the objects by lowercase UUID, an empty object for a file without the marker;
// a malformed state is refused whole with the reason in `error`.
enum class ContainerStateError
{
    none,
    badSize,    // the size field is zero, above the limit, or larger than the file
    badContent, // the block is not a JSON object of version 1 with an `objects` object
};

[[nodiscard]] std::string_view Describe(ContainerStateError error);

nlohmann::json ReadContainerState(std::string_view file, ContainerStateError &error);

// A placement's hours, "schedule": {"from": h, "to": h}: present from `from` until `to`, past midnight when to <= from.
struct PlacementHours
{
    float from = 0.0f, to = 0.0f;
    [[nodiscard]] bool Present(float hour) const;
};

// The placements of a container state absent at `hour`: those whose hours exclude it, and the objects held in the
// slots (components.hasslots.state.slots.*.objectId) of an absent holder that name no hours of their own. Hours
// written wrongly are left out with a line in `problems`.
std::set<std::string> AbsentPlacements(const nlohmann::json &objects, float hour, std::vector<std::string> &problems);

} // namespace storm::location
