#pragma once

class ATTRIBUTES;

namespace storm::sea_ai
{
// The character the player's cannons are on - the ship the aiming camera aims at, or the ship or fort locked with
// CannonTargetSwitch in the outside camera - or nullptr when none (no sea, no target, the player's ship sunk).
ATTRIBUTES *PlayerCannonTarget();
} // namespace storm::sea_ai
