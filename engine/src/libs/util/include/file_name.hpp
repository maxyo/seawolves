// Names that come from a save or a script and become a part of a file's path.
#pragma once

#include <string_view>

namespace storm
{
// Whether `name` is the name of one file or folder, which cannot lead out of the folder it is looked for in.
inline bool IsFileName(std::string_view name)
{
    return !name.empty() && name.front() != '.' && name.find_first_of("/\\:") == std::string_view::npos;
}
} // namespace storm
