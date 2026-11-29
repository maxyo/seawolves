#pragma once

#include "ai_ship.h"
#include "cannons_range.hpp"

// The sea's cannon range overlay (AI_MESSAGE_CANNONS_RANGE) as lines on the water: the outlines of the boards the
// camera looks along, outside the first-person cameras; in the aiming camera two faint walls along the aimed board's
// zone edges instead. resource/INI/cannon_sector_settings.json sets the look.
namespace storm::sea_ai
{
const CannonSectorSettings &SectorSettings();

// `seconds`: how long the overlay has been shown (the reloading blink).
void DrawCannonSectors(AIShipCannonController &controller, float seconds);

void DrawAimWalls(AIShipCannonController &controller, const AIShipCannonController::AISHIP_BORT &bort);
} // namespace storm::sea_ai
