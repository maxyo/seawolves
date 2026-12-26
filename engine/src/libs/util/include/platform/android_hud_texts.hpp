// The game's texts of the HUD's states: what the player reads, not the ids, names of pictures and commands beside it.
#pragma once
#include "../game_text_pads.hpp"
#include "storm_ui/hud_state.h"

#include <string>
#include <variant>
#include <vector>

namespace storm::android
{
namespace hud_texts
{
using namespace storm::ui::hud;
using game_text::Unpad;

inline void unpad(std::vector<Ability> &abilities)
{
    for (Ability &ability : abilities)
        Unpad(ability.label);
}
inline void unpad(Menu &menu)
{
    Unpad(menu.title);
    for (MenuItem &item : menu.items)
        Unpad(item.label);
}
// Channels without a text of the game.
inline void unpad(Gameplay &)
{
}
inline void unpad(ContextAction &)
{
}
inline void unpad(GameNotes &)
{
}
inline void unpad(GameTask &state)
{
    Unpad(state.title);
    for (GameTask::Step &step : state.steps)
        Unpad(step.text);
}
inline void unpad(Combat &state)
{
    Unpad(state.interact_name);
}
inline void unpad(Vitals &state)
{
    Unpad(state.name);
    Unpad(state.opponent);
    for (Vitals::Officer &officer : state.officers)
        Unpad(officer.name);
    unpad(state.abilities);
}
inline void unpad(WorldInfo &state)
{
    Unpad(state.text);
}
inline void unpad(Door &state)
{
    Unpad(state.place);
}
inline void unpad(LandCommands &state)
{
    unpad(static_cast<Menu &>(state));
    Unpad(state.here_label);
}
inline void unpad(Ship &state)
{
    Unpad(state.own.name);
    Unpad(state.own.type);
    for (Ship::Vessel &vessel : state.fleet)
    {
        Unpad(vessel.name);
        Unpad(vessel.type);
    }
    unpad(state.abilities);
    Unpad(state.date_time);
    Unpad(state.location);
}
inline void unpad(SeaOrders &state)
{
    unpad(static_cast<Menu &>(state));
    for (SeaOrders::Recipient &recipient : state.recipients)
        Unpad(recipient.name);
}
inline void unpad(SeaQuick &state)
{
    Unpad(state.label);
    Unpad(state.map_label);
}
inline void unpad(WorldMap &state)
{
    Unpad(state.date);
    Unpad(state.coordinates); // `island` is a key: the map's script looks its facts up by it
    for (WorldMap::Vessel &vessel : state.fleet)
    {
        Unpad(vessel.name);
        Unpad(vessel.type);
    }
    for (WorldMap::Command &command : state.commands)
        Unpad(command.label);
}
inline void unpad(Presentation &state)
{
    Unpad(state.tip);
}
inline void unpad(Spyglass &state)
{
    for (std::string *text : {&state.name, &state.type, &state.captain, &state.cannon_type})
        Unpad(*text);
}
} // namespace hud_texts

// The state with its game's texts as the game's font shows them.
inline void unpadHudTexts(storm::ui::HudState &state)
{
    std::visit([](auto &channel) { hud_texts::unpad(channel); }, state);
}
} // namespace storm::android
