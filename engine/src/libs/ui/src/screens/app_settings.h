// The application's settings as the settings screen offers them: what each one is (its values and their names,
// whether it applies at the next start, what it needs, why it cannot be set) is decided here, from the application's
// contract, the host's report (channel "appSettings"), the renderer's (channel "renderCaps") and the game's scripts
// (channel "gameSettings": which settings they ask for); the script screen lays the rows out and asks for changes. The
// player's changes are a draft of the screen's opening until «Готово».
#pragma once

#include "screen.h"

namespace storm::ui::screens
{

// What a script reads with UiState: {groups: [{id, title, tab, options: [{key, kind (segment | toggle), label,
// options [text], values [int], selected, on, restart, disabled, reason, hint}]}], cache (absent without the
// host's report): {label, display, hint, disabled, reason, clear (the host can be asked to clear it)}}. Groups: map
// (absent for a game whose scripts do not ask for its setting), screen, graphics, textures (absent for a game with its
// own texture maps), debug (a debuggable application only).
inline constexpr char kAppOptionsChannel[] = "appOptions";
Json AppOptions(Bindings &bindings);

// The screen opens: a new draft of the host's settings; the host measures the cache as it is now.
void OpenAppSettings(Bindings &bindings);
// The player sets `key` to `value`: one of the values the option offers now, else an error.
void SetAppSetting(Bindings &bindings, const std::string &key, int value);
// «Готово» pressed: the draft goes to the host when the game lets the settings window go (SettingsLeft), not before:
// the game may ask a question and keep the window.
void KeepAppSettingsWhenLeft(Bindings &bindings);
// The window is kept after all (the game's question answered no, the way back): nothing goes to the host.
void DropKeptAppSettings(Bindings &bindings);
// The game's interface ended: the draft of a «Готово» goes to the host when it differs from what the host has.
void SettingsLeft(Bindings &bindings);

} // namespace storm::ui::screens
