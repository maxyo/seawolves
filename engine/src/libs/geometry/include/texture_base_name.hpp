// The name a model's texture is known by whatever folder and format its file has.
#pragma once

#include "../../util/include/istring.hpp"

#include <string>
#include <string_view>

namespace storm::geometry
{
// After its last folder, without its extensions, in lower case ("Props\\Box.tga.tx" -> "box").
inline std::string TextureBaseName(std::string_view name)
{
    if (const size_t slash = name.find_last_of("\\/"); slash != std::string_view::npos)
        name.remove_prefix(slash + 1);
    return AsciiLower(std::string(name.substr(0, name.find('.'))));
}
} // namespace storm::geometry
