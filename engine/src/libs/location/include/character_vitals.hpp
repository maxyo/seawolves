#pragma once

#include "entity.h"

#include <cstdint>
#include <optional>

namespace storm::location
{

// A character's health and energy as scripts that answer the per-character Character_Get* events report them
// (Caribbean Legend), updated every frame: the overhead bars and the hero's man sign draw the same values.
struct CharacterVitals
{
    float hp = 0.0f;     // current / maximum hit points
    float energy = 0.0f; // current / maximum energy
    float heal = 0.0f;   // the heal on the way, a fraction of the maximum
    float trail = 0.0f;  // the hit points before the last hit while its trail shows, a fraction of the maximum
    int32_t hpSegments = 0;
    int32_t curHp = 0;
    int32_t maxHp = 0;
    int32_t energySegments = 0;
    int32_t curEnergy = 0;
    int32_t maxEnergy = 0;
    float stun = 0.0f; // the stun icon's strength, 0 when the character is not stunned
    bool healActive = false;
    bool trailMoving = false;
    bool critical = false;
    bool poisoned = false;
};

// The vitals of a character entity of the loaded location; nullopt when `chr` is no character or its scripts do not
// answer the events.
std::optional<CharacterVitals> CharacterVitalsOf(entid_t chr);

} // namespace storm::location
