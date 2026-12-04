// A character's fight mode: peace, blade, or musket (Caribbean Legend's scripts give a character a musket with
// MSG_CHARACTER_SETMUS; the other games never do, so they know peace and blade only). The pure part of Character's
// mode change: the clips that draw and sheathe a weapon, standing or on the move.
#pragma once

#include "locomotion.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace storm::location
{

// Numbered as the scripts' CheckFightMode answers them (CHR_MODE_PEACE / BLADE / MUSKET).
enum class FightMode : int32_t
{
    peace,
    blade,
    musket,
};

// The clip a mode change plays. Blade to musket sheathes the blade and draws the musket (the clips' events
// "Blade to musket" / "Musket to blade" go on to the second half).
enum class ModeClip : uint8_t
{
    none,
    drawBlade,
    sheatheBlade,
    drawMusket,
    sheatheMusket,
};

// Appended to every default action name while the character holds the musket.
inline constexpr std::string_view kMusketTag = "_mus";

// An action name as the fight mode plays it: with the musket tag in musket mode, without it otherwise. The scripts
// name a character's fight clips once, in the mode it had then, and do not name them again when the mode changes.
inline std::string actionInMode(std::string_view name, bool musket)
{
    if (name.empty())
        return {};
    if (name.ends_with(kMusketTag))
        name.remove_suffix(kMusketTag.size());
    std::string out(name);
    if (musket)
        out += kMusketTag;
    return out;
}

// The mode change clip standing (dir none) or on the move: "Normal to fight", "normal to blade back-left run".
inline std::string modeClipAction(ModeClip clip, MoveDir dir, bool run)
{
    constexpr std::string_view standing[] = {"", "Normal to fight", "Fight to normal", "musket_mode",
                                             "musket_mode_mus"};
    constexpr std::string_view moving[] = {"", "normal to blade ", "blade to normal ", "normal to musket ",
                                           "musket to normal "};
    const auto i = static_cast<size_t>(clip);
    if (clip == ModeClip::none)
        return {};
    if (dir == MoveDir::none)
        return std::string(standing[i]);
    return std::string(moving[i]) + std::string(dirName(dir)) + (run ? " run" : " walk");
}

// The travel speed (m/s) of a mode change clip on the move, by direction: Caribbean Legend fixes them.
constexpr float modeClipSpeed(MoveDir dir, bool run)
{
    switch (dir)
    {
    case MoveDir::forward:
    case MoveDir::forwardRight:
    case MoveDir::forwardLeft:
        return run ? 5.5f : 1.8f;
    case MoveDir::back:
    case MoveDir::backRight:
    case MoveDir::backLeft:
        return run ? 4.7f : 1.2f;
    case MoveDir::right:
    case MoveDir::left:
        return run ? 4.9f : 1.5f;
    case MoveDir::none:
        break;
    }
    return 0.0f;
}

// The turn speed (rad/s) of a mode change clip, run or walk; standing too.
constexpr float modeClipTurnSpeed(bool run)
{
    return run ? 3.5f : 4.2f;
}

// Whether the blade / musket switch may be used now (the scripts' IsValidChangeMode): out of a fight it only picks the
// weapon drawn next; in a fight it waits for the clip playing and for the feet.
constexpr bool canChangeWeapon(bool musketSet, bool fight, bool priorityAction, bool airborne)
{
    return musketSet && (!fight || (!priorityAction && !airborne));
}

// The weapon the switch picks: the other one of the character's PriorityMode (1 blade, 2 musket).
constexpr FightMode otherWeapon(int32_t priorityMode)
{
    return priorityMode == static_cast<int32_t>(FightMode::blade) ? FightMode::musket : FightMode::blade;
}

} // namespace storm::location
