#pragma once
// The hero and the place of the game in progress that every save record carries in its description, after the
// game's own fields ("<game's fields>@<hero>@<location>"): the save lists name a record by them. The game's own
// functions answer (GetFullName, GetCurLocationName, GetPlayTime, GetStringTime, GetStringDate), in every build.
#include <optional>
#include <string>

namespace storm::save
{
struct SaveIdentity
{
    std::string hero;
    std::string location;
    std::string playTime; // as the game writes it in a save's description
    std::string stamp;    // in-game time and date, "HH:MM  DD.MM.YYYY"
};

// nullopt before a game is in progress (nMainCharacterIndex < 0), or when the game lacks one of the functions or
// answers one of them with no text (an error line, once per function).
std::optional<SaveIdentity> CurrentSaveIdentity();

// The description of a record about to be written: the game's own fields, then the identity of the game in progress.
std::string DescribeSave(const std::string &gameFields);
} // namespace storm::save
