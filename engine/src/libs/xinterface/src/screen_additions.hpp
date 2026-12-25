// Additions to a game's own interface screen, made in memory when the screen opens: rows of ours among the game's.
// The game's ini file is neither changed nor copied. What is added to which screen is data (screens/*.json of the
// game settings layer, which the application's packager writes: app/game-settings/README.md).
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace storm::xi
{
// One screen's description. A line of the game is named by a pattern of its whole "key = value" text ('*' any run of
// characters, either case, spaces around the first '=' ignored) that exactly one line of the section must match.
struct ScreenAdditions
{
    struct Edit
    {
        std::string section;
        std::vector<std::string> expect;            // the lines the additions are laid out around
        std::vector<std::string> remove;            // taken out
        std::map<std::string, std::string> replace; // pattern -> the line in its place
        std::vector<std::string> add;               // put at the section's end
        std::map<std::string, std::string> move;    // pattern -> the added section it goes to
    };
    std::string name;   // of the description, for messages
    std::string screen; // the ini file, as the resource index keys it (ResourceKey)
    std::vector<Edit> edits;
    std::string sections; // new sections, as ini text; the game's ini has none of their names
};

// Throws std::runtime_error naming the description's defect.
ScreenAdditions ParseScreenAdditions(std::string name, std::string_view json);

struct ExtendedScreen
{
    std::string text;                     // the ini with the additions; empty when it differs from what is expected
    std::vector<std::string> differences; // each with what was expected
};
ExtendedScreen ExtendScreen(std::string_view ini, const ScreenAdditions &additions);
} // namespace storm::xi
