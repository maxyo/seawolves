// SPDX-License-Identifier: GPL-3.0-only
// The days of food and rum MapBest writes beside the date over its map (its string ProvisionsInfo, no node of the
// window), counted by the same functions of the game. Implements contracts/map_supplies.c.

void TouchAdpMapSupplies_Read(aref out)
{
	ref captain = GetMainCharacter();
	out.food = CalculateShipFood(captain);
	out.rum = CalculateShipRum(captain);
}
