#pragma once

#include "attributes.h"

#include <nlohmann/json_fwd.hpp>

namespace storm
{
// How a JSON array becomes attributes: children "0", "1", ... or one value holding the array's JSON text (the form
// Caribbean Legend's scripts read and hand to from_json).
enum class JsonArrays
{
    Children,
    Text,
};

// JSON into attributes: objects become children, values text (true/false as "1"/"0"); null has no value.
void JsonToAttributes(const nlohmann::json &json, ATTRIBUTES &attributes, JsonArrays arrays = JsonArrays::Children);
} // namespace storm
