#pragma once
// Which of the pictures a game shows through its "Game Over Picture" (interface.c StartPictureAsVideo) is an end of the
// game: To Each His Own shows its deaths and defeats so; Caribbean Legend shows its deaths in a window and puts its
// loading picture up the same way on the way to the main menu, which is no game over.
#include "string_compare.hpp"

#include <optional>
#include <string_view>

namespace storm::mobile
{
// The game-over screen's kind for picture file `path` (sea, land, defeat), nullopt for any other picture.
inline std::optional<std::string_view> GameOverKind(std::string_view path)
{
    const auto slash = path.find_last_of("\\/");
    const std::string_view name = slash == std::string_view::npos ? path : path.substr(slash + 1);
    if (storm::iEquals(name, std::string_view("seadeath.tga")))
        return "sea";
    if (storm::iEquals(name, std::string_view("death.tga")))
        return "land";
    if (constexpr std::string_view defeat = "finalbad"; storm::iEquals(name.substr(0, defeat.size()), defeat))
        return "defeat";
    return std::nullopt;
}
} // namespace storm::mobile
